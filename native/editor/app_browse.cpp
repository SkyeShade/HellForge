/* The editor's window (app_internal.h): the header, BROWSE's panes, the status bar and the footer. */
#include <algorithm>
#include "app_internal.h"
#include "provider_apply_scope.h"
#include "icons.h"
#include "item_preset_navigation.h"
#include "item_presets.h"

namespace editorapp
{
/* Item presets are scoped to the selected Browse item. Highlighting is never a save or a stage. */
static constexpr float ITEM_PRESET_W = 154, ITEM_PRESET_H = 20, ITEM_PRESET_Y = 34;
static constexpr int ITEM_PRESET_Z = 8;
static constexpr const char* ITEM_PRESET_LIST = "item-preset-list";
static struct
{
    bool open = false, list = true, nameFocused = false;
    std::string item, name, confirmId, confirmName, lastClick;
    std::vector<ItemPresetEntry> entries, visible;
    int selected = -1;
} g_itemPresets;

void CloseItemPresetPopup()
{
    g_itemPresets = {};
    g_scroll.erase(ITEM_PRESET_LIST);
    g_seen.erase(ITEM_PRESET_LIST);
    if (g_drag.key == ITEM_PRESET_LIST) g_drag.key.clear();
}

static const Object* ItemPresetObject()
{
    const Object* item = g_view == BROWSE ? Current() : nullptr;
    return item && item->id == g_itemPresets.item ? item : nullptr;
}

static std::string ItemPresetNameKey(const std::string& name)
{
    auto first = name.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    return Lower(name.substr(first, name.find_last_not_of(" \t") - first + 1));
}

static void FilterItemPresets()
{
    auto& p = g_itemPresets;
    const std::string query = ItemPresetNameKey(p.name);
    p.visible.clear();
    for (const auto& entry : p.entries)
        if (ItemPresetNameKey(entry.name).find(query) != std::string::npos) p.visible.push_back(entry);
    p.selected = -1;
    p.lastClick.clear();
    g_seen.erase(ITEM_PRESET_LIST);
    g_scroll.erase(ITEM_PRESET_LIST);
}

static void RefreshItemPresets(const Object* item)
{
    g_itemPresets.entries = ListItemPresets(item);
    FilterItemPresets();
}

static void OpenItemPresetPopup(const Object* item)
{
    CloseItemPresetPopup();
    g_itemPresets.open = true;
    g_itemPresets.item = item->id;
    g_search.active = false;
    RefreshItemPresets(item);
}

static void ApplyHighlightedItemPreset(const Object* item)
{
    auto& p = g_itemPresets;
    if (Locked() || p.selected < 0 || p.selected >= (int)p.visible.size()) return;
    ApplyItemPreset(item, p.visible[p.selected].id);
}

static bool AppendItemPresetChars(std::string& name, const std::vector<std::string>& chars)
{
    bool edited = false;
    for (const auto& c : chars)
        if (name.size() + c.size() <= 64) { name += c; edited = true; }
    return edited;
}

static void EditItemPresetName(const std::vector<std::string>& chars, bool ctrl)
{
    auto& p = g_itemPresets;
    bool edited = !ctrl && AppendItemPresetChars(p.name, chars);
    if (Pressed(ImGuiKey_Backspace) && !p.name.empty())
    {
        size_t n = p.name.size() - 1;
        while (n > 0 && ((unsigned char)p.name[n] & 0xC0) == 0x80) --n;
        p.name.resize(n);
        edited = true;
    }
    if ((ctrl && Pressed(ImGuiKey_A)) || Pressed(ImGuiKey_Delete))
    {
        p.name.clear();
        edited = true;
    }
    if (edited) { p.list = true; p.nameFocused = true; FilterItemPresets(); }
}

bool HandleItemPresetKeys(const std::vector<std::string>& chars, bool ctrl)
{
    auto& p = g_itemPresets;
    if (!p.open) return false;
    const Object* item = ItemPresetObject();
    if (!item) { CloseItemPresetPopup(); return false; }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        if (!p.confirmId.empty()) p.confirmId.clear();
        else CloseItemPresetPopup();
        return true;
    }
    if (!p.confirmId.empty()) return true;
    if (ImGui::IsKeyPressed(ImGuiKey_F9, false)) return false; /* use the ordinary Apply action */
    EditItemPresetName(chars, ctrl);
    if (Pressed(ImGuiKey_UpArrow)) { p.list = true; p.selected = StepItemPresetHighlight(p.selected, -1, (int)p.visible.size()); }
    if (Pressed(ImGuiKey_DownArrow)) { p.list = true; p.selected = StepItemPresetHighlight(p.selected, 1, (int)p.visible.size()); }
    if (p.list && (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))
        ApplyHighlightedItemPreset(item);
    return true;
}

static void ItemPresetLabel(const Area& at, const std::string& text, float y, ImU32 colour, float size = SZ_LABEL)
{
    g_cv.Text(text, at.x + 16, at.y + y, T(size, colour, ui::BODY, ui::LEFT, at.w - 32, ITEM_PRESET_Z + 3));
}

static void DrawItemPresetConfirmation(const Object* item, const Area& at, const std::string& applied)
{
    auto& p = g_itemPresets;
    const float x = at.x, y = at.y, w = at.w, right = x + w;
    const int z = ITEM_PRESET_Z;
    g_cv.Text(p.confirmName, x + 16, y + 94, Raw(T(SZ_LABEL, TEXT, ui::BODY, ui::LEFT, w - 32, z + 3)));
    ItemPresetLabel(at, "The item's current values will stay unchanged.", 125, DIM, SZ_SMALL);
    if (Button("CANCEL", {x + 16, y + 222, 130, 36}, NORMAL, ui::Id("item-preset-cancel"), z + 2)) p.confirmId.clear();
    if (Button("DELETE PRESET", {right - 171, y + 222, 155, 36}, !Locked() && applied == p.confirmId ? DANGER : DISABLED,
        ui::Id("item-preset-confirm"), z + 2) && !p.confirmId.empty() && applied == p.confirmId && DeleteItemPreset(item, p.confirmId))
    {
        p.confirmId.clear();
        RefreshItemPresets(item);
    }
}

static void DrawItemPresetName(const Area& at)
{
    auto& p = g_itemPresets;
    const float x = at.x, y = at.y, w = at.w, right = x + w;
    const int z = ITEM_PRESET_Z;
    const float textX = x + 27, textW = w - 92;
    if (g_cv.Hit(x + 16, y + 60, w - 71, 36, ui::Id("item-preset-name")))
    {
        p.list = true;
        p.nameFocused = true;
    }
    if (g_cv.Hit(right - 55, y + 60, 39, 36, ui::Id("item-preset-toggle-list")))
    {
        p.list = !p.list;
        p.nameFocused = false;
    }
    g_cv.Rect(x + 16, y + 60, w - 32, 36, BOX, z + 1);
    g_cv.Frame(x + 16, y + 60, w - 32, 36, p.nameFocused ? BOX_FOCUS : LINE_STRONG, z + 2);
    float drawn = 0;
    if (!p.name.empty()) drawn = g_cv.Text(p.name, textX, y + 78, Raw(T(SZ_LABEL, TEXT, ui::BODY, ui::LEFT, textW, z + 3)));
    else if (!p.nameFocused) g_cv.Text("Search or name a preset", textX, y + 78, T(SZ_LABEL, DIM, ui::BODY, ui::LEFT, textW, z + 3));
    if (p.nameFocused)
        g_cv.Rect(textX + drawn + 2, y + 69, 2, 18, GOLD, z + 4);
    g_cv.Line(right - 55, y + 61, right - 55, y + 95, LINE_STRONG, z + 2);
    g_cv.Chevron({right - 45, y + 75}, {right - 35, y + 81}, {right - 25, y + 75}, DIM, z + 3, 1.5f);
}

static bool NewItemPresetName()
{
    const auto& p = g_itemPresets;
    const std::string typed = ItemPresetNameKey(p.name);
    return !typed.empty() && std::none_of(p.entries.begin(), p.entries.end(), [&](const ItemPresetEntry& e) {
        return ItemPresetNameKey(e.name) == typed;
    });
}

