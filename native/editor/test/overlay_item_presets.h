/* Standalone overlay, no game. Run on the editable row the fixture has just reset. */
#pragma once
#include <string>

static int CountOverlayItemSnapshots(char prefix = 'p')
{
    char pattern[MAX_PATH], child[MAX_PATH];
    snprintf(pattern, sizeof pattern, "%s\\presets\\items\\i-*", g_folder);
    WIN32_FIND_DATAA item, document;
    HANDLE items = FindFirstFileA(pattern, &item);
    if (items == INVALID_HANDLE_VALUE) return 0;
    int count = 0;
    do
    {
        if (!(item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        snprintf(child, sizeof child, "%s\\presets\\items\\%s\\%c-*.json", g_folder, item.cFileName, prefix);
        HANDLE docs = FindFirstFileA(child, &document);
        if (docs == INVALID_HANDLE_VALUE) continue;
        do { count++; } while (FindNextFileA(docs, &document));
        FindClose(docs);
    } while (FindNextFileA(items, &item));
    FindClose(items);
    return count;
}

static POINT OverlayItemPresetPoint(UINT width, UINT height, int x, int y)
{
    float base = height / 1080.0f, requested = getenv("HELLFORGE_EDITOR_TEST_SCALE") ? (float)atof(getenv("HELLFORGE_EDITOR_TEST_SCALE")) : 1;
    float scale = fmaxf(0.5f, fminf(requested, fminf((width / base) / 1284, 1080.0f / 684)));
    float unit = base * scale, ox = floorf((width / unit - 1260) / 2 + 0.5f);
    float h = floorf(fminf(930, height / unit - 24)), oy = floorf((height / unit - h) / 2 + 0.5f);
    return {(LONG)((ox + x) * unit), (LONG)((oy + y) * unit)};
}

template<class Frames>
static auto OverlayItemPresetClick(HWND window, UINT width, UINT height, Frames frames)
{
    return [=](int x, int y) {
        POINT point = OverlayItemPresetPoint(width, height, x, y);
        LPARAM at = MAKELPARAM(point.x, point.y);
        SendMessageW(window, WM_MOUSEMOVE, 0, at); frames(1);
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, at); frames(1);
        SendMessageW(window, WM_LBUTTONUP, 0, at); frames(1);
    };
}

template<typename Frames>
static int CheckOverlayItemPresets(HWND window, UINT width, UINT height, Frames frames)
{
    int failures = 0;
    auto check = [&](bool ok, const char* why) { if (!ok) { printf("FAIL item presets: %s\n", why); failures++; } };
    auto key = [&](WPARAM k) { Key(window, k); frames(4); };
    auto edit = [&](const char* v) { Type(window, v); frames(4); key(VK_RETURN); key(VK_F9); };

    auto click = OverlayItemPresetClick(window, width, height, frames);
    auto popup = [&]() { click(1168, 102); frames(2); };

    edit("1201");
    int documents = CountOverlayItemSnapshots();
    popup(); Type(window, "Overlay item"); frames(4); click(955, 364); frames(4);
    check(CountOverlayItemSnapshots() == documents + 1, "SAVE did not capture the manually applied field");
    key(VK_ESCAPE); edit("1301");

    /* Ordinary PRESETS stages a different item's value. Choosing the item snapshot must leave it pending for F9. */
    char other[MAX_PATH];
    snprintf(other, sizeof other, "%s\\presets\\item-other.hd2rpreset.json", g_folder);
    FILE* file = fopen(other, "wb");
    if (!file) { puts("FAIL item presets: cannot create unrelated edit fixture"); return failures + 1; }
    fputs("{\"format\":\"hd2r-editor-preset\",\"version\":1,\"name\":\"Unrelated\",\"fields\":["
          "{\"key\":\"en|Bile Titan|entity::entity.health\",\"value\":7101}]}", file);
    fclose(file);
    for (int i = 0; i < 4; i++) key(VK_F6);
    int before = g_lives;
    key(VK_RETURN);
    for (int i = 0; i < 3; i++) key(VK_F6);
    check(g_lives == before, "staging the unrelated control wrote it");
    popup(); Type(window, "no matching name"); frames(4); key(VK_DOWN); key(VK_RETURN);
    check(g_lives == before, "an empty search result allowed a preset to write");
    key(VK_ESCAPE);
    popup(); click(975, 192); Type(window, "oVeRlAy It"); frames(4); key(VK_DOWN); key(VK_RETURN);
    check(g_lives == before + 1 && g_lastLive == 1201, "click-to-search, mixed-case filtering and Enter did not apply only the matching snapshot");
    key(VK_ESCAPE); key(VK_F9);
    check(g_lives == before + 2 && g_lastLive == 7101, "F9 did not retain the unrelated pending edit");
    DeleteFileA(other);

    /* Seed four distinct earlier-sorting rows in the fixture's item directory, so the saved snapshot is below the fold. */
    char itemPath[MAX_PATH], pattern[MAX_PATH], snapshot[MAX_PATH], seeded[4][MAX_PATH];
    snprintf(pattern, sizeof pattern, "%s\\presets\\items\\i-*", g_folder);
    WIN32_FIND_DATAA found;
    HANDLE entries = FindFirstFileA(pattern, &found);
    if (entries == INVALID_HANDLE_VALUE) { puts("FAIL item presets: missing item folder"); return failures + 1; }
    snprintf(itemPath, sizeof itemPath, "%s\\presets\\items\\%s", g_folder, found.cFileName);
    FindClose(entries);
    snprintf(pattern, sizeof pattern, "%s\\p-*.json", itemPath);
    entries = FindFirstFileA(pattern, &found);
    if (entries == INVALID_HANDLE_VALUE) { puts("FAIL item presets: no snapshot to seed"); return failures + 1; }
    snprintf(snapshot, sizeof snapshot, "%s\\%s", itemPath, found.cFileName);
    FindClose(entries);
    char saved[4096] = {};
    FILE* savedFile = fopen(snapshot, "rb");
    if (!savedFile) { puts("FAIL item presets: cannot read snapshot"); return failures + 1; }
    size_t length = fread(saved, 1, sizeof saved - 1, savedFile);
    bool whole = feof(savedFile) != 0;
    fclose(savedFile);
    std::string seed(saved, length);
    size_t nameAt = seed.find("Overlay item"), valueAt = seed.find("1201");
    if (!whole || nameAt == std::string::npos || valueAt == std::string::npos)
    { puts("FAIL item presets: fixture snapshot has unexpected contents"); return failures + 1; }
    seed.replace(valueAt, 4, "1202");
    for (unsigned i = 0; i < 4; i++)
    {
        char name[] = "A Scroll row";
        name[0] += (char)i;
        seed.replace(nameAt, 12, name);
        snprintf(seeded[i], sizeof seeded[i], "%s\\p-%032x.json", itemPath, i + 1);
        FILE* out = fopen(seeded[i], "wb");
        if (!out) { puts("FAIL item presets: cannot seed a scroll row"); return failures + 1; }
        size_t written = fwrite(seed.data(), 1, seed.size(), out);
        int closed = fclose(out);
        if (written != seed.size() || closed) { puts("FAIL item presets: cannot write a scroll row"); return failures + 1; }
    }
    check(CountOverlayItemSnapshots() == documents + 5, "scroll fixture did not seed five rows");
    for (bool useWheel : {false, true})
    {
        edit("1302"); before = g_lives;
        popup();
        if (useWheel)
        {
            POINT at = OverlayItemPresetPoint(width, height, 960, 265);
            SendMessageW(window, WM_MOUSEMOVE, 0, MAKELPARAM(at.x, at.y)); frames(2);
            ClientToScreen(window, &at);
            SendMessageW(window, WM_MOUSEWHEEL, MAKEWPARAM(0, (WORD)-WHEEL_DELTA), MAKELPARAM(at.x, at.y)); frames(3);
        }
        else for (int i = 0; i < 5; i++) key(VK_DOWN);
        click(960, 297);
        check(g_lives == before, "scrolling and single-clicking a row wrote a value");
        key(VK_RETURN);
        check(g_lives == before + 1 && g_lastLive == 1201,
            useWheel ? "wheel scroll did not reveal the saved row at the bottom" : "arrow navigation did not reveal the highlighted row at the bottom");
        key(VK_ESCAPE);
    }
    for (const auto& path : seeded) DeleteFileA(path);
    check(CountOverlayItemSnapshots() == documents + 1, "scroll fixtures were not removed");
    edit("1302"); before = g_lives;
    popup(); click(960, 233);
    check(g_lives == before, "single click wrote a value");
    click(960, 233); frames(4);
    check(g_lives == before + 1 && g_lastLive == 1201, "double-click did not apply the snapshot without F9");
    click(1150, 364); click(1150, 354); frames(4);
    check(CountOverlayItemSnapshots() == documents && g_lives == before + 1, "Delete did not remove just the applied snapshot");
    key(VK_ESCAPE); key(VK_DELETE); key(VK_F9);
    if (!failures) puts("PASS item presets: save, filtered Enter, arrow/wheel scroll, double-click, applied-only deletion");
    return failures;
}
