/* HfDraw on ImGui's foreground draw list: screen units (1080 high) scaled to back-buffer pixels, anti-aliased. Text
 * uses the game's two faces baked at a set of sizes for the window's height; a size between them scales the nearest. */
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <set>
#include <string>
#include <vector>
#include "host_internal.h"

namespace overlay
{
bool* g_backdropTaken;
bool g_mayHidePointer, g_pointerAsked;

namespace
{
const float SIZES[] = {10, 12, 14, 16, 18, 20, 24, 28, 32, 40, 48};
const int SIZE_COUNT = (int)(sizeof SIZES / sizeof SIZES[0]);

/* How the face's own numbers turn an em size into ImGui's pixel height (its line: ascender - descender) and where its
 * capitals stand, from its hhea, head and OS/2 tables. */
struct FaceMetrics { float lineToEm = 1.2f, capToEm = 0.7f; };

struct Fonts
{
    std::string file[2];
    FaceMetrics metrics[2];
    ImFont* baked[2][SIZE_COUNT];
    float scale;
    bool told;
};
Fonts g_fonts;

/* Chinese, Japanese and Korean: the game's faces lack them, so they come from a Windows font. Each character is baked
 * once a screen draws it, at the sizes and faces it is drawn at, so the atlas stays small. A character's first frame
 * shows '?'. */
const size_t EXTRA_MAX = 6000;
struct Extra
{
    std::set<ImWchar> seen;
    bool used[2][SIZE_COUNT];
    bool pending, looked, full;
    std::string file;
    int index;
    std::vector<ImWchar> ranges;
};
Extra g_extra;

ImDrawList* g_drawList;
float g_s = 1; /* pixels per unit */
int g_clips;
std::vector<ImVec2> g_points;

uint32_t BigEndian(const std::vector<uint8_t>& b, size_t at, int bytes)
{
    uint32_t v = 0;
    for (int i = 0; i < bytes && at + i < b.size(); i++) v = v << 8 | b[at + i];
    return v;
}

std::wstring Wide(const std::string& utf8)
{
    wchar_t path[MAX_PATH * 2];
    return MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, path, MAX_PATH * 2) > 0 ? path : L"";
}

std::vector<uint8_t> ReadFile(const std::string& path)
{
    std::vector<uint8_t> file;
    FILE* f = _wfopen(Wide(path).c_str(), L"rb");
    if (f == NULL) return file;
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    file.resize(length > 0 ? (size_t)length : 0);
    file.resize(fread(file.data(), 1, file.size(), f));
    fclose(f);
    return file;
}

FaceMetrics ReadFace(const std::string& path)
{
    FaceMetrics m;
    std::vector<uint8_t> file = ReadFile(path);
    float unitsPerEm = 0, line = 0, cap = 0;
    uint32_t tables = BigEndian(file, 4, 2);
    for (uint32_t t = 0; t < tables && file.size() >= 12 + 16 * (t + 1); t++)
    {
        size_t entry = 12 + 16 * t, at = BigEndian(file, entry + 8, 4);
        std::string tag(file.begin() + (long)entry, file.begin() + (long)entry + 4);
        if (tag == "head") unitsPerEm = (float)BigEndian(file, at + 18, 2);
        if (tag == "hhea") line = (float)(int16_t)BigEndian(file, at + 4, 2) - (float)(int16_t)BigEndian(file, at + 6, 2);
        if (tag == "OS/2" && BigEndian(file, at, 2) >= 2) cap = (float)(int16_t)BigEndian(file, at + 88, 2);
    }
    if (unitsPerEm > 0 && line > 0) m.lineToEm = line / unitsPerEm;
    if (unitsPerEm > 0 && cap > 0) m.capToEm = cap / unitsPerEm;
    return m;
}

bool Exists(const std::string& path) { return !path.empty() && GetFileAttributesW(Wide(path).c_str()) != INVALID_FILE_ATTRIBUTES; }

const ImWchar* Ranges()
{
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0100, 0x017F, 0x2010, 0x2027, 0x2030, 0x203A, 0x20AC, 0x20AC, 0x2122, 0x2122,
                                     0x2190, 0x2193, 0x2212, 0x2212, 0};
    return ranges;
}