static void DrawItemPresetList(const Object* item, const Area& at, bool newName, const std::string& applied)
{
    auto& p = g_itemPresets;
    if (!p.list) return;
    if (p.visible.empty())
    {
        ItemPresetLabel(at, newName ? "No matches. Save to create this preset." : "No saved presets.", 128, DIM, SZ_SMALL);
        return;
    }
    const float x = at.x, y = at.y, w = at.w;
    const int z = ITEM_PRESET_Z;
    ListOpts list;
    list.x = x + 16; list.y = y + 104; list.w = w - 32; list.h = 96; list.rowH = 32;
    list.count = (int)p.visible.size(); list.selected = p.selected; list.key = ITEM_PRESET_LIST; list.focused = true; list.layer = z + 2;
    list.click = [&](int i) {
        const bool twice = ImGui::IsMouseDoubleClicked(0) && p.lastClick == p.visible[i].id;
        p.lastClick = p.visible[i].id;
        p.selected = i;
        p.nameFocused = false;
        if (twice) ApplyHighlightedItemPreset(item);
    };
    list.draw = [&](int i, float rx, float ry, float rw, float rh, bool hovered) {
        const auto& entry = p.visible[i];
        if (i == p.selected || hovered) g_cv.Rect(rx, ry, rw - 5, rh, i == p.selected ? SELECT : HOVER, z + 1);
        if (i == p.selected) g_cv.Rect(rx, ry, 3, rh, GOLD, z + 2);
        g_cv.Text(entry.name, rx + 23, ry + rh / 2, Raw(T(SZ_LABEL, TEXT, ui::BODY, ui::LEFT, rw - 96, z + 3)));
        if (entry.id == applied)
            g_cv.Text("APPLIED", rx + rw - 14, ry + rh / 2, T(SZ_SMALL, OK, ui::TITLE, ui::RIGHT, 0, z + 3));
    };
    List(list);
}

static void DrawItemPresetActions(const Object* item, const Area& at, bool newName, const std::string& applied)
{
    auto& p = g_itemPresets;
    const float x = at.x, y = at.y, right = x + at.w;
    const int z = ITEM_PRESET_Z;
    if (Button("SAVE", {x + 16, y + 232, 148, 36}, newName && !Locked() ? PRIMARY : DISABLED, ui::Id("item-preset-save"), z + 2)
        && SaveItemPreset(item, p.name))
    {
        p.name.clear();
        RefreshItemPresets(item);
    }
    const auto target = std::find_if(p.entries.begin(), p.entries.end(), [&](const ItemPresetEntry& e) { return e.id == applied; });
    if (Button("DELETE PRESET", {right - 174, y + 232, 158, 36}, !Locked() && target != p.entries.end() ? DANGER : DISABLED,
        ui::Id("item-preset-delete"), z + 2) && target != p.entries.end())
    {
        p.confirmId = target->id;
        p.confirmName = target->name;
    }
}

void DrawItemPresetPopup()
{
    auto& p = g_itemPresets;
    if (!p.open) return;
    const Object* item = ItemPresetObject();
    if (!item || g_picker.on || g_errorsPopup.on || g_lobbies.on || g_sync.on) { CloseItemPresetPopup(); return; }
    const float w = 394, h = 288, right = PANEL_W - 14;
    const float x = right - w, y = HEADER_H + ITEM_PRESET_Y + ITEM_PRESET_H + 2;
    const int z = ITEM_PRESET_Z;
    const Area at{x, y, w, h};
    if (g_cv.Hit(-10000, -10000, 20000, 20000, ui::Id("item-preset-dismiss"))) { CloseItemPresetPopup(); return; }
    g_cv.Hit(right - ITEM_PRESET_W, HEADER_H + ITEM_PRESET_Y, ITEM_PRESET_W, ITEM_PRESET_H, ui::Id("itempresets"));
    g_cv.Hit(x, y, w, h, ui::Id("item-preset-panel"));
    g_cv.Scroll(x, y, w, h, ui::Id("item-preset-panel-scroll")); /* no wheel leak through its surface */
    g_cv.Rect(x - 2, y + 4, w + 4, h + 1, C(0, 0, 0, 120), z - 1);
    g_cv.Rect(x, y, w, h, PANEL_ALT, z);
    g_cv.Frame(x, y, w, h, LINE_STRONG, z + 1);
    const std::string applied = AppliedItemPreset(item);
    const bool confirm = !p.confirmId.empty();
    g_cv.Text(confirm ? "Delete saved preset?" : "Item presets", x + 16, y + 20, T(18, GOLD, ui::TITLE, ui::LEFT, w - 32, z + 3));
    g_cv.Text(item->name, x + 16, y + 42, Raw(T(SZ_SMALL, DIM, ui::BODY, ui::LEFT, w - 32, z + 3)));
    if (confirm) { DrawItemPresetConfirmation(item, at, applied); return; }
    DrawItemPresetName(at);
    const bool newName = NewItemPresetName();
    DrawItemPresetList(item, at, newName, applied);
    ItemPresetLabel(at, "Up / Down to highlight. Enter or double-click to apply.", 216, DIM, SZ_SMALL);
    g_cv.Line(x + 16, y + 229, right - 16, y + 229, LINE_STRONG, z + 2);
    DrawItemPresetActions(item, at, newName, applied);
}

/* ---- the header ---- */
/* A view's tab (CHANGES with how many there are); a click opens the view. Returns its width. */
static float DrawTab(int v, float tx, float h)
{
    std::string label = VIEW_LABELS[v];
    if (v == CHANGES) { int n = (int)Changes().size(); if (n > 0) label += "  " + std::to_string(n); }
    float w = g_cv.Measure(label, SZ_TAB, ui::TITLE) + 22;
    uint64_t id = ui::Id("tab", (uint64_t)v);
    bool selected = g_view == v;
    if (selected) { g_cv.Rect(tx, h - 3, w, 3, GOLD, 4); g_cv.Rect(tx, 8, w, h - 11, GOLD_WASH, 2); }
    else if (g_cv.Hovered() == id) g_cv.Rect(tx, 8, w, h - 11, HOVER, 2);
    g_cv.Text(label, tx + 11, h / 2 + 1, T(SZ_TAB, selected ? GOLD : DIM, ui::TITLE));
    if (g_cv.Hit(tx, 6, w, h - 6, id)) { g_view = (View)v; g_edit.on = false; if (v == PRESETS) ScanPresets(); if (v == LOGS) LogRead(true); if (v == MODS) ScanMods(true); }
    return w;
}

/* A status chip, right to left from rx, unless it would reach the tabs; true when its action took this frame's click. Its
 * text is in the player's language already: some hold the host's name. */
static bool StatusChip(float& rx, float tabsEnd, float h, const std::string& text, ImU32 fg, ImU32 bg, uint64_t action)
{
    float w = g_cv.Measure(text, SZ_TINY, ui::TITLE, true) + 14;
    if (rx - w < tabsEnd) return false;
    bool clicked = false;
    if (action)
    {
        if (g_cv.Hovered() == action) g_cv.Frame(rx - w - 2, h / 2 - 12, w + 4, 24, fg, 4);
        clicked = g_cv.Hit(rx - w - 4, h / 2 - 14, w + 8, 28, action);
    }
    rx -= Chip(RawText{text}, rx, h / 2, fg, bg, true) + 8;
    return clicked;
}

/* The session's chip: read-only while playing with a host's stats, else hosting or joined. */
static void SessionChip(float& rx, float tabsEnd, float h)
{
    std::string host = g_session.host[0] ? std::string(g_session.host) : Translated("A FRIEND");
    if (Locked()) StatusChip(rx, tabsEnd, h, Named("READ-ONLY \xC2\xB7 HOST: {1}", {host}), PENDING, PENDING_SOFT, 0);
    else if (g_session.role == HF_SESSION_HOST)
        StatusChip(rx, tabsEnd, h, Translated(g_lobbyStats ? "HOSTING \xC2\xB7 FRIENDS PLAY WITH YOUR STATS" : "HOSTING \xC2\xB7 EVERYONE KEEPS THEIR OWN"), MOD, MOD_SOFT, 0);
    else if (g_session.role == HF_SESSION_JOINER)
        StatusChip(rx, tabsEnd, h, Named("JOINED \xC2\xB7 {1} \xC2\xB7 YOUR OWN STATS", {host}), MOD, MOD_SOFT, 0);
}

/* The status chips right to left from the close button, as many as fit before the tabs: the session, the errors (a
 * click opens them), the changes active and pending. */
static void StatusChips(int errors, int active, float tabsEnd, float h)
{
    float rx = PANEL_W - 62;
    SessionChip(rx, tabsEnd, h);
    if (errors > 0 && StatusChip(rx, tabsEnd, h, Translated(std::to_string(errors) + (errors == 1 ? " ERROR" : " ERRORS")), ERROR_, ERROR_SOFT, ui::Id("errors"))) OpenErrors();
    if (active > 0) StatusChip(rx, tabsEnd, h, Translated(std::to_string(active) + (Locked() ? " ACTIVE (HOST)" : " ACTIVE")), GOLD, GOLD_WASH, 0);
    if (PendingCount() > 0 && !Locked()) StatusChip(rx, tabsEnd, h, Translated(std::to_string(PendingCount()) + " PENDING"), PENDING, PENDING_SOFT, 0);
}

void DrawHeader(int errors, int active)
{
    float h = HEADER_H;
    g_cv.Rect(0, 0, PANEL_W, h, HEADER, 1);
    g_cv.Rect(0, h - 1, PANEL_W, 1, LINE_STRONG, 2);
    const icons::Icon* logo = icons::Logo();
    if (logo != nullptr && icons::Texture()) g_cv.Image(icons::Texture(), ImVec2(14, 9), ImVec2(40, 40), logo->uv0, logo->uv1, IM_COL32_WHITE, 4);
    else Logo(18, 15, 28);
    float x = 62;
    x += g_cv.Text("HELLFORGE", x, h / 2, T(SZ_TITLE, TEXT, ui::TITLE));
    x += 8 + g_cv.Text("EDITOR", x + 8, h / 2, T(SZ_TITLE, BRAND, ui::TITLE));
    float tx = x + 24;
    for (int v = 0; v < VIEW_COUNT; v++) tx += DrawTab(v, tx, h) + 2;
    float tabsEnd = tx + 8;
    uint64_t closeId = ui::Id("close");
    bool hovered = g_cv.Hovered() == closeId;
    g_cv.Rect(PANEL_W - 50, 12, 36, 34, hovered ? ERROR_SOFT : PANEL, 3);
    g_cv.Frame(PANEL_W - 50, 12, 36, 34, hovered ? ERROR_ : LINE_STRONG, 4);
    g_cv.Text("\xC3\x97", PANEL_W - 32, 29, T(24, hovered ? ERROR_ : DIM, ui::BODY, ui::CENTER, 0, 6));
    if (g_cv.Hit(PANEL_W - 50, 12, 36, 34, closeId)) g_host.close();
    StatusChips(errors, active, tabsEnd, h);
}

/* ---- BROWSE ---- */
/* A selected row in its tone (a stratagem category's colour), else in gold: brighter while its pane has the focus. */
static void ToneSelection(float x, float y, float w, float h, const Tone& tone, bool focused)
{
    g_cv.Rect(x, y, w, h, tone.colour ? tone.soft : focused ? SELECT : GOLD_WASH, 2);
    g_cv.Rect(x, y, 3, h, tone.colour ? tone.colour : focused ? GOLD : GOLD_DIM, 3);
}

/* The category list's rows (1080p units). */
static const float CAT_ROW_H = 31, CAT_HEAD_H = 24, CAT_GAP = 10;
/* Its scrollbar's track: top, height and thumb. */
struct CatTrack { float y, h, thumb; };

/* The category list's height (its groups' headings and categories), and where the selected one starts. */
static float CategoriesHeight(float* selTop)
{
    float total = CAT_GAP;
    for (int i = 0; i < (int)g_cats.size(); i++)
    {
        if (g_cats[i].group) { total += (i > 0 ? CAT_GAP : 0) + CAT_HEAD_H; continue; }
        if (i == g_cat) *selTop = total;
        total += CAT_ROW_H;
    }
    return total + CAT_GAP;
}

/* a category chosen with the keys is kept in view */
static void KeepCategoryInView(float selTop, float h)
{
    static int seen = -1;
    if (seen == g_cat) return;
    seen = g_cat;
    if (selTop - CAT_GAP < g_catScroll) g_catScroll = selTop - CAT_GAP;
    if (selTop + CAT_ROW_H + CAT_GAP > g_catScroll + h) g_catScroll = selTop + CAT_ROW_H + CAT_GAP - h;
}

/* the category list's scrollbar being dragged */
static void DragCategories(const CatTrack& t, float maxScroll)
{
    if (g_drag.key != "cats") return;
    if (!ImGui::IsMouseDown(0)) { g_drag.key.clear(); return; }
    float ux, uy;
    g_cv.ToUnits(ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y, &ux, &uy);
    g_catScroll = std::clamp((uy - t.y - t.thumb / 2) / std::max(1.0f, t.h - t.thumb), 0.0f, 1.0f) * maxScroll;
}

static void CategoriesScrollbar(float y0, float h, const CatTrack& t, float maxScroll, bool focused)
{
    bool dragging = g_drag.key == "cats";
    g_cv.Rect(CAT_W - 6, t.y, 3, t.h, LINE, 3);
    g_cv.Rect(CAT_W - (dragging ? 8 : 6), t.y + (t.h - t.thumb) * (g_catScroll / maxScroll), dragging ? 5.0f : 3.0f, t.thumb,
        (focused || dragging) ? GOLD : LINE_STRONG, 4);
    if (g_cv.Hit(CAT_W - 16, y0, 14, h, ui::Id("cats", 8888)))
    {
        g_drag.key = "cats"; g_drag.trackY = t.y; g_drag.trackH = t.h; g_drag.thumb = t.thumb;
    }
}

/* A category's row: its tone, how many objects it has, its marks; a click selects it. */
static void DrawCategory(int i, float y, bool focused, const MarkCache& marks)
{
    const CatItem& item = g_cats[i];
    float rh = CAT_ROW_H;
    bool selected = i == g_cat;
    uint64_t id = ui::Id("cat", (uint64_t)i);
    const catalog::Nav& nav = g_catalog.navs[item.nav];
    Tone tone = ToneOf(nav.tone);
    if (selected) ToneSelection(8, y, CAT_W - 16, rh, tone, focused);
    else if (g_cv.Hovered() == id) g_cv.Rect(8, y, CAT_W - 16, rh, HOVER, 2);
    if (tone.colour && !selected) g_cv.Rect(8, y + 9, 3, rh - 18, tone.colour, 3);
    float cw = g_cv.Text(std::to_string(g_catalog.Of(nav.id).size()), CAT_W - 20, y + rh / 2, T(SZ_SMALL, FAINT, ui::BODY, ui::RIGHT));
    /* an enemy faction's emblem left of its count, then the markers */
    float right = CAT_W - 28 - cw;
    const icons::Icon* emblem = FactionColour(nav.id) && icons::Texture() ? icons::Find(icons::FACTION, nav.id) : nullptr;
    if (emblem != nullptr)
    {
        const float size = 20;
        g_cv.Image(icons::Texture(), ImVec2(right - size, y + (rh - size) / 2), ImVec2(size, size), emblem->uv0, emblem->uv1, FactionColour(nav.id), 4);
        right -= size + 6;
    }
    auto found = marks.navs.find(nav.id);
    float mx = DrawMarks(found != marks.navs.end() ? found->second : Marks{}, right, y + rh / 2, 26);
    g_cv.Text(item.label, 22, y + rh / 2, T(SZ_LABEL, selected ? TEXT : DIM, ui::BODY, ui::LEFT, std::min(CAT_W - 80, mx - 30)));
    if (g_cv.Hit(8, y, CAT_W - 16, rh, id)) { SelectCategory(i); g_focus = CATEGORIES; }
}