ImFont* BakeOne(int face, int size, float s)
{
    ImGuiIO& io = ImGui::GetIO();
    float pixels = SIZES[size] * s * g_fonts.metrics[face].lineToEm;
    ImFontConfig config;
    config.OversampleH = SIZES[size] * s < 24 ? 2 : 1; /* large text gains nothing from it and doubles its atlas space */
    config.OversampleV = 1;
    config.PixelSnapH = true;
    config.SizePixels = pixels < 6 ? 6 : pixels;
    ImFont* font = NULL;
    if (!g_fonts.file[face].empty()) font = io.Fonts->AddFontFromFileTTF(g_fonts.file[face].c_str(), config.SizePixels, &config, Ranges());
    if (font == NULL) font = io.Fonts->AddFontDefault(&config);
    if (font != NULL && g_extra.used[face][size] && !g_extra.file.empty() && g_extra.ranges.size() > 1)
    {
        ImFontConfig merge = config;
        merge.MergeMode = true;
        merge.FontNo = 0;
        io.Fonts->AddFontFromFileTTF(g_extra.file.c_str(), config.SizePixels, &merge, g_extra.ranges.data());
    }
    return font;
}

bool IsExtra(uint32_t c)
{
    return (c >= 0x2E80 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFF00 && c <= 0xFFEF);
}

/* Traditional Chinese Windows gets JhengHei first, the rest YaHei; the others are for a Windows without them. */
void FindExtraFont()
{
    g_extra.looked = true;
    wchar_t dir[MAX_PATH];
    UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    LANGID ui = GetUserDefaultUILanguage();
    bool traditional = PRIMARYLANGID(ui) == LANG_CHINESE && SUBLANGID(ui) != SUBLANG_CHINESE_SIMPLIFIED && SUBLANGID(ui) != SUBLANG_CHINESE_SINGAPORE;
    const wchar_t* files[] = {traditional ? L"msjh.ttc" : L"msyh.ttc", traditional ? L"msyh.ttc" : L"msjh.ttc", L"simsun.ttc", L"malgun.ttf"};
    for (const wchar_t* name : files)
    {
        std::wstring path = std::wstring(dir) + L"\\Fonts\\" + name;
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        char utf8[MAX_PATH * 3];
        if (WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8, sizeof utf8, NULL, NULL) <= 0) continue;
        g_extra.file = utf8;
        Log("overlay: Chinese, Japanese and Korean text from %s", utf8);
        return;
    }
    Log("overlay: no Windows font for Chinese, Japanese or Korean text; it shows as '?'");
}

/* The next character of a UTF-8 text; *p moves past it. */
uint32_t NextChar(const unsigned char** p)
{
    uint32_t c = *(*p)++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    c &= 0x7Fu >> (more ? more + 1 : 0);
    for (int k = 0; k < more && (**p & 0xC0) == 0x80; k++) c = c << 6 | (*(*p)++ & 0x3F);
    return c;
}

/* Adds a character to those to bake, up to EXTRA_MAX. */
void Remember(uint32_t c)
{
    if (g_extra.seen.count((ImWchar)c)) return;
    if (g_extra.seen.size() >= EXTRA_MAX)
    {
        if (!g_extra.full) Log("overlay: %u characters past the game's faces already; more show as '?'", (unsigned)EXTRA_MAX);
        g_extra.full = true;
        return;
    }
    g_extra.seen.insert((ImWchar)c);
    g_extra.pending = true;
}

/* Notes the characters a text needs past the game's faces, and the face and size it needs them at. */
void NoteExtra(const char* utf8, uint32_t face, int size)
{
    const unsigned char* p = (const unsigned char*)utf8;
    bool any = false;
    while (*p)
    {
        uint32_t c = NextChar(&p);
        if (!IsExtra(c)) continue;
        any = true;
        Remember(c);
    }
    if (!any) return;
    if (!g_extra.looked) FindExtraFont();
    bool& used = g_extra.used[face > 1 ? 0 : face][size];
    if (!used) g_extra.pending = true;
    used = true;
}

int Nearest(float size)
{
    int best = 0;
    for (int i = 1; i < SIZE_COUNT; i++)
        if (fabsf(SIZES[i] - size) < fabsf(SIZES[best] - size)) best = i;
    return best;
}

ImVec2 Px(float x, float y) { return ImVec2(x * g_s, y * g_s); }

bool Visible(HfColour colour) { return (colour >> 24) != 0; }

/* ---- the table ---- */