void DrawCategories(float y0, float h)
{
    g_cv.Rect(0, y0, CAT_W, h, PANEL_ALT, 1);
    g_cv.Rect(CAT_W - 1, y0, 1, h, LINE, 2);
    const MarkCache& marks = Markers();
    bool focused = g_focus == CATEGORIES;
    /* Taller than the panel (a short screen, a large UI scale): it scrolls, by the wheel or its scrollbar, and a category
     * chosen with the keys is kept in view. Only whole rows are drawn, as in a List. */
    float selTop = 0, total = CategoriesHeight(&selTop);
    float maxScroll = std::max(0.0f, total - h);
    KeepCategoryInView(selTop, h);
    float wheel = g_cv.Scroll(0, y0, CAT_W, h, ui::Id("cats", 7777));
    if (wheel != 0) g_catScroll -= wheel * CAT_ROW_H * 3;
    float trackH = h - 4;
    CatTrack track{y0 + 2, trackH, std::max(24.0f, trackH * std::min(1.0f, h / std::max(1.0f, total)))};
    DragCategories(track, maxScroll);
    g_catScroll = std::clamp(g_catScroll, 0.0f, maxScroll);
    auto inside = [&](float y, float rowH) { return y >= y0 && y + rowH <= y0 + h; };
    float yy = CAT_GAP - g_catScroll;
    for (int i = 0; i < (int)g_cats.size(); i++)
    {
        if (g_cats[i].group)
        {
            yy += i > 0 ? CAT_GAP : 0;
            if (inside(y0 + yy, CAT_HEAD_H)) g_cv.Text(g_cats[i].label, 18, y0 + yy + 11, T(SZ_HEADING, FAINT, ui::TITLE));
            yy += CAT_HEAD_H;
            continue;
        }
        float y = y0 + yy;
        yy += CAT_ROW_H;
        if (inside(y, CAT_ROW_H)) DrawCategory(i, y, focused, marks);
    }
    if (maxScroll > 0) CategoriesScrollbar(y0, h, track, maxScroll, focused);
}

/* The search box (Ctrl+F), its cursor blinking while it is typed into; a click starts a search. */
static void DrawObjectSearch(float x0, float sy)
{
    bool searching = g_search.active;
    g_cv.Rect(x0 + 12, sy, OBJ_W - 24, 32, BOX, 3);
    g_cv.Frame(x0 + 12, sy, OBJ_W - 24, 32, searching ? BOX_FOCUS : BOX_EDGE, 4);
    if (g_search.text.empty() && !searching) g_cv.Text("Search   Ctrl+F", x0 + 24, sy + 16, T(SZ_SMALL, FAINT));
    else
    {
        float w = g_cv.Text(g_search.text, x0 + 24, sy + 16, Raw(T(SZ_LABEL, TEXT, ui::BODY, ui::LEFT, OBJ_W - 60)));
        if (searching && (int)(g_time * 2) % 2 == 0) g_cv.Rect(x0 + 26 + w, sy + 7, 2, 18, GOLD, 6);
    }
    if (g_cv.Hit(x0 + 12, sy, OBJ_W - 24, 32, ui::Id("objsearch"))) { g_search.active = true; g_focus = OBJECTS; }
}

/* A weapon group's chip, wrapped onto the next row where it does not fit; a click filters the list by it. */
static void GroupChip(const std::string& g, const std::string& current, const catalog::Nav* nav, float x0, float& cx, float& cy)
{
    static const std::map<std::string, std::string> shortLabels = {{"Assault Rifle", "Assault"}, {"Marksman Rifle", "Marksman"},
        {"Submachine Gun", "SMG"}, {"Energy-Based", "Energy"}};
    std::string label = shortLabels.count(g) ? shortLabels.at(g) : g;
    float w = g_cv.Measure(label, SZ_TINY, ui::TITLE) + 18;
    if (cx + w > x0 + OBJ_W - 12) { cx = x0 + 12; cy += 28; }
    uint64_t id = ui::Id("group" + g);
    bool on = g == current;
    g_cv.Rect(cx, cy, w, 22, on ? GOLD : g_cv.Hovered() == id ? HOVER : BOX, 3);
    if (!on) g_cv.Frame(cx, cy, w, 22, LINE_STRONG, 4);
    g_cv.Text(label, cx + w / 2, cy + 11, T(SZ_TINY, on ? INVERSE : DIM, ui::TITLE, ui::CENTER, 0, 5));
    if (g_cv.Hit(cx, cy, w, 22, id)) { if (g != current) { g_group[nav->id] = g; g_obj = 0; g_field = 0; } g_focus = OBJECTS; }
    cx += w + 6;
}

/* the weapon-group filter, wrapped onto as many rows as it needs; returns where the list below it starts */
static float DrawGroupFilter(const catalog::Nav* nav, float x0, float sy)
{
    std::string current = g_group.count(nav->id) ? g_group[nav->id] : "All";
    float cx = x0 + 12, cy = sy + 40;
    std::vector<std::string> groups = {"All"};
    groups.insert(groups.end(), nav->filters.begin(), nav->filters.end());
    for (auto& g : groups) GroupChip(g, current, nav, x0, cx, cy);
    return cy + 32;
}

/* A difficulty's chip ("Any", "D1" to "D11"), wrapped as the group chips are; a click filters the list by it. */
static void LevelChip(int level, const catalog::Nav* nav, float x0, float& cx, float& cy)
{
    std::string label = level == 0 ? "Any" : "D" + std::to_string(level);
    float w = g_cv.Measure(label, SZ_TINY, ui::TITLE) + 14;
    if (cx + w > x0 + OBJ_W - 12) { cx = x0 + 12; cy += 26; }
    uint64_t id = ui::Id("level" + nav->id, (uint64_t)level);
    int current = g_level.count(nav->id) ? g_level[nav->id] : 0;
    bool on = level == current;
    g_cv.Rect(cx, cy, w, 20, on ? GOLD : g_cv.Hovered() == id ? HOVER : BOX, 3);
    if (!on) g_cv.Frame(cx, cy, w, 20, LINE_STRONG, 4);
    g_cv.Text(label, cx + w / 2, cy + 10, T(SZ_TINY, on ? INVERSE : DIM, ui::TITLE, ui::CENTER, 0, 5));
    if (g_cv.Hit(cx, cy, w, 20, id)) { if (level != current) { g_level[nav->id] = level; g_obj = 0; g_field = 0; } g_focus = OBJECTS; }
    cx += w + 4;
}

/* The difficulty filter of Spawn Rosters and Compositions (Nav::levels) from ly: the rows spawning at a difficulty, by
 * their live values (AtLevel); returns where the list below it starts. */
static float DrawLevelFilter(const catalog::Nav* nav, float x0, float ly)
{
    float cx = x0 + 12, cy = ly;
    for (int level = 0; level <= 11; level++) LevelChip(level, nav, x0, cx, cy);
    return cy + 28;
}

void DrawObjects(float y0, float h)
{
    float x0 = CAT_W;
    g_cv.Rect(x0, y0, OBJ_W, h, PANEL, 1);
    g_cv.Rect(x0 + OBJ_W - 1, y0, 1, h, LINE, 2);
    float sy = y0 + 10;
    DrawObjectSearch(x0, sy);
    float ly = sy + 44;
    const catalog::Nav* nav = NavOf(g_cat);
    if (nav != nullptr && nav->hasFilters) ly = DrawGroupFilter(nav, x0, sy);
    if (nav != nullptr && nav->levels) ly = DrawLevelFilter(nav, x0, ly);
    auto objects = Objects();
    g_obj = std::clamp(g_obj, 0, std::max(0, (int)objects.size() - 1));
    const MarkCache& marks = Markers();
    bool focused = g_focus == OBJECTS;
    if (objects.empty()) g_cv.Text(!g_search.text.empty() ? "No match" : "Nothing here", x0 + 20, ly + 20, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, OBJ_W - 40));
    ListOpts o;
    o.x = x0; o.y = ly; o.w = OBJ_W - 1; o.h = y0 + h - ly - 6; o.rowH = LIST_ROW_H + 8; o.count = (int)objects.size(); o.selected = g_obj;
    o.key = "obj"; o.focused = focused;
    o.click = [](int i) { SelectObject(i); g_focus = OBJECTS; };
    o.draw = [&](int i, float x, float y, float w, float rh, bool hovered) {
        Object* object = objects[i];
        bool selected = i == g_obj;
        Tone tone = ToneOf(object->tone);
        if (selected) ToneSelection(x + 8, y + 2, w - 16, rh - 4, tone, focused);
        else if (hovered) g_cv.Rect(x + 8, y + 2, w - 16, rh - 4, HOVER, 2);
        float tx = x + 22;
        /* a page of entities keeps the emblem's room on every row, those of no known faction too, so the names line up */
        if (DrawIcon(object, x + 18, y + 5, rh - 10) || EntityPage(object)) tx = x + 18 + rh;
        g_cv.Text(object->name, tx, y + 15, T(SZ_LABEL, selected ? TEXT : DIM, ui::BODY, ui::LEFT, w - 56 - (tx - x)));
        g_cv.Text(object->subtitle, tx, y + 31, T(SZ_TINY, FAINT, ui::BODY, ui::LEFT, w - 56 - (tx - x)));
        auto found = marks.objects.find(object);
        DrawMarks(found != marks.objects.end() ? found->second : Marks{}, x + w - 10, y + rh / 2, 34);
    };
    List(o);
}

/* A header row's background: a category's darker band, and the selection or the hover over it. */
static void HeaderBackground(const Item& item, const Area& at, bool selected, bool focused, bool hovered)
{
    float x = at.x, y = at.y, lw = at.w, rowH = at.h;
    if (item.depth == 0) g_cv.Rect(x + 6, y + 2, lw - 12, rowH - 4, HEADER, 1);
    if (selected) { g_cv.Rect(x + 6, y + 1, lw - 12, rowH - 2, focused ? SELECT_HEADER : WASH_HEADER, 2); g_cv.Rect(x + 6, y + 1, 3, rowH - 2, focused ? GOLD : GOLD_DIM, 3); }
    else if (hovered) g_cv.Rect(x + 6, y + 1, lw - 12, rowH - 2, item.depth == 0 ? HOVER_HEADER : HOVER, 2); /* a dark header: only a hint */
}

/* A header row: its chevron, its marks, its title (a category's in capitals) and how many parts and fields it has. */
static void DrawHeaderItem(const Item& item, const Area& at, bool selected, bool focused, bool hovered)
{
    float x = at.x, lw = at.w, cy = at.y + at.h / 2;
    float indent = FX_LABEL + item.depth * INDENT;
    HeaderBackground(item, at, selected, focused, hovered);
    Arrow(x + indent, cy, item.open, GOLD);
    Marks marks = RowsMarks(item.rows);
    marks.mod |= item.providerFields;
    float mx = DrawMarks(marks, x + lw - 14, cy, 28);
    float right = mx < x + lw - 14 ? mx - 8 : x + lw - 18, reserve = x + lw - right;
    if (item.depth == 0)
    {
        std::string upper = item.title;
        for (char& c : upper) c = (char)toupper((unsigned char)c);
        g_cv.Text(upper, x + indent + 20, cy, T(SZ_SMALL, GOLD, ui::TITLE, ui::LEFT, lw - indent - 170 - reserve));
        g_cv.Text(item.parts > 1 ? std::to_string(item.parts) + " parts" + SEP + std::to_string(item.count) + " fields" : std::to_string(item.count) + " fields",
            right, cy, T(SZ_TINY, FAINT, ui::BODY, ui::RIGHT));
        return;
    }
    g_cv.Text(item.title, x + indent + 20, cy, T(SZ_LABEL, selected ? TEXT : DIM, ui::BODY, ui::LEFT, lw - indent - 150 - reserve));
    g_cv.Text(std::to_string(item.count) + " fields", right, cy, T(SZ_TINY, FAINT, ui::BODY, ui::RIGHT));
}

/* A value box's edge and text colour, by the value's source (staged, edited, a mod's); faint while held (locked or
 * waiting for an earlier status slot). */
static void BoxStyle(const RowView& v, bool editing, bool error, bool held, ImU32* edge, ImU32* colour)
{
    *edge = BOX_EDGE; *colour = TEXT;
    if (editing) *edge = BOX_FOCUS;
    else if (error && v.source != STAGED) *edge = ERROR_;
    else if (v.source == STAGED) { *edge = PENDING; *colour = PENDING; }
    else if (v.source == EDITED) { *edge = GOLD_DIM; *colour = GOLD; }
    else if (v.source == MODDED) *colour = IsLuaHolder(v.holder) ? LUA : MOD;
    if (held && v.source != STAGED) *colour = FAINT;
}

/* The number being typed, selected while it is fresh (the first key replaces it), and the blinking cursor. */
static void DrawEditBuffer(float bx, float bw2, float y, float rowH)
{
    float tw = g_cv.Text(g_edit.buffer, bx + bw2 - 10, y + rowH / 2, Raw(T(SZ_LABEL, TEXT, ui::BODY, ui::RIGHT, bw2 - 16)));
    if (g_edit.fresh && !g_edit.buffer.empty()) g_cv.Rect(bx + bw2 - 12 - tw, y + 7, tw + 4, rowH - 14, GOLD_SOFT, 4);
    if ((int)(g_time * 2.2f) % 2 == 0) g_cv.Rect(bx + bw2 - 8, y + 8, 2, rowH - 16, GOLD, 6);
}

/* A flag's tick box, in the value box's place at its right edge. */
static void DrawToggle(const RowView& v, const Area& at, ImU32 edge, ImU32 colour)
{
    float side = at.h - 14, x = at.x + FX_BOX + FX_BOX_W - side - 6, y = at.y + 7;
    g_cv.Rect(x, y, side, side, BOX, 3);
    g_cv.Frame(x, y, side, side, edge, 4);
    if (!v.has || v.value == 0) return;
    g_cv.Line(x + side * 0.22f, y + side * 0.52f, x + side * 0.42f, y + side * 0.74f, colour, 5, 2);
    g_cv.Line(x + side * 0.42f, y + side * 0.74f, x + side * 0.80f, y + side * 0.26f, colour, 5, 2);
}

/* A field's value box: the value (or the number being typed) in its source's colour. */
static std::string StatusValueText(const Row* row, const RowView& v)
{
    return v.status ? CustomStatusLabel(row, *v.status) : v.has ? Format(row, v.value) : "\xE2\x80\x94";
}

static void DrawValueBox(const Row* row, const RowView& v, const Area& at, bool error, bool held)
{
    float y = at.y, rowH = at.h, cy = y + rowH / 2;
    bool editing = g_edit.on && g_edit.row == row;
    float bx = at.x + FX_BOX, bw2 = FX_BOX_W;
    ImU32 edge, colour;
    BoxStyle(v, editing, error, held, &edge, &colour);
    if (row->toggle) { DrawToggle(v, at, edge, colour); return; }
    g_cv.Rect(bx, y + 4, bw2, rowH - 8, BOX, 3);
    g_cv.Frame(bx, y + 4, bw2, rowH - 8, edge, 4);
    if (editing) DrawEditBuffer(bx, bw2, y, rowH);
    else g_cv.Text(StatusValueText(row, v), bx + bw2 - 10, cy,
        T(SZ_LABEL, v.has ? colour : FAINT, ui::BODY, ui::RIGHT, bw2 - 16));
}

/* A field's badge: ERROR, LOCKED, IN ORDER, PENDING (RESET), EDITED (NEXT BOOT), LUA or MOD. EDITED for every field the
 * game took at APPLY: set_live's, and set_stat's (attachments, default magazines, status multipliers: taken when the
 * weapon is next built); NEXT BOOT only for one neither reaches, which the stats pass writes when the game next loads. */
static void DrawRowBadge(const Row* row, const RowView& v, float bxr, float cy, bool error, bool locked, bool blocked)
{
    if (error) Chip("ERROR", bxr, cy, ERROR_, ERROR_SOFT, true);
    else if (locked) Chip("LOCKED", bxr, cy, FAINT, LINE, true);
    else if (blocked && v.source != STAGED) Chip("IN ORDER", bxr, cy, FAINT, LINE, true);
    else if (v.source == STAGED) Chip(v.reset ? "PENDING RESET" : "PENDING", bxr, cy, PENDING, PENDING_SOFT, true);
    else if (v.source == EDITED) Chip(IsCustomStatusRow(row) || row->Live() || LiveStat(row) ? "EDITED" : "NEXT BOOT", bxr, cy, GOLD, GOLD_WASH, true);
    else if (v.source == MODDED && IsLuaHolder(v.holder)) Chip("LUA", bxr, cy, LUA, LUA_SOFT, true);
    else if (v.source == MODDED) Chip("MOD", bxr, cy, MOD, MOD_SOFT, true);
}

/* A roster row's weight at one difficulty: that difficulty's icon in front of its label (the HD2R Editor's); one without
 * an icon (level 11 without its mod) keeps level 1's room, so the labels line up. The label's x after it. */