void Rect(float x0, float y0, float x1, float y1, HfColour fill, HfColour outline, float thickness)
{
    if (x1 < x0) { float t = x0; x0 = x1; x1 = t; }
    if (y1 < y0) { float t = y0; y0 = y1; y1 = t; }
    if (Visible(fill)) g_drawList->AddRectFilled(Px(x0, y0), Px(x1, y1), fill);
    float half = fminf(thickness, fminf(x1 - x0, y1 - y0)) / 2; /* the outline lies inside the box */
    if (Visible(outline) && half > 0) g_drawList->AddRect(Px(x0 + half, y0 + half), Px(x1 - half, y1 - half), outline, 0, 0, 2 * half * g_s);
}

/* The points in pixels, clockwise on screen (ImGui's anti-aliased fill wants that order). */
const ImVec2* Points(const HfPoint* points, uint32_t count, bool clockwise)
{
    g_points.resize(count);
    float area = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        g_points[i] = Px(points[i].x, points[i].y);
        const HfPoint& next = points[(i + 1) % count];
        area += points[i].x * next.y - next.x * points[i].y;
    }
    if (clockwise && area < 0)
        for (uint32_t i = 0; i < count / 2; i++) std::swap(g_points[i], g_points[count - 1 - i]);
    return g_points.data();
}

void Lines(const HfPoint* points, uint32_t count, HfColour colour, float thickness, int closed)
{
    if (points == NULL || count < 2 || !Visible(colour)) return;
    g_drawList->AddPolyline(Points(points, count, false), (int)count, colour, closed ? ImDrawFlags_Closed : ImDrawFlags_None, thickness * g_s);
}

bool Convex(const ImVec2* p, uint32_t count)
{
    int sign = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        const ImVec2 &a = p[i], &b = p[(i + 1) % count], &c = p[(i + 2) % count];
        float turn = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
        int now = turn > 0 ? 1 : turn < 0 ? -1 : 0;
        if (now != 0 && sign != 0 && now != sign) return false;
        if (now != 0) sign = now;
    }
    return true;
}

void Polygon(const HfPoint* points, uint32_t count, HfColour fill)
{
    if (points == NULL || count < 3 || !Visible(fill)) return;
    const ImVec2* p = Points(points, count, true);
    if (Convex(p, count)) g_drawList->AddConvexPolyFilled(p, (int)count, fill);
    else g_drawList->AddConcavePolyFilled(p, (int)count, fill);
}

void Circle(float x, float y, float radius, HfColour fill, HfColour outline, float thickness)
{
    if (radius <= 0) return;
    if (Visible(fill)) g_drawList->AddCircleFilled(Px(x, y), radius * g_s, fill);
    float t = fminf(thickness, radius);
    if (Visible(outline) && t > 0) g_drawList->AddCircle(Px(x, y), (radius - t / 2) * g_s, outline, 0, t * g_s);
}

ImFont* FontFor(float size, uint32_t face, float* pixels)
{
    int i = Nearest(size);
    ImFont* font = g_fonts.baked[face > 1 ? 0 : face][i];
    if (font == NULL) font = ImGui::GetFont();
    *pixels = font->FontSize * size / SIZES[i];
    return font;
}

float TextWidth(const char* utf8, float size, uint32_t face)
{
    if (utf8 == NULL || size <= 0) return 0;
    NoteExtra(utf8, face, Nearest(size));
    float pixels;
    ImFont* font = FontFor(size, face, &pixels);
    return font->CalcTextSizeA(pixels, FLT_MAX, 0, utf8).x / g_s;
}

float Text(float x, float y, const char* utf8, float size, uint32_t face, uint32_t align, HfColour colour)
{
    float width = TextWidth(utf8, size, face);
    if (width <= 0 || !Visible(colour)) return width;
    x -= align == HF_ALIGN_RIGHT ? width : align == HF_ALIGN_CENTRE ? width / 2 : 0;
    float pixels;
    ImFont* font = FontFor(size, face, &pixels);
    float baseline = y * g_s + size * g_s * g_fonts.metrics[face > 1 ? 0 : face].capToEm / 2;
    ImVec2 at(floorf(x * g_s + 0.5f), floorf(baseline - font->Ascent * pixels / font->FontSize + 0.5f));
    g_drawList->AddText(font, pixels, at, colour, utf8);
    return width;
}