static float DrawDifficultyBadge(const Row* row, float x, float lx, float cy, float rowH)
{
    if (row->difficulty <= 0 || !icons::Texture()) return lx;
    const icons::Icon* badge = icons::Find(icons::DIFFICULTY, std::to_string(row->difficulty));
    const icons::Icon* room = badge != nullptr ? badge : icons::Find(icons::DIFFICULTY, "1");
    if (room == nullptr) return lx;
    float bh = rowH - 12, bw = bh * (float)room->width / (float)room->height;
    if (badge != nullptr) g_cv.Image(icons::Texture(), ImVec2(x + lx, cy - bh / 2), ImVec2(bw, bh), badge->uv0, badge->uv1, IM_COL32_WHITE, 4);
    return lx + bw + 8;
}

/* Use the same default column, value box and tick glyph as an ordinary weapon field. */
static void DrawProviderRow(const Item& item, const Area& at, float lx, bool selected)
{
    auto face = ProviderDisplay(item.provider);
    if (!face) return;
    const float cy = at.y + at.h / 2, bx = at.x + FX_BOX;
    const std::string label = item.prefix.empty() ? face->label : item.prefix + " | " + face->label;
    g_cv.Text(label, at.x + lx, cy, Raw(T(SZ_LABEL, selected ? TEXT : DIM, ui::BODY, ui::LEFT, FX_DEFAULT_RIGHT - 96 - lx)));
    g_cv.Text(face->base, at.x + FX_DEFAULT_RIGHT, cy, Raw(T(SZ_SMALL, FAINT, ui::BODY, ui::RIGHT, 84)));
    ImU32 edge = face->editing ? BOX_FOCUS : face->staged ? PENDING : BOX_EDGE;
    ImU32 ink = face->staged ? PENDING : face->editable ? MOD : FAINT;
    if (face->tick)
    {
        RowView toggle;
        toggle.has = true;
        toggle.value = *face->tick;
        DrawToggle(toggle, at, edge, ink);
    }
    else
    {
        g_cv.Rect(bx, at.y + 4, FX_BOX_W, at.h - 8, BOX, 3);
        g_cv.Frame(bx, at.y + 4, FX_BOX_W, at.h - 8, edge, 4);
        g_cv.Text(face->value, bx + FX_BOX_W - 10, cy, Raw(T(SZ_LABEL, ink, ui::BODY, ui::RIGHT, FX_BOX_W - 16)));
    }
    if (!face->unit.empty()) g_cv.Text(face->unit, at.x + FX_UNIT, cy, Raw(T(SZ_TINY, FAINT, ui::BODY, ui::LEFT, 56)));
    Chip(face->state, at.x + at.w + FX_BADGE_RIGHT, cy, ink, LINE, true);
}

static bool DrawNonNativeItem(const Item& item, const Area& at, float lx, bool selected)
{
    if (item.row) return false;
    if (item.provider) DrawProviderRow(item, at, lx, selected);
    else g_cv.Text(item.note, at.x + lx, at.y + at.h / 2,
        T(SZ_SMALL, item.detail ? FAINT : PENDING, ui::BODY, ui::LEFT, at.w - lx - 24));
    return true;
}

static void ReadNativeProvider(const Item& item, RowView& value, bool& blocked)
{
    if (!item.provider || !item.row) return;
    const auto scoped = ProviderNativeValue(item.row, item.provider);
    const auto face = ProviderDisplay(item.provider);
    value.has = scoped.has_value();
    if (scoped) value.value = *scoped;
    if (face) value.source = face->staged ? STAGED : MODDED;
    blocked |= !face || !face->editable;
}

static std::string DefaultStatusLabel(const Row* row, const RowView& v, bool namedOnly)
{
    if (v.defaultStatus)
        return namedOnly && v.defaultStatus->empty() ? "No custom effect" : CustomStatusLabel(row, *v.defaultStatus);
    return v.hasBase ? Format(row, v.base) : "\xE2\x80\x94";
}

static RowView JoinedDisplayValue(const Item& item, const JoinedStatusView& joined, bool& blocked)
{
    RowView value = joined.NamedOnly() ? joined.named : joined.stock;
    ReadNativeProvider(item, value, blocked);
    if (joined.named.source == STAGED && value.source != STAGED)
    { value.source = STAGED; value.reset = joined.named.reset; }
    return value;
}

static std::pair<bool, bool> FieldLocks(const Item& item, const Row* displayed)
{
    if (item.namedStatus && SameStatusSelector(item.namedStatus, item.row))
        return {!LockOf(item.namedStatus).empty(), false};
    return {!LockOf(displayed).empty(), !SlotBlock(displayed).empty()};
}

static void DrawRowItem(const Item& item, const Area& at, bool selected, bool focused, bool hovered)
{
    float x = at.x, y = at.y, lw = at.w, rowH = at.h, cy = y + rowH / 2;
    const Row* row = item.row;
    if (selected) { g_cv.Rect(x + 6, y + 1, lw - 12, rowH - 2, focused ? SELECT : GOLD_WASH, 2); g_cv.Rect(x + 6, y + 1, 3, rowH - 2, focused ? GOLD : GOLD_DIM, 3); }
    else if (hovered) g_cv.Rect(x + 6, y + 1, lw - 12, rowH - 2, HOVER, 2);
    float lx = FX_LABEL + (item.depth > 0 ? (item.depth + 1) * INDENT : 0);
    if (DrawNonNativeItem(item, at, lx, selected)) return;
    lx = DrawDifficultyBadge(row, x, lx, cy, rowH);
    const auto joined = ReadJoinedStatus(row, item.namedStatus);
    const Row* displayed = joined.NamedOnly() ? item.namedStatus : row;
    auto [locked, blocked] = FieldLocks(item, displayed);
    const RowView v = JoinedDisplayValue(item, joined, blocked);
    const std::string def = DefaultStatusLabel(v.defaultStatus ? displayed : row, v, joined.NamedOnly());
    float dw = std::min(84.0f, g_cv.Measure(def, SZ_SMALL));
    float labelMax = FX_DEFAULT_RIGHT - std::max(dw, 24.0f) - 12 - lx;
    g_cv.Text(RowLabel(item, labelMax), x + lx, cy, T(SZ_LABEL, selected ? TEXT : DIM, ui::BODY, ui::LEFT, labelMax));
    g_cv.Text(def, x + FX_DEFAULT_RIGHT, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::RIGHT, 84));
    bool error = g_errors.count(CustomStatusEffectFor(row)) || g_errors.count(CustomStatusEffectFor(item.namedStatus));
    DrawValueBox(displayed, v, at, error, locked || blocked);
    if (!row->unit.empty()) g_cv.Text(row->unit, x + FX_UNIT, cy, T(SZ_TINY, FAINT, ui::BODY, ui::LEFT, 56));
    DrawRowBadge(displayed, v, x + lw + FX_BADGE_RIGHT, cy, error, locked, blocked);
}

static void DrawFieldActions(const Object* object, float y0, float presetX, float collapseX, float bw)
{
    bool anyOpen = PageOpen(object);
    if (Button(anyOpen ? "COLLAPSE ALL" : "EXPAND ALL", {collapseX, y0 + ITEM_PRESET_Y, bw, ITEM_PRESET_H},
        NORMAL, ui::Id("pageopen"))) SetPageOpen(object, !anyOpen);
    bool changed = !ItemChanges(object).empty();
    if (Button("RESET ITEM", {presetX, y0 + 11, ITEM_PRESET_W, ITEM_PRESET_H},
        changed && !Locked() ? DANGER : DISABLED, ui::Id("resetitem")) && changed) ResetItem(object);
    if (Button("ITEM PRESETS  v", {presetX, y0 + ITEM_PRESET_Y, ITEM_PRESET_W, ITEM_PRESET_H},
        g_itemPresets.open ? PRIMARY : NORMAL, ui::Id("itempresets")))
    {
        if (g_itemPresets.open) CloseItemPresetPopup();
        else OpenItemPresetPopup(object);
    }
}

void DrawFields(float y0, float h)
{
    float x0 = CAT_W + OBJ_W, w = PANEL_W - x0;
    g_cv.Rect(x0, y0, w, h, PANEL_ALT, 1);
    Object* object = Current();
    if (object == nullptr) { g_cv.Text("Select a category and an object", x0 + 24, y0 + 40, T(SZ_LABEL, FAINT)); return; }
    float hx = x0 + 20;
    if (DrawIcon(object, x0 + 20, y0 + 8, 48)) hx = x0 + 80;
    const float bw = 142, right = x0 + w - 14, presetX = right - ITEM_PRESET_W, collapseX = presetX - 8 - bw;
    DrawFieldActions(object, y0, presetX, collapseX, bw);
    g_cv.Text(object->name, hx, y0 + 24, T(20, TEXT, ui::TITLE, ui::LEFT, presetX - hx - 12));
    int edited = 0;
    /* staged or saved (ViewOf's STAGED or EDITED), without its live value: an enemy's 300 fields every frame */
    for (const Row* row : object->rows) { double saved; if ((!Locked() && PendingOf(row)) || Saved(row, &saved)) edited++; }
    int fieldCount;
    auto items = Items(object, &fieldCount);
    for (const Row* row : CustomStatusSavedRows(object))
        if ((!Locked() && PendingOf(row)) || CustomStatusSaved(row)) edited++;
    std::string sub = (object->subtitle.empty() ? "" : object->subtitle + "   ") + std::to_string(fieldCount) + " fields" +
        (edited > 0 ? "   " + std::to_string(edited) + " edited" : "");
    g_cv.Text(sub, hx, y0 + 47, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, collapseX - hx - 12));
    float hy = y0 + 70;
    g_cv.Rect(x0, hy, w, 22, HEADER, 2);
    g_cv.Text("FIELD", x0 + FX_LABEL, hy + 11, T(SZ_TINY, FAINT, ui::TITLE));
    g_cv.Text("DEFAULT", x0 + FX_DEFAULT_RIGHT, hy + 11, T(SZ_TINY, FAINT, ui::TITLE, ui::RIGHT));
    g_cv.Text("VALUE", x0 + FX_BOX + FX_BOX_W - 8, hy + 11, T(SZ_TINY, FAINT, ui::TITLE, ui::RIGHT));
    g_cv.Text("SOURCE", x0 + w + FX_BADGE_RIGHT, hy + 11, T(SZ_TINY, FAINT, ui::TITLE, ui::RIGHT));
    g_field = std::clamp(g_field, 0, std::max(0, (int)items.size() - 1));
    bool focused = g_focus == FIELDS;
    float ly = hy + 24, rh = ROW_H;
    ListOpts o;
    o.x = x0; o.y = ly; o.w = w; o.h = y0 + h - ly - 4; o.rowH = rh; o.count = (int)items.size(); o.selected = g_field; o.key = "fields"; o.focused = focused;
    o.click = [&](int i) {
        g_field = i;
        g_focus = FIELDS;
        if (items[i].header) { Toggle(items[i].key); return; }
        if (items[i].row == nullptr && !items[i].provider) return;
        float ux, uy;
        g_cv.ToUnits(ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y, &ux, &uy);
        if (ux < x0 + FX_BOX || ux > x0 + FX_BOX + FX_BOX_W) return;
        if (items[i].namedStatus) BeginStatusEdit(items[i].row, items[i].namedStatus);
        else if (items[i].row) BeginEdit(items[i].row, "", true, items[i].provider);
        else StartProviderEdit(items[i].provider);
    };
    o.rightClick = [&](int i) {
        if (items[i].provider) DiscardProviderEdit(items[i].provider);
        else if (!items[i].header && items[i].row) Revert(JoinedStatusRevertRow(items[i]));
    };
    o.draw = [&](int i, float x, float y, float lw, float rowH, bool hovered) {
        const Item& item = items[i];
        if (item.header) DrawHeaderItem(item, {x, y, lw, rowH}, i == g_field, focused, hovered);
        else DrawRowItem(item, {x, y, lw, rowH}, i == g_field, focused, hovered);
    };
    List(o);
}

/* ---- the status bar and the footer ---- */
/* A reference row: its key, when it applies, SHARED, and what it picks now (or how to pick). */
static void StatusPick(const Row* row, float cy, float maxw)
{
    RowView v = ViewOf(row);
    const Row::Option* o = v.has ? g_catalog.Reference(row->pick, v.value) : nullptr;
    float x = 18;
    x += g_cv.Text(row->key, x, cy, Raw(T(SZ_SMALL, DIM, ui::BODY, ui::LEFT, 300))) + 16;
    x += g_cv.Text(AppliesText(row), x, cy, T(SZ_SMALL, row->Live() ? FAINT : PENDING, ui::BODY, ui::LEFT, 220)) + 14;
    if (row->shared || !row->also.empty()) x += Chip("SHARED", x, cy, PENDING, PENDING_SOFT, false) + 6;
    std::string text = !row->note.empty() ? row->note : o != nullptr ? o->group + ": " + o->note :
        "Enter picks " + std::string((row->pick == "status" || CustomStatusEffectRow(row)) ? "a status effect" : row->pick == "explosion" ? "an explosion" : "a projectile");
    g_cv.Text(text, x + 6, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, std::max(40.0f, maxw - x - 6)));
}

/* A choice row: its option's note, and when it applies (an armor perk's: what the loader says of it). */
static void StatusChoice(const Row* row, float cy, float maxw)
{
    RowView v = ViewOf(row);
    const Row::Option* o = row->OptionOf(v.value);
    std::string text = o && !o->note.empty() ? o->label + ": " + o->note : row->note;
    if (IsMount(row)) text += row->choice == "rowcopy" ? "   [applies now]" : IsPod(row) ? "   [applies to pods called in after it]" :
        "   [applies to vehicles called in after it]";
    else if (HasPassives())
    {
        HfPassives state;
        g_host.api->get_passives(g_host.mod, &state);
        if (state.held || state.status[0]) text += std::string("   [") + state.status + "]";
    }
    else text += "   [this HellForge has no set_passives]";
    g_cv.Text(text, 18, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, maxw));
}

/* A number field's range as the status bar says it. */
static std::string RangeText(const Row* row)
{
    std::string range;
    Row::Range r = RangeOf(row); /* with the default in it */
    if (r.hasMin || r.hasMax)
        range = "range " + (r.hasMin ? Format(row, r.min) : std::string("-inf")) + " to " + (r.hasMax ? Format(row, r.max) : std::string("inf"));
    else range = "no published range";
    if (row->Whole()) range += ", whole numbers";
    if (row->unlimited) range = "unlimited (-1 or 0), or " + (r.hasMin ? Format(row, r.min) : std::string("1")) + " to " +
        (r.hasMax ? Format(row, r.max) : std::string("100"));
    return range;
}

/* The first two names, and how many more. */
static std::string FirstNames(const std::vector<std::string>& of)
{
    std::string names;
    for (size_t i = 0; i < of.size() && i < 2; i++) names += (i ? ", " : "") + of[i];
    if (of.size() > 2) names += " +" + std::to_string(of.size() - 2);
    return names;
}

/* weapons that reach the row only by equipping the same ammunition are named as such (bug-report-0035) */
static std::string AlsoText(const Row* row)
{
    std::string text = row->also.empty() ? "" : "also changes " + FirstNames(row->also);
    if (!row->alsoIf.empty())
        text += (text.empty() ? "also changes " : "; and ") + FirstNames(row->alsoIf) + " when they use " + row->alsoAmmo;
    return text;
}

/* After a field's facts: the mod holding its value, the other items a change reaches, or its note. */
static void StatusAside(const Row* row, const RowView& v, float x, float cy, float maxw)
{
    if (!v.holder.empty())
        g_cv.Text(Named(IsLuaHolder(v.holder) ? "Lua mod: {1} = {2}" : "Mod: {1} = {2}", {v.holder, Format(row, v.base)}), x + 10, cy,
            Raw(T(SZ_SMALL, IsLuaHolder(v.holder) ? LUA : MOD, ui::BODY, ui::LEFT, std::max(40.0f, maxw - x - 10))));
    else if (!row->also.empty() || !row->alsoIf.empty())
        g_cv.Text(AlsoText(row), x + 10, cy, T(SZ_SMALL, PENDING, ui::BODY, ui::LEFT, std::max(40.0f, maxw - x - 10)));
    else if (!row->note.empty())
        g_cv.Text(row->note, x + 10, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, std::max(40.0f, maxw - x - 10)));
}