void Image(HfImage* image, const HfRect* box, const HfRect* part, HfColour tint)
{
    static const HfRect all = {0.0f, 0.0f, 1.0f, 1.0f};
    ImTextureID texture = ImageTexture(image);
    if (box == nullptr || texture == (ImTextureID)0 || !Visible(tint)) return;
    if (part == nullptr) part = &all;
    g_drawList->AddImage(texture, Px(box->x0, box->y0), Px(box->x1, box->y1), ImVec2(part->x0, part->y0), ImVec2(part->x1, part->y1), tint);
}

void ClipPush(float x0, float y0, float x1, float y1)
{
    g_drawList->PushClipRect(Px(x0, y0), Px(x1, y1), true);
    g_clips++;
}

void ClipPop()
{
    if (g_clips <= 0) return;
    g_drawList->PopClipRect();
    g_clips--;
}

void BackdropCall(float dim, float desaturate, float blur)
{
    bool spare = true;
    Backdrop(g_drawList, dim < 0 ? 0 : dim > 1 ? 1 : dim, desaturate < 0 ? 0 : desaturate > 1 ? 1 : desaturate, blur > 0 ? blur * g_s : 0,
             g_backdropTaken != NULL ? g_backdropTaken : &spare);
}

void HidePointer()
{
    if (g_mayHidePointer) g_pointerAsked = true;
}
} // namespace

void SetFontFiles(const char* body, const char* title)
{
    g_fonts.file[0] = body != NULL && Exists(body) ? body : "";
    g_fonts.file[1] = title != NULL && Exists(title) ? title : g_fonts.file[0];
    for (int face = 0; face < 2; face++)
        if (!g_fonts.file[face].empty()) g_fonts.metrics[face] = ReadFace(g_fonts.file[face]);
    if (g_fonts.file[0].empty()) Log("overlay: the game's fonts were not found (%s); text uses ImGui's own font", body != NULL ? body : "no path");
    else Log("overlay: fonts %s and %s", g_fonts.file[0].c_str(), g_fonts.file[1].c_str());
}

bool BakeFonts(float s)
{
    if (fabsf(g_fonts.scale - s) < 0.005f && !g_extra.pending) return false;
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    g_fonts.scale = s;
    g_extra.pending = false;
    g_extra.ranges.clear();
    for (ImWchar c : g_extra.seen) { g_extra.ranges.push_back(c); g_extra.ranges.push_back(c); }
    g_extra.ranges.push_back(0);
    for (int face = 0; face < 2; face++)
        for (int i = 0; i < SIZE_COUNT; i++) g_fonts.baked[face][i] = BakeOne(face, i, s);
    io.Fonts->Build();
    io.FontDefault = g_fonts.baked[0][3];
    Log("overlay: fonts baked at %.3f pixels a unit, %u more characters (atlas %dx%d)", s, (unsigned)g_extra.seen.size(), io.Fonts->TexWidth,
        io.Fonts->TexHeight);
    return true;
}

/* A non-modal screen's click box for this frame, in units; other screens' calls do nothing. */
void TakeClicks(float x0, float y0, float x1, float y1)
{
    if (g_clickScreen != 0) AddClickBox(g_clickScreen, x0 * g_s, y0 * g_s, x1 * g_s, y1 * g_s);
}

void BeginDraw(HfDraw* draw, float width, float height)
{
    g_drawList = ImGui::GetForegroundDrawList();
    g_s = height / 1080.0f;
    g_clips = 0;
    *draw = HfDraw{};
    draw->size = sizeof *draw;
    draw->width = width / g_s;
    draw->height = 1080;
    draw->pixels = g_s;
    draw->rect = Rect;
    draw->lines = Lines;
    draw->polygon = Polygon;
    draw->circle = Circle;
    draw->text = Text;
    draw->text_width = TextWidth;
    draw->image_create = ImageCreate;
    draw->image_update = ImageUpdate;
    draw->image_free = ImageFree;
    draw->image = Image;
    draw->clip_push = ClipPush;
    draw->clip_pop = ClipPop;
    draw->backdrop = BackdropCall;
    draw->hide_pointer = HidePointer;
    draw->take_clicks = TakeClicks;
}

void EndScreenDraw()
{
    static bool told;
    if (g_clips > 0 && !told) Log("overlay: a screen left %d clip(s) pushed; the host pops them (said once)", g_clips);
    told = told || g_clips > 0;
    while (g_clips > 0) ClipPop();
}
} // namespace overlay