/* A number field: its key, range, when it applies, SHARED and UNVERIFIED EFFECT, then what StatusAside says. */
static void StatusField(const Row* row, float cy, float maxw)
{
    float x = 18;
    std::string range = RangeText(row);
    x += g_cv.Text(row->key, x, cy, Raw(T(SZ_SMALL, DIM, ui::BODY, ui::LEFT, 260))) + 16;
    x += g_cv.Text(range, x, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, 240)) + 14;
    x += g_cv.Text(AppliesText(row), x, cy, T(SZ_SMALL, row->Live() ? FAINT : PENDING, ui::BODY, ui::LEFT, 220)) + 14;
    if (row->shared || !row->also.empty()) x += Chip("SHARED", x, cy, PENDING, PENDING_SOFT, false) + 6;
    if (row->unverified) x += Chip("UNVERIFIED EFFECT", x, cy, FAINT, LINE, false) + 6;
    StatusAside(row, ViewOf(row), x, cy, maxw);
}

static bool BrowseFieldHint(const Item& item, float cy, float maxw)
{
    if (item.namedStatus && SameStatusSelector(item.namedStatus, item.row))
    {
        g_cv.Text(CombinedStatusPickerNote(item.namedStatus), 18, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, maxw));
        return true;
    }
    std::string blocked = LockOf(item.row);
    if (blocked.empty()) blocked = SlotBlock(item.row);
    if (blocked.empty()) return false;
    g_cv.Text("Locked for now: " + blocked, 18, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, maxw));
    return true;
}

/* BROWSE's status bar: about the focused field (or note), or how to pick one. */
static void StatusBrowse(float cy, float maxw)
{
    auto items = Items(Current());
    const Row* row = g_focus == FIELDS && g_field < (int)items.size() ? items[g_field].row : nullptr;
    if (row == nullptr && g_focus == FIELDS && g_field < (int)items.size() && !items[g_field].note.empty())
    { g_cv.Text(items[g_field].note, 18, cy, T(SZ_SMALL, PENDING, ui::BODY, ui::LEFT, maxw)); return; }
    if (row != nullptr && BrowseFieldHint(items[g_field], cy, maxw)) return;
    if (row != nullptr && !row->pick.empty()) { StatusPick(row, cy, maxw); return; }
    if (row == nullptr) { g_cv.Text("Pick a field: \xE2\x86\x91\xE2\x86\x93 to move, \xE2\x86\x92 to go deeper, Tab to switch panes", 18, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, maxw)); return; }
    auto error = g_errors.find(CustomStatusEffectFor(row));
    if (error != g_errors.end()) { g_cv.Text("Error: " + error->second, 18, cy, T(SZ_SMALL, ERROR_, ui::BODY, ui::LEFT, maxw)); return; }
    if (!row->choice.empty()) { StatusChoice(row, cy, maxw); return; }
    StatusField(row, cy, maxw);
}

/* The other views' hints. */
static const char* ViewHint()
{
    return g_view == SEARCH ? "Every word must match, in any order. Enter or a click opens the object in BROWSE." :
        g_view == CHANGES ? "Enter jumps to the field. RESET or Backspace stages a reset, UNDO drops a pending change; APPLY writes them." :
        g_view == MODS ? "\xE2\x86\x91\xE2\x86\x93 mod   PgUp PgDn value   Enter or a click opens the field; its reset goes back to the mod's value   F5 read again" :
        g_view == PRESETS ? "Enter or IMPORT stages the selected preset; EXPORT writes your saved changes as a preset HD2R Editor reads." :
        g_view == LOGS ? "\xE2\x86\x90\xE2\x86\x92 filter   Enter switch HellForge's log / the editor's   End follow the end" :
        "Settings are saved with the editor and apply at once.";
}

static bool ProviderStatus(float cy, float width)
{
    if (g_view != BROWSE || g_focus != FIELDS) return false;
    const auto& items = Items(Current());
    if (g_field < 0 || g_field >= (int)items.size() || !items[g_field].provider) return false;
    const auto face = ProviderDisplay(items[g_field].provider);
    if (!face) return false;
    g_cv.Text(face->detail, 18, cy, Raw(T(SZ_SMALL, DIM, ui::BODY, ui::LEFT, width)));
    return true;
}

void DrawStatus(float y, float h)
{
    g_cv.Rect(0, y, PANEL_W, h, HEADER, 1);
    g_cv.Rect(0, y, PANEL_W, 1, LINE, 2);
    float cy = y + h / 2;
    if (g_toast.on && g_time - g_toast.time > 3.2f) g_toast.on = false;
    if (g_toast.on) g_cv.Text(g_toast.text, PANEL_W - 18, cy, T(SZ_SMALL, g_toast.colour, ui::BODY, ui::RIGHT, 520));
    float maxw = g_toast.on ? PANEL_W - 580 : PANEL_W - 40;
    if (!g_catalogOk) { g_cv.Text("The editor's catalogue could not be read: " + g_catalogError, 18, cy, T(SZ_SMALL, ERROR_, ui::BODY, ui::LEFT, maxw)); return; }
    if (ProviderStatus(cy, maxw)) return;
    if (g_view == BROWSE) { StatusBrowse(cy, maxw); return; }
    g_cv.Text(ViewHint(), 18, cy, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, maxw));
}

/* The footer's keys for what has the focus; closes: the key that closes the window goes in front. */
static const char* FooterHint(bool* closes)
{
    auto items = g_view == BROWSE ? Items(Current()) : std::vector<Item>{};
    bool header = g_focus == FIELDS && g_field < (int)items.size() && items[g_field].header;
    *closes = false;
    if (g_edit.on) return "Type a number   Backspace erase   Tab / \xE2\x86\x91\xE2\x86\x93 confirm   Del cancel";
    if (g_search.active) return "Type to filter   Backspace erase   Tab done   Del clear";
    if (g_view == SEARCH) return "Type to search   \xE2\x86\x91\xE2\x86\x93 select   Enter open   Backspace erase   Del clear";
    *closes = true;
    if (g_view == BROWSE && g_focus == FIELDS && header)
        return "Enter open / close   \xE2\x86\x90\xE2\x86\x92 open, close   Ctrl+\xE2\x86\x91 collapse all   Ctrl+\xE2\x86\x93 expand all   F9 apply";
    if (g_view == BROWSE && g_focus == FIELDS)
        return "\xE2\x86\x90\xE2\x86\x92 adjust (Shift x10, Ctrl \xC3\xB7" "10)   digits type a value   Del revert   F9 apply";
    return "\xE2\x86\x91\xE2\x86\x93 select   \xE2\x86\x90\xE2\x86\x92 panes   Tab next pane   Shift+Tab next tab   F9 apply";
}

void DrawFooter(float y, float h)
{
    g_cv.Rect(0, y, PANEL_W, h, FOOTER, 1);
    g_cv.Rect(0, y, PANEL_W, 1, LINE_STRONG, 2);
    if (DrawProviderFooter({0, y, PANEL_W, h})) return;
    const bool modDrafts = ProviderDraftsPending();
    bool closes;
    const char* hint = FooterHint(&closes);
    if (modDrafts && !g_edit.on && !g_search.active) hint = "F9 applies stock edits only. Mod group drafts stay staged.";
    TextOpts hintOpts = T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, PANEL_W - 560);
    if (closes) g_cv.Text(Named("{1} close", {KeyName(ToggleKey())}) + "   " + Translated(hint), 18, y + h / 2, Raw(hintOpts));
    else g_cv.Text(hint, 18, y + h / 2, hintOpts);
    float bh = 34, by = y + (h - bh) / 2, bx = PANEL_W - 14;
    int pending = PendingCount();
    bool resettable = !SavedRows().empty() || pending > 0;
    float bw = 196;
    bx -= bw;
    if (Button("RESET TO DEFAULTS", {bx, by, bw, bh}, resettable && !Locked() ? DANGER : DISABLED, ui::Id("reset"))) StageResetAll();
    bw = 110; bx -= bw + 10;
    if (Button("DISCARD", {bx, by, bw, bh}, pending > 0 && !Locked() ? NORMAL : DISABLED, ui::Id("discard"))) Discard();
    bw = 150; bx -= bw + 10;
    if (Button(provider::ApplyLabel(false, pending, modDrafts), {bx, by, bw, bh}, pending > 0 && !Locked() ? PRIMARY : DISABLED, ui::Id("apply"))) Apply();
}
} // namespace editorapp
