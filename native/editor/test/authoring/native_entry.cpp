/* Platform calls are free of game memory; actual native input/validation/apply code is included by source extraction. */
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstring>
#include <iostream>
#include "provider_authoring.h"
#include "provider_sdk.h"
#include "provider_apply_scope.h"
#include "app_provider.h"

using namespace editorapp;
using namespace editorapp::provider;
using catalog::Row;
using std::isfinite;

extern "C" {
const HfApi* FixtureApi(void);
HfMod* FixtureEditor(void);
int FixtureStart(void);
int FixtureStartLayout(unsigned);
const HfProviderLayoutApiV1* FixtureLayouts(void);
void FixturePump(void);
void FixtureUnloadAuthor(void);
unsigned FixtureBatches(unsigned);
unsigned FixtureValue(unsigned);
unsigned FixtureMask(unsigned);
}

bool Row::Whole() const { return type == HF_TYPE_U32 || type == HF_TYPE_U8 || type == HF_TYPE_I32; }
const Row::Option* Row::OptionOf(double v) const
{
    for (const auto& o : options) if (o.value == v) return &o;
    return nullptr;
}
enum { STAGED = 2 };
struct RowView { int source = 0; bool has = true, hasBase = true; double value = 300, base = 300; };
struct Edit
{
    bool on = false; const Row* row = nullptr; std::string buffer; bool fresh = false;
    ProviderRow provider; uint64_t providerRevision = 0;
};
static Edit g_edit;
static std::map<std::string, int> g_scroll;
static std::map<std::string, int> g_seen;
static Panel panel;
#ifdef REAL_LAYOUT
static Sdk sdk;
static unsigned g_frame, g_layoutVersion;
namespace catalog {
#include "native-catalog.extracted.h"
}
namespace localstats { static unsigned Version() { return 0; } }
#endif
static AuthorPage authorPage;
static std::optional<Identity> inputIdentity;
static ProviderRow input;
static int enumIndex;
static std::string buffer;
static bool replaceOnType, hostLocked;
static constexpr int ERROR_ = 1, PENDING = 2;
namespace sounds { enum { CLICK, APPLY, OPEN }; }
#ifndef REAL_LAYOUT
static unsigned stockStages;
#endif
static const Row* lastStock;
static std::string toast;
static std::vector<AuthoredGroup> layout;

static void Toast(std::string text, int) { toast = std::move(text); }
static bool RefuseLocked() { return hostLocked; }
#ifdef REAL_LAYOUT
static std::set<const Row*> fixtureHidden;
static std::string LockOf(const Row* row) { return fixtureHidden.count(row) ? "Fixture reference lock" : ""; }
#else
static std::string LockOf(const Row*) { return {}; }
#endif
static std::string SlotBlock(const Row*) { return {}; }
static RowView ViewOf(const Row*, bool = true) { return {}; }
static std::string Format(const Row*, double v) { return std::to_string(v); }
static void Sound(int) {}
static void OpenPicker(const Row*) { assert(false); }
#ifdef REAL_LAYOUT
struct Pend { double value; bool reset; std::string restoreOwner = {}; };
static std::map<const Row*, Pend> g_pending;
static unsigned g_markVersion, g_errorsVersion, g_modProviderVersion, stockSaves;
struct CatalogEntry
{
    const Object* object;
    CatalogEntry(const Object* value) : object(value) {}
    const Object* operator->() const { return object; }
    const Object* get() const { return object; }
};
struct CatalogStub
{
    std::vector<CatalogEntry> objects;
    std::map<const Row*, std::vector<const Row*>> siblings;
    const std::vector<const Row*>& Siblings(const Row* row) const
    {
        static const std::vector<const Row*> none;
        const auto it = siblings.find(row);
        return it == siblings.end() ? none : it->second;
    }
} g_catalog;
struct LiveState { std::string mod; double now, base = 100; bool read = true; };
struct Marks { bool error = false, pending = false, editor = false, mod = false, lua = false; };
struct MarkCache { unsigned version = 0, stats = 0, errors = 0; std::map<const Object*, Marks> objects; std::map<std::string, Marks> navs; };
static MarkCache g_marks;
static std::map<const Row*, std::string> g_holders, g_errors;
static std::map<const Row*, LiveState> g_live;
static LiveState& Live(const Row* row, bool = false) { return g_live[row]; }
static void SetError(const Row* row, const std::string& why) { g_errors[row] = why; ++g_errorsVersion; }
static bool IsLuaHolder(const std::string& id) { return id.rfind("lua.", 0) == 0; }
static std::vector<const Row*> fixtureSaved;
static const std::vector<const Row*>& SavedRows() { return fixtureSaved; }
static bool Saved(const Row* row, double* value)
{
    *value = 300;
    return std::find(fixtureSaved.begin(), fixtureSaved.end(), row) != fixtureSaved.end();
}
static const Pend* PendingOf(const Row* row)
{
    const auto pending = g_pending.find(row);
    return pending == g_pending.end() ? nullptr : &pending->second;
}
namespace editorapp {
#include "native-mods-types.extracted.h"
}
static std::vector<ModInfo> g_modList;
static uint64_t g_modsAt, fixtureTime;
static int g_modEntry = -1, g_modRow, g_change;
using ULONGLONG = uint64_t;
static uint64_t GetTickCount64() { return fixtureTime; }
enum View { BROWSE, MODS, CHANGES, SEARCH };
static View g_view = BROWSE;
static bool g_windowShown = true;
enum Focus { CATEGORIES, OBJECTS, FIELDS };
static Focus g_focus = CATEGORIES;
static int g_field;
static std::vector<ProviderEntry> providerEntries;
static unsigned providerEntryVersion;
static uint64_t nextProviderEntries;
static std::optional<ProviderEntry> providerReveal;
static Object* currentObject;
static Object* Current() { return currentObject; }
static bool GotoObject(const Object* object)
{
    if (currentObject != object) { g_field = 0; g_scroll["fields"] = 0; g_seen.erase("fields"); }
    currentObject = const_cast<Object*>(object);
    return true;
}
enum FixtureKey { ImGuiKey_None, ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_PageUp, ImGuiKey_PageDown,
    ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Backspace, ImGuiKey_F5, ImGuiKey_F9, ImGuiKey_Tab,
    ImGuiKey_Escape, ImGuiKey_Delete, ImGuiKey_Home, ImGuiKey_End };
static FixtureKey pressed;
static bool Pressed(FixtureKey key) { return key == pressed; }
namespace ImGui {
[[maybe_unused]] static bool IsKeyPressed(FixtureKey key, bool) { return Pressed(key); }
}
static void PressEnter(void (*keys)())
{
    pressed = ImGuiKey_Enter;
    keys();
    pressed = ImGuiKey_None;
}
static void Revert(const Row*) { assert(false && "navigation must not revert a value"); }
static std::string Lower(std::string text)
{
    for (char& c : text) c = (char)std::tolower((unsigned char)c);
    return text;
}
static uint64_t g_paintedChange;
static struct Session { char host[20] = {}; } g_session;
struct DrawnIcon { const Object* object; float x, y, size; };
static std::vector<DrawnIcon> drawnIcons;
static bool iconsAvailable = true;
static bool DrawIcon(const Object* object, float x, float y, float size)
{
    assert(object);
    drawnIcons.push_back({object, x, y, size});
    return iconsAvailable;
}
static void Chip(const std::string&, float, float, int, int, bool) {}
static bool LiveStat(const Row*) { return false; }
enum { PANEL = 20, HEADER, PENDING_SOFT, ERROR_SOFT, GOLD_WASH };
static constexpr float PANEL_W = 1260;
enum Style { PRIMARY, DISABLED, NORMAL, DANGER };
namespace editorapp { struct Area { float x, y, w, h; }; }
struct FooterButton { std::string label; Area at; Style style; uint64_t id; };
static std::vector<FooterButton> footerButtons;
static uint64_t footerClick;
namespace ui {
enum { BODY, LEFT, TITLE, RIGHT };
static uint64_t Id(const std::string& text, uint64_t salt = 0)
{
    return std::hash<std::string>{}(text) ^ (salt * 1099511628211ull);
}
static uint64_t Id(const char* name) { return std::hash<std::string>{}(name); }
}
static constexpr int FOOTER = 0, LINE_STRONG = 0, SZ_SMALL = 0, FAINT = 0, TEXT = 0;
using TextOpts = int;
using ImU32 = int;
enum { GOLD = 5, DIM, SELECT, HOVER, SZ_TINY, SZ_LABEL, FX_LABEL = 18, INDENT = 20 };
static int T(int, int, int = 0, int = 0, float = 0, int = 3) { return 0; }
static int Raw(int value) { return value; }
static struct Canvas
{
    void Rect(float, float, float, float, int, int) {}
    std::vector<std::pair<std::string, float>> labels;
    void Text(const std::string& s, float x, float, int) { labels.emplace_back(s, x); }
    std::string Fit(const std::string& s, float w, int, int, bool) { return s.substr(0, (size_t)(w / 8)); }
    float Measure(const std::string& s, int, int, bool) { return (float)s.size() * 8; }
    uint64_t Hovered() { return footerClick; }
    bool Hit(float, float, float, float, uint64_t id) { return footerClick == id; }
    float Scroll(float, float, float, float, uint64_t) { return 0; }
    bool RightClicked(uint64_t) { return false; }
} g_cv;
static struct SearchBox { bool active = false; } g_search;
static bool Locked() { return hostLocked; }
static int PendingCount() { return (int)g_pending.size(); }
static int ToggleKey() { return 8; }
static std::string KeyName(int) { return "F8"; }
static std::string Named(std::string, const std::vector<std::string>&) { return "F8 close"; }
static bool Button(const std::string& label, const Area& at, Style style, uint64_t id)
{
    footerButtons.push_back({label, at, style, id});
    return style != DISABLED && id == footerClick;
}
static constexpr const char* SEP = " \xC2\xB7 ";
static std::string Translated(const std::string& value) { return value == "Calibration" ? "Étalonnage" : value; }
static std::vector<ModInfo> LoaderMods()
{
    ModInfo native, author;
    native.id = "test.native"; native.kind = HF_MOD_STATS;
    author.id = "test.owner"; author.kind = HF_MOD_CODE;
    return {native, author};
}
struct HostStub { static void saveSoon(unsigned) {} } g_host;
static bool IsApLabel(const Row*) { return false; }
static const Row* ApSlot(const Row*, double) { assert(false); return nullptr; }
static bool Same(const Row*, double a, double b) { return a == b; }
[[maybe_unused]] static void DropOwnRound(const Row*, double) { assert(false); }
[[maybe_unused]] static std::string RefLabel(const Row*, double) { assert(false); return {}; }
[[maybe_unused]] static void ItemPresetsApplied() {}
using PendingRows = std::vector<std::pair<const Row*, Pend>>;
enum class BatchMode { Manual, Preset, Restore, ModRestore };
static unsigned stockResets;
static bool refuseReset;
static const Row* retarget = nullptr;
static void ResetRow(const Row* row, BatchMode mode = BatchMode::Manual)
{
    assert((mode == BatchMode::Manual || mode == BatchMode::ModRestore) && std::find(fixtureSaved.begin(), fixtureSaved.end(), row) != fixtureSaved.end());
    if (refuseReset) { SetError(row, "refused"); return; }
    g_errors.erase(row);
    ++stockResets;
}
static void ApplyRow(const Row* row, double, BatchMode mode = BatchMode::Manual)
{
    assert(mode == BatchMode::Manual);
    if (retarget) g_live[retarget].mod = "new.owner";
    lastStock = row;
    ++stockSaves;
}
static std::string BindRates(const std::vector<std::pair<const Row*, Pend>>&) { return {}; }
static void ToastApplied(int, const std::string&) {}
static ProviderRow currentFocus, paintedProvider;
namespace editorapp { ProviderRow FocusedProvider() { return currentFocus; } }
namespace editorapp { void Stage(const Row*, double); void Apply(); void Discard(); void StageResetAll(); }
#else
static void Stage(const Row* row, double) { lastStock = row; stockStages++; }
#endif
static ExistingPolicy NativePolicy(const Row&)
{
    ExistingPolicy p;
    p.explicitOptIn = true;
    p.hostLocked = hostLocked;
    p.hasNativeDefault = true; p.nativeDefault = 300;
    return p;
}
static bool AuthorGrant(const ExistingClaim& claim) { return claim.identity.owner == "test.owner"; }
static std::optional<AuthoredRow> FindNative(const Row* row, const ProviderRow& link)
{
    for (const auto& group : layout)
        for (const auto& member : group.rows)
            if (member.stock == row && member.identity.owner == link.owner && member.field == link.field &&
                member.identity.group == link.group && member.identity.generation == link.generation) return member;
    return {};
}
static Group* Match(const ProviderRow& row)
{
    auto* group = panel.FieldGroup(row.owner, row.group);
    return group && group->Read()->id.generation == row.generation ? group : nullptr;
}

#ifndef REAL_LAYOUT
static std::vector<AuthoredGroup> AuthorGroups(const catalog::Object&) { return layout; }
#endif
static std::set<std::string> g_open;
namespace editorapp
{
#ifdef REAL_LAYOUT
#include "native-item-type.extracted.h"
#else
struct Item
{
    bool header = false, category = false, open = false, providerFields = false;
    const Row* row = nullptr;
    std::string title, key, prefix, note;
    std::string providerOwner;
    int count = 0, parts = 0, depth = 0;
    std::vector<const Row*> rows;
    ProviderRow provider;
};
#endif
}

namespace editorapp
{
void BeginEdit(const Row*, const std::string&, bool, const ProviderRow&);
bool Valid(const Row*, double, double*, std::string*);
void CommitEdit();
#ifdef REAL_LAYOUT
static void HeaderBackground(const Item&, const Area&, bool, bool, bool) {}
static void Arrow(float, float, bool, int) {}
static void DragScroll(const ListOpts&, int&, int) {}
static void Scrollbar(const ListOpts&, int, int, int) {}
#include "native-list.extracted.h"
static bool Hidden(const Row*);
#else
[[maybe_unused]] static bool Hidden(const Row*) { return false; }
#endif
#ifdef REAL_LAYOUT
#include "native-reveal-state.extracted.h"
#include "provider-footer-state.extracted.h"
const std::vector<Item>& Items(const Object*, int* = nullptr);
std::string ModsProviderOwner();
void FocusRevealedField(int);
void MoveModInput(int);
void FocusNativeRow(const Row*);
std::string ProviderAuthorHeader(const Row*);
void Reveal(const Row*);
void Toggle(const std::string&, int);
static void SaveSettings() {}
/* These fixtures have no live game references or vehicle mounts. Draw the real scalar row model. */
static bool IsOpen(const std::string& key) { return g_open.count(key) != 0; }
static bool Swapped(const Row*, double*) { assert(false); return false; }
static void AddStatusViews(std::vector<Item>&, const Row*, int) { assert(false); }
static void AddDonorViews(std::vector<Item>&, const Row*, int, double) { assert(false); }
static void AddExplosionViews(std::vector<Item>&, const Row*, int, double) { assert(false); }
static const Row::Option* SwappedWeapon(const catalog::Category&) { return nullptr; }
static void AddSwappedCategory(std::vector<Item>&, const catalog::Category&, const Row::Option*) { assert(false); }
#endif
#include "native-entry.extracted.h"
}

#if !defined(REAL_LAYOUT)
int main()
{
    assert(FixtureStart());
    Sdk sdk;
    const HfApi* api = FixtureApi();
    panel.Bind(sdk.Bind(api, FixtureEditor(), api));
    panel.Watch(8); panel.Tick();
    auto* a = panel.FieldGroup("test.owner", "tuning");
    auto* b = panel.FieldGroup("test.foreign", "tuning");
    assert(a && b);
    const ProviderRow reused{a->Read()->id.owner, a->Read()->id.group, "limit", a->Read()->id.generation};
    const ProviderRow unrelated{b->Read()->id.owner, b->Read()->id.group, "active", b->Read()->id.generation};
    catalog::Object page;
    page.id = "weapons/Calibration";
    catalog::Row rate, stock;
    rate.object = stock.object = &page;
    rate.category = stock.category = "weapons";
    rate.target = stock.target = "Calibration";
    rate.component = stock.component = "WeaponDataComponentData";
    rate.type = stock.type = HF_TYPE_U32;
    rate.key = "cadence.standard"; rate.label = "Cadence"; rate.hasMin = rate.hasMax = true; rate.min = 100; rate.max = 1000;
    stock.key = "safe.delay"; stock.label = "Delay";
    page.rows = {&rate, &stock};
    catalog::Category section;
    section.key = page.id + "|c|handling"; section.parts.resize(1); section.parts[0].rows = page.rows;
    page.page = {section};
    layout = authorPage.Build(panel, page, 8,
        {{a->Read()->id, "Calibrate", 10, {{"limit", AddressOf(page, rate)}, {"opacity", {}}}},
         {b->Read()->id, "Monitor", 20, {{"active", {}}, {"opacity", {}}}}}, NativePolicy, AuthorGrant);
    panel.GuardDispatch([](const Request& r) { return authorPage.CanSend(panel, r.expected, r.edits, NativePolicy, AuthorGrant); });
    assert(layout.size() == 2);
    std::vector<Item> source;
    Item category;
    category.header = category.category = category.open = true;
    category.title = "Handling";
    category.key = section.key;
    category.count = 6;
    source.push_back(category);
    const auto append = [&](const Row* native, const ProviderRow& which)
    { Item item; item.row = native; item.provider = which; source.push_back(item); };
    append(&rate, {}); append(&stock, {}); append(nullptr, reused); append(nullptr, unrelated);
    std::vector<Item> rendered = source;
    const auto savedLayout = std::exchange(layout, {});
    ApplyProviderAuthorLayout(page, rendered);
    assert(rendered.size() == source.size() && rendered[1].row == &rate && !rendered[1].provider);
    layout = savedLayout;
    g_open.insert(AuthorGroupKey(layout[0]));
    g_open.insert(AuthorGroupKey(layout[1]));
    rendered = source;
    ApplyProviderAuthorLayout(page, rendered);
    assert(rendered[0].count == 5); /* One reused stock field, not an extra copy of it. */
    assert(rendered.size() == 8 && rendered[1].row == &stock && !rendered[1].provider);
    assert(rendered[2].header && rendered[2].title == "Calibrate");
    assert(rendered[3].row == &rate && rendered[3].provider == reused);
    assert(rendered[4].row == nullptr && rendered[4].provider.field == "opacity");
    assert(rendered[5].header && rendered[5].title == "Monitor");
    assert(std::count_if(rendered.begin(), rendered.end(), [&](const Item& item) { return item.row == &rate; }) == 1);
    BeginEdit(&rate, "640.5", false, reused); CommitEdit();
    assert(a->Drafts().empty() && stockStages == 0 && toast == "Whole numbers only.");
    BeginEdit(&rate, "1200", false, reused); CommitEdit();
    assert(a->Drafts().empty() && stockStages == 0 && toast.find("Allowed range:") == 0);
    BeginEdit(&rate, "740", false, reused); CommitEdit();
    assert(std::get<uint64_t>(a->Drafts().at("limit")) == 740 && stockStages == 0);

    BeginEdit(&stock, "250", false, {}); CommitEdit();
    assert(stockStages == 1 && lastStock == &stock);
    StartProviderEdit(unrelated); ApplyProvider(unrelated);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(1) == 1 && FixtureValue(1) == 1 && FixtureBatches(0) == 0);
    ApplyProvider(reused); hostLocked = true;
    panel.Tick(); FixturePump(); panel.Tick();
    assert(a->LastOutcome() == Outcome::Refused && FixtureBatches(0) == 0 && stockStages == 1);
    hostLocked = false;
    ApplyProvider(reused); panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 1 && FixtureValue(0) == 740 && FixtureMask(0) == 1);

    BeginEdit(&rate, "500", false, reused);
    FixtureUnloadAuthor(); panel.Tick();
    CommitEdit();
    assert(FixtureBatches(0) == 1 && stockStages == 1);
    std::cout << "Actual native item layout, BeginEdit/CommitEdit/ApplyProvider: original parser, both providers, stock untouched: PASS\n";
}
#else
extern "C" uint64_t FixtureRegisterPage(const char*, const char*, unsigned);
extern "C" uint64_t FixtureRegisterSection(const char*, const char*, const char*, int);

static const std::vector<Item>& Browse(const Object& object, int expectedCount)
{
    ++g_frame;
    const auto& items = Items(&object, nullptr); /* Navigation can warm this cache before DrawFields asks for the summary. */
    int count = -1;
    assert(&Items(&object, &count) == &items);
    assert(count == expectedCount && "Browse summary counts each available field once, independent of expansion");
    return items;
}

static int CheckExactPages()
{
    const auto* layoutApi = FixtureLayouts();
    panel.Bind(sdk.Bind(layoutApi->core, FixtureEditor(), layoutApi->core));
    sdk.BindLayout(layoutApi);
    const char* navs[] = {
#include "browse-categories.inc"
    };
    for (const char* nav : navs)
    {
        Object selected, sameNumber, sameCategory, ambiguous;
        selected.category = nav;
        selected.id = selected.category == "primary" ? "mod/test.owner:fixture" : "fixture/8";
        sameNumber.category = selected.category == "damage" ? "explosions" : "damage";
        sameNumber.id = selected.id;
        sameCategory.category = selected.category;
        sameCategory.id = selected.id + "-other";
        assert(!FixtureRegisterPage(nav, selected.id.c_str(), 1));
        assert(!FixtureRegisterPage(nav, selected.id.c_str(), 2));
        assert(!FixtureRegisterPage(nav, selected.id.c_str(), 3));
        assert(FixtureRegisterPage(nav, selected.id.c_str(), 0));
        g_catalog.objects = {&selected, &sameNumber, &sameCategory};
        panel.Watch(EditorPage(&selected)); panel.Tick();
        auto groups = AuthorGroups(selected);
        assert(groups.size() == 1 && groups[0].section.empty());
        assert(groups[0].rows.size() == 1 && groups[0].rows.front().field == "limit");
        const auto headerKey = AuthorGroupKey(groups[0]);
        g_open.erase(headerKey);
        assert(Browse(selected, 1).size() == 1); /* No native rows, one custom field in a collapsed group. */
        g_open.insert(headerKey);
        const auto rendered = Browse(selected, 1);
        assert(rendered.size() == 2 && rendered[0].header && rendered[1].provider.field == "limit");
        assert(AuthorGroups(sameNumber).empty() && AuthorGroups(sameCategory).empty());
        assert(Browse(sameNumber, 0).empty() && Browse(sameCategory, 0).empty());
        panel.Watch(EditorPage(&sameNumber)); panel.Tick();
        assert(panel.Snapshots().empty());
        ambiguous.category = selected.category; ambiguous.id = selected.id;
        g_catalog.objects.push_back(&ambiguous);
        panel.Watch(EditorPage(&selected)); panel.Tick();
        assert(AuthorGroups(selected).empty() && Browse(selected, 0).empty());
        g_catalog.objects.pop_back();
        panel.Watch(EditorPage(&selected)); panel.Tick();
        auto* group = panel.FieldGroup("test.owner", "page");
        assert(group && group->Stage("limit", uint64_t{91}));
        const auto before = FixtureBatches(0);
        ApplyProvider(rendered[1].provider);
        panel.Tick(); FixturePump(); panel.Tick();
        assert(FixtureBatches(0) == before + 1 && FixtureValue(0) == 91);
        FixtureUnloadAuthor(); panel.Tick();
        assert(AuthorGroups(selected).empty() && Browse(selected, 0).empty());
    }
    Object copied;
    copied.id = "mod/test.owner:fixture"; copied.category = "primary";
    Row native;
    native.object = &copied; native.key = "damage.standard"; native.label = "Damage";
    native.category = "mod:test.owner:fixture"; native.target = "test.owner:fixture"; native.ref = 8; native.component = "DamageInfo"; native.type = HF_TYPE_U32;
    copied.rows = {&native};
    catalog::Category section;
    section.key = copied.id + "|c|handling"; section.flat = true;
    section.parts.resize(1); section.parts.front().rows = copied.rows;
    copied.page = {section};
    g_catalog.objects = {&copied};
    assert(FixtureRegisterPage(copied.category.c_str(), copied.id.c_str(), 4));
    panel.Watch(EditorPage(&copied)); panel.Tick();
    auto mixed = AuthorGroups(copied);
    assert(mixed.size() == 1 && mixed[0].section == section.key && mixed[0].rows.size() == 2);
    assert(mixed[0].rows[0].field == "limit" && mixed[0].rows[1].stock == &native);
    g_open.insert(AuthorGroupKey(mixed.front()));
    const auto& closed = Browse(copied, 2);
    assert(closed.size() == 1 && closed.front().count == 2 && "closing the section does not change its field count");
    g_open.insert(section.key);
    const auto& rows = Browse(copied, 2);
    assert(rows.front().count == 2 && "section counts one custom row and one relocated native row");
    assert(rows.size() == 4 && rows[2].provider.field == "limit" && rows[3].row == &native && !rows[3].provider);
    assert(std::count_if(rows.begin(), rows.end(), [&](const Item& item) { return item.row == &native; }) == 1);
    FixtureUnloadAuthor(); panel.Tick();
    assert(AuthorGroups(copied).empty());
    const auto& stock = Browse(copied, 1);
    assert(stock.size() == 2 && stock.front().count == 1 && stock[1].row == &native && !stock[1].provider);
    std::cout << "All generated Browse categories: exact page registration, render model, edits, no leakage and retirement: PASS\n";
    return 0;
}

static bool ModMarked(const MarkCache& marks, const Object& object)
{
    const auto item = marks.objects.find(&object);
    return item != marks.objects.end() && item->second.mod;
}

static bool CategoryModMarked(const MarkCache& marks, const std::string& category)
{
    const auto nav = marks.navs.find(category);
    return nav != marks.navs.end() && nav->second.mod;
}

static void RefreshOwnership(Object* object, View view)
{
    currentObject = object;
    g_view = view;
    fixtureTime += 300; /* Enough for provider discovery, shorter than the normal Mods rescan. */
    ProviderSettingsTick(fixtureTime);
    ++g_frame; /* The editor refreshes providers before advancing the draw frame. */
}

static std::vector<ModRow> ModsFor(const std::string& owner)
{
    auto entries = ModEntries();
    for (int i = 0; i < (int)entries.size(); ++i)
        if (entries[i].mod >= 0 && g_modList[entries[i].mod].id == owner)
        {
            g_modEntry = i;
            return ModRows();
        }
    assert(false && "the loader-listed fixture owner should still be in Mods");
    return {};
}

static void PlainModsKeys() { ModsKeys(false, false); }

static void OpenModField(int index)
{
    const auto& lines = SelectedMod()->lines;
    for (int i = 0; i < (int)lines.size(); ++i)
    {
        if (index < lines[i].first || index >= lines[i].end) continue;
        g_modRow = i;
        if (!lines[i].Header()) { PressEnter(PlainModsKeys); return; }
        if (!g_open.count(lines[i].key)) PressEnter(PlainModsKeys);
    }
    assert(false && "missing mod child");
}

static void CheckNativeMods(const Row& native)
{
    const auto rows = ModsFor("test.native");
    assert(rows.size() == 1 && rows.front().stock == &native && !rows.front().provider.field);
    assert(ModSummary(*SelectedMod()).find("reset in BROWSE goes back to the mod's value") != std::string::npos);
    OpenModField(0);
    const auto& items = Items(native.object);
    assert(Current() == native.object && g_view == BROWSE && g_focus == FIELDS);
    assert(g_field >= 0 && g_field < (int)items.size() && items[g_field].row == &native);
}

static int CheckOwnership()
{
    const auto* layoutApi = FixtureLayouts();
    panel.Bind(sdk.Bind(layoutApi->core, FixtureEditor(), layoutApi->core));
    sdk.BindLayout(layoutApi);
    Object item, neighbor;
    item.id = "weapons/Calibration"; item.name = "Calibration"; item.category = "primary";
    neighbor.id = "weapons/Neighbor"; neighbor.name = "Neighbor"; neighbor.category = "primary";
    Row native;
    native.object = &item; native.key = "damage.standard"; native.label = "Stock damage";
    native.category = "weapons"; native.target = item.name; native.ref = 8; native.component = "DamageInfo";
    native.type = HF_TYPE_U32;
    item.rows = {&native};
    catalog::Category section;
    section.key = item.id + "|c|handling"; section.title = "Handling"; section.flat = true;
    section.parts.resize(1); section.parts.front().rows = item.rows;
    item.page = {section};
    Row neighborStock = native;
    neighborStock.object = &neighbor; neighborStock.target = neighbor.name; neighborStock.ref = 12;
    neighbor.rows = {&neighborStock};
    auto neighborSection = section;
    neighborSection.key = neighbor.id + "|c|handling"; neighborSection.parts.front().rows = neighbor.rows;
    neighbor.page = {neighborSection};
    g_catalog.objects = {&item, &neighbor};
    g_catalog.siblings[&native] = {&native};
    g_catalog.siblings[&neighborStock] = {&neighborStock};

    g_holders[&native] = "test.native";
    g_live[&native] = {"test.native", 640};
    ++g_markVersion;
    const auto& stock = Markers();
    assert(ModMarked(stock, item) && CategoryModMarked(stock, item.category) && !ModMarked(stock, neighbor));
    assert(RowsMarks({&native}).mod && Browse(item, 1).front().count == 1);
    RefreshOwnership(&item, MODS); ScanMods(false);
    CheckNativeMods(native);
    assert(ModsFor("test.owner").empty());

    g_holders.erase(&native);
    g_live.erase(&native);
    ++g_markVersion;
    assert(!ModMarked(Markers(), item) && !RowsMarks({&native}).mod);
    assert(FixtureRegisterPage(item.category.c_str(), item.id.c_str(), 4));
    RefreshOwnership(&neighbor, BROWSE);
    assert(panel.Snapshots().empty());
    const auto& author = Markers();
    assert(ModMarked(author, item) && CategoryModMarked(author, item.category) &&
        "the registered custom field marks its stock item and category before selection");
    assert(!ModMarked(author, neighbor));
    Object duplicate = item;
    g_catalog.objects.push_back(&duplicate);
    RefreshOwnership(&neighbor, BROWSE);
    assert(!ModMarked(Markers(), item) && !ModMarked(Markers(), duplicate) && !CategoryModMarked(Markers(), item.category));
    g_catalog.objects.pop_back();
    RefreshOwnership(&neighbor, BROWSE);
    assert(ModMarked(Markers(), item) && !ModMarked(Markers(), neighbor));
    const auto& unrelated = Browse(neighbor, 1);
    assert(unrelated.size() == 1 && !unrelated.front().providerFields);

    RefreshOwnership(&item, BROWSE);
    const auto groups = AuthorGroups(item);
    assert(groups.size() == 1 && groups[0].rows.size() == 2);
    g_open.erase(section.key);
    const auto& collapsed = Browse(item, 2);
    assert(collapsed.size() == 1 && collapsed.front().count == 2 && collapsed.front().providerFields);
    assert(!RowsMarks(collapsed.front().rows).mod && "a custom field is not a native holder");
    g_open.insert(section.key);
    g_open.insert(AuthorGroupKey(groups.front()));
    const auto& paired = Browse(item, 2);
    assert(paired.size() == 4 && paired[0].providerFields && paired[1].providerFields);
    assert(paired[2].provider.owner == "test.owner" && paired[2].provider.field == "limit" && !paired[2].row);
    assert(paired[3].row == &native && !paired[3].provider && "moving the native field does not give it a new owner");
    const auto link = paired[2].provider;
    const auto face = ProviderDisplay(link);
    assert(face && face->label == "Author limit" && face->detail.find("test.owner") != std::string::npos);

    g_holders[&native] = "test.native";
    g_live[&native] = {"test.native", 640};
    ++g_markVersion;
    g_pending[&native] = {760, false};
    auto* group = panel.FieldGroup(link.owner, link.group);
    assert(group && group->Stage(link.field, uint64_t{91}));
    ApplyProvider(link);
    RefreshOwnership(&item, BROWSE); FixturePump(); RefreshOwnership(&item, BROWSE);
    assert(FixtureBatches(0) == 1 && FixtureValue(0) == 91 && FixtureBatches(1) == 0);
    assert(g_pending.at(&native).value == 760 && stockSaves == 0 && g_live.at(&native).now == 640);

    RefreshOwnership(&item, MODS); ScanMods(false);
    assert(panel.Snapshots().empty());
    CheckNativeMods(native);
    const auto owned = ModsFor("test.owner");
    assert(owned.size() == 1 && !owned.front().stock && owned.front().provider.object == &item);
    assert(owned.front().provider.field == link && owned.front().provider.label == std::string("Page-local tuning") + SEP + "Author limit");
    assert(ModSummary(*SelectedMod()) == "1 custom field");
    currentObject = &neighbor;
    OpenModField(0);
    assert(Current() == &item && g_view == BROWSE && g_focus == FIELDS);
    RefreshOwnership(&item, BROWSE);
    const auto& revealed = Browse(item, 2);
    assert(g_field >= 0 && g_field < (int)revealed.size() && revealed[g_field].provider == link);
    assert(g_holders.size() == 1 && g_holders.at(&native) == "test.native");

    const auto lastModsScan = g_modsAt;
    FixtureUnloadAuthor();
    RefreshOwnership(&item, MODS);
    assert(fixtureTime - lastModsScan < 2000);
    ScanMods(false);
    assert(ModsFor("test.owner").empty() && "retirement invalidates the Mods cache before its ordinary rescan");
    CheckNativeMods(native);
    assert(g_holders.at(&native) == "test.native" && g_live.at(&native).now == 640);
    assert(ModMarked(Markers(), item) && !ModMarked(Markers(), neighbor));
    RefreshOwnership(&item, BROWSE);
    const auto& retired = Browse(item, 1);
    assert(retired.size() == 2 && !retired.front().providerFields && RowsMarks(retired.front().rows).mod);
    assert(retired[1].row == &native && !retired[1].provider);
    assert(g_pending.at(&native).value == 760);
    Apply();
    assert(stockSaves == 1 && lastStock == &native && FixtureBatches(0) == 1);
    assert(Browse(neighbor, 1).size() == 1);
    g_holders.erase(&native);
    g_live.erase(&native);
    ++g_markVersion;
    assert(!ModMarked(Markers(), item) && !CategoryModMarked(Markers(), item.category) &&
        "the preserved native override must not hide a stale authored marker");
    std::cout << "Paired native override and authored field: Browse marks/counts, Mods owners, scoped Apply, neighbor, retirement: PASS\n";
    return 0;
}

static void BindPages()
{
    const auto* layoutApi = FixtureLayouts();
    panel.Bind(sdk.Bind(layoutApi->core, FixtureEditor(), layoutApi->core));
    sdk.BindLayout(layoutApi);
}

struct PartPage
{
    Object item, neighbor;
    Row first, second, kept, neighborStock;
    std::string section, emptied, retained, neighborSection;

    explicit PartPage(const std::string& key, const std::string& nav = "primary")
    {
        item.id = nav == "vehicles" ? "vehicles/EXO-45 Patriot Exosuit" : "weapons/Calibration";
        neighbor.id = nav == "vehicles" ? "vehicles/Neighbor" : "weapons/Neighbor";
        item.name = "Calibration"; neighbor.name = "Neighbor"; item.category = neighbor.category = nav;
        const auto setRow = [&](Row& row, Object& page, const char* id, const char* label, uint16_t offset)
        {
            row.object = &page; row.key = id; row.label = label;
            row.category = "weapons"; row.target = page.name; row.ref = page.id == item.id ? 8 : 12;
            row.component = "DamageInfo"; row.type = HF_TYPE_U32; row.offset = offset;
        };
        setRow(first, item, "damage.standard", "First damage", 4);
        setRow(second, item, "damage.burst", "Burst damage", 8);
        setRow(kept, item, "damage.kept", "Untouched damage", 12);
        setRow(neighborStock, neighbor, "damage.standard", "Neighbor damage", 4);
        item.rows = {&first, &second, &kept};
        neighbor.rows = {&neighborStock};
        section = item.id + "|c|" + key;
        emptied = section + "|p|only";
        retained = section + "|p|mixed";
        neighborSection = neighbor.id + "|c|" + key;
        catalog::Category cat;
        cat.key = section; cat.title = "Handling";
        cat.parts.resize(2);
        cat.parts[0].key = emptied; cat.parts[0].title = "Single"; cat.parts[0].rows = {&first};
        cat.parts[1].key = retained; cat.parts[1].title = "Mixed"; cat.parts[1].rows = {&second, &kept};
        item.page = {cat};
        cat.key = neighborSection; cat.flat = true; cat.parts.resize(1);
        cat.parts[0].rows = neighbor.rows;
        neighbor.page = {cat};
        g_catalog.objects = {&item, &neighbor};
        for (const Row* row : {&first, &second, &kept, &neighborStock}) g_catalog.siblings[row] = {row};
    }

    uint64_t Register(const char* key, int legacy = 0)
    {
        return FixtureRegisterSection(item.category.c_str(), item.id.c_str(), key, legacy);
    }

    void HoldNative()
    {
        g_holders[&first] = g_holders[&second] = "test.native";
        g_live[&first] = {"test.native", 640};
        g_live[&second] = {"test.native", 470};
        ++g_markVersion;
    }
};

static const Item* Header(const std::vector<Item>& items, const std::string& key)
{
    const auto it = std::find_if(items.begin(), items.end(), [&](const Item& item) { return item.header && item.key == key; });
    return it == items.end() ? nullptr : &*it;
}

static int CheckSectionKeys()
{
    BindPages();
    PartPage pages("att:magazine");
    assert(!pages.Register("att:magazine", 1) && "legacy entity section validation must not widen");
    assert(!pages.Register("att|magazine") && "the catalogue path separator must not be admitted");
    assert(!pages.Register("att:\tmagazine") && "control characters must not be admitted");
    const std::string unbounded(HF_PROVIDER_KEY_BYTES, 'x');
    assert(!pages.Register(unbounded.c_str()) && "an unterminated section must not be admitted");
    assert(pages.Register("nonexistent"));
    RefreshOwnership(&pages.item, BROWSE);
    assert(AuthorGroups(pages.item).empty() && Browse(pages.item, 3).size() == 1);
    assert(ProviderEntries().empty() && "an unknown section must not leak into MODS");
    FixtureUnloadAuthor(); RefreshOwnership(&pages.item, BROWSE);

    const auto exact = [](PartPage& target, const char* name)
    {
        if (!target.Register(name))
        {
            std::cerr << "Exact provider refused stock section: " << name << '\n';
            return false;
        }
        RefreshOwnership(&target.item, BROWSE);
        const auto groups = AuthorGroups(target.item);
        assert(groups.size() == 1 && groups.front().section == target.section);
        assert(ProviderEntries().size() == 1 && ProviderEntries().front().section == target.section);
        assert(Browse(target.item, 4).front().count == 4 && Browse(target.neighbor, 1).front().count == 1);
        FixtureUnloadAuthor(); RefreshOwnership(&target.item, BROWSE);
        assert(ProviderEntries().empty() && Browse(target.item, 3).front().count == 3);
        return true;
    };
    const bool att = exact(pages, "att:magazine");
    const char* mountKey = "mount:EXO-45 Patriot Exosuit / left_gun";
    PartPage vehicle(mountKey, "vehicles");
    const bool mount = exact(vehicle, mountKey);
    if (!att || !mount) return 1;
    std::cout << "Stock attachment and mount sections: exact binding, legacy/invalid rejection, unknown unbound, retirement: PASS\n";
    return 0;
}

static int CheckNonflatRelocation()
{
    BindPages();
    PartPage pages("handling");
    pages.HoldNative();
    g_open.insert(pages.section);
    auto stock = Browse(pages.item, 3);
    const auto* single = Header(stock, pages.emptied);
    const auto* mixed = Header(stock, pages.retained);
    assert(stock.front().parts == 2 && stock.front().count == 3);
    assert(single && single->count == 1 && RowsMarks(single->rows).mod);
    assert(mixed && mixed->count == 2 && RowsMarks(mixed->rows).mod);

    assert(pages.Register("handling"));
    RefreshOwnership(&pages.item, BROWSE);
    const auto groups = AuthorGroups(pages.item);
    assert(groups.size() == 1 && groups.front().rows.size() == 3);
    const auto authoredKey = AuthorGroupKey(groups.front());
    const auto moved = Browse(pages.item, 4);
    const auto* authored = Header(moved, authoredKey);
    mixed = Header(moved, pages.retained);
    assert(authored && authored->count == 3 && authored->providerFields && RowsMarks(authored->rows).mod);
    bool good = true;
    if (Header(moved, pages.emptied)) { std::cerr << "Empty original subheading persists\n"; good = false; }
    if (!mixed || mixed->count != 1 || mixed->rows != std::vector<const Row*>{&pages.kept} || RowsMarks(mixed->rows).mod)
    { std::cerr << "Retained original subheading still counts or marks its relocated row\n"; good = false; }
    g_open.erase(pages.section);
    const auto& parent = Browse(pages.item, 4).front();
    if (parent.parts != 2 || parent.count != 4)
    { std::cerr << "Collapsed parent still counts the removed subheading\n"; good = false; }
    g_open.insert(pages.section); g_open.insert(authoredKey); g_open.insert(pages.retained);
    const auto& expanded = Browse(pages.item, 4);
    for (const Row* row : pages.item.rows)
        assert(std::count_if(expanded.begin(), expanded.end(), [&](const Item& entry) { return entry.row == row; }) == 1);
    assert(std::count_if(expanded.begin(), expanded.end(), [&](const Item& entry) { return entry.provider.field == "limit"; }) == 1);
    assert(Browse(pages.neighbor, 1).front().parts == 1 && !ModMarked(Markers(), pages.neighbor));

    fixtureHidden.insert(&pages.kept);
    const auto& withLock = Browse(pages.item, 4);
    if (Header(withLock, pages.retained) || withLock.front().parts != 1)
    { std::cerr << "Parent still counts the subheading with only a hidden source row left\n"; good = false; }
    fixtureHidden.erase(&pages.kept);
    FixtureUnloadAuthor(); RefreshOwnership(&pages.item, BROWSE);
    const auto& retired = Browse(pages.item, 3);
    single = Header(retired, pages.emptied); mixed = Header(retired, pages.retained);
    assert(!Header(retired, authoredKey) && retired.front().parts == 2 && retired.front().count == 3);
    assert(single && single->count == 1 && RowsMarks(single->rows).mod);
    assert(mixed && mixed->count == 2 && RowsMarks(mixed->rows).mod);
    assert(g_holders.at(&pages.first) == "test.native" && g_holders.at(&pages.second) == "test.native");
    if (!good) return 1;
    std::cout << "Non-flat native relocation: emptied/retained source subheadings, marks, counts, neighbor and restoration: PASS\n";
    return 0;
}

static const Item* SettledSelection(Object& expected, int count)
{
    if (Current() != &expected || g_view != BROWSE || g_focus != FIELDS) return nullptr;
    RefreshOwnership(&expected, BROWSE);
    const auto& items = Browse(expected, count);
    return g_field >= 0 && g_field < (int)items.size() ? &items[g_field] : nullptr;
}

static void SelectChange(const Row& row, double saved)
{
    const auto& changes = Changes();
    const auto selected = std::find_if(changes.begin(), changes.end(), [&](const Change& change) { return change.row == &row; });
    assert(selected != changes.end() && selected->value == saved);
    g_change = (int)(selected - changes.begin());
}

static int CheckRelocationNavigation()
{
    BindPages();
    PartPage pages("handling");
    pages.HoldNative();
    assert(pages.Register("handling"));
    RefreshOwnership(&pages.item, BROWSE);
    const auto groups = AuthorGroups(pages.item);
    assert(groups.size() == 1 && groups.front().rows.size() == 3);
    const auto key = AuthorGroupKey(groups.front());
    assert(!g_open.count(key));
    Stage(&pages.first, 760);
    Stage(&pages.kept, 340);
    Stage(&pages.neighborStock, 510);
    assert(g_pending.at(&pages.first).value == 760 && g_pending.at(&pages.neighborStock).value == 510);

    RefreshOwnership(&pages.neighbor, MODS); ScanMods(false);
    assert(panel.Snapshots().empty());
    const auto native = ModsFor("test.native");
    const auto selected = std::find_if(native.begin(), native.end(), [&](const ModRow& row) { return row.stock == &pages.first; });
    assert(native.size() == 2 && selected != native.end() && !selected->provider.field);
    OpenModField((int)(selected - native.begin()));
    const auto* landed = SettledSelection(pages.item, 4);
    const auto onNative = [&](const Item* value) { return value && value->row == &pages.first && !value->provider; };
    if (!onNative(landed)) std::cerr << "Native MODS Enter does not focus the relocated row after Browse refresh\n";
    const bool modsNative = onNative(landed);

    Toggle(key, 1);
    RefreshOwnership(&pages.neighbor, MODS); ScanMods(false);
    assert(ModsFor("test.native").size() == 2);
    PressEnter(PlainModsKeys);
    const auto* late = SettledSelection(pages.item, 4);
    const bool preopened = onNative(late);
    if (!preopened) std::cerr << "Native MODS Enter reuses the old frame's row index when the authored group is already open\n";

    Toggle(key, 0);
    RefreshOwnership(&pages.neighbor, MODS); ScanMods(false);
    assert(ModsFor("test.native").size() == 2);
    PressEnter(PlainModsKeys);
    g_focus = OBJECTS;
    RefreshOwnership(&pages.item, BROWSE);
    assert(g_focus == OBJECTS && !g_open.count(key) && "moving focus away must cancel the deferred field jump");

    RefreshOwnership(&pages.neighbor, MODS); ScanMods(false);
    const auto custom = ModsFor("test.owner");
    assert(custom.size() == 1 && custom.front().provider.field.field == "limit" && !custom.front().stock);
    OpenModField(0);
    landed = SettledSelection(pages.item, 4);
    assert(landed && landed->provider == custom.front().provider.field && !landed->row);

    Toggle(key, 0);
    RefreshOwnership(&pages.neighbor, CHANGES);
    SelectChange(pages.first, 760);
    PressEnter(ChangesKeys);
    landed = SettledSelection(pages.item, 4);
    const bool changesNative = onNative(landed);
    if (!changesNative) std::cerr << "Native CHANGES Enter does not focus the relocated row after Browse refresh\n";

    RefreshOwnership(&pages.neighbor, CHANGES);
    SelectChange(pages.kept, 340);
    PressEnter(ChangesKeys);
    landed = SettledSelection(pages.item, 4);
    const bool unchanged = landed && landed->row == &pages.kept && !landed->provider;
    if (!unchanged) std::cerr << "Native CHANGES Enter misses an unmoved row whose index shifted due to relocation\n";

    FixtureUnloadAuthor(); RefreshOwnership(&pages.neighbor, CHANGES);
    SelectChange(pages.first, 760);
    PressEnter(ChangesKeys);
    assert(onNative(SettledSelection(pages.item, 3)) && "after unload the same stock change jumps to the restored original row");
    assert(g_holders.at(&pages.first) == "test.native" && g_live.at(&pages.first).now == 640);
    assert(g_pending.at(&pages.first).value == 760 && g_pending.at(&pages.neighborStock).value == 510);
    assert(stockSaves == 0 && FixtureBatches(0) == 0);
    assert(g_pending.at(&pages.kept).value == 340);
    if (!modsNative || !changesNative || !preopened || !unchanged) return 1;
    std::cout << "Real MODS and CHANGES Enter: native/provider exact focus after refresh, stock and pending isolation, retirement: PASS\n";
    return 0;
}

static int CheckSharedControls()
{
    BindPages();
    Object page;
    page.category = "primary";
    page.id = "weapons/Control fixture";
    g_catalog.objects = {&page};
    assert(FixtureRegisterPage(page.category.c_str(), page.id.c_str(), 0));
    panel.Watch(EditorPage(&page)); panel.Tick();
    auto* group = panel.FieldGroup("test.owner", "page");
    assert(group);
    const ProviderRow link{"test.owner", "page", "limit", group->Read()->id.generation};
    auto snapshot = *group->Read();
    snapshot.fields[0].effective = uint64_t(1500);
    assert(group->Observe(std::move(snapshot)));
    const auto face = ProviderDisplay(link);
    assert(face && face->value == "1500" && face->detail.find("Configured: 42") != std::string::npos);
    assert(group->Stage(link.field, uint64_t(12)));
    StartProviderEdit(link);
    buffer = "-"; replaceOnType = false;
    ApplyProvider(link);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 0 && "invalid active input must not send the older valid draft");
    buffer = "34";
    StartProviderEdit(link);
    assert(buffer == "34" && "reselecting an active field must preserve typed input");
    ApplyProvider(link);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 1 && FixtureValue(0) == 34);
    assert(group->LastTiming() == Timing::NextUse && ProviderDisplay(link)->state == "CONFIGURED");
    StartProviderEdit(link);
    buffer = "0"; replaceOnType = false;
    paintedProvider = currentFocus = link;
    ApplyFocusedShortcut();
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 2 && FixtureValue(0) == 0);
    std::cout << "Observed and configured controls, invalid text, latest active Apply, exact zero: PASS\n";
    return 0;
}

#include "item_sections_fixture.h"
#include "mods_fixture.h"

int main(int argc, char** argv)
{
    if (argc > 1 && !strcmp(argv[1], "legacy-reset-unvisited")) return CheckLegacyFooterReset(false);
    if (argc > 1 && !strcmp(argv[1], "native-revert-unvisited")) return CheckUnvisitedFooterReset(false, true);
    if (argc > 1 && !strcmp(argv[1], "legacy-footer-reset")) return CheckLegacyFooterReset();
    if (argc > 1 && !strcmp(argv[1], "stale-footer-click")) return CheckStaleFooter(false);
    if (argc > 1 && !strcmp(argv[1], "stale-footer-key")) return CheckStaleFooter(true);
    if (argc > 1 && !strcmp(argv[1], "native-footer-input")) return CheckNativeFooterInput();
    if (argc > 1 && !strcmp(argv[1], "native-reset-one-page")) return CheckUnvisitedFooterReset(false);
    if (argc > 1 && !strcmp(argv[1], "native-reset-both-pages")) return CheckUnvisitedFooterReset(true);
    if (argc > 1 && !strcmp(argv[1], "native-footer-reset")) return CheckNativeFooterReset();
    if (argc > 1 && !strcmp(argv[1], "native-footer")) return CheckNativeFooter();
    if (argc > 1 && !strcmp(argv[1], "item-categories")) return CheckItemCategories();
    if (argc > 1 && !strcmp(argv[1], "category-placement")) return CheckCategoryPlacement();
    if (argc > 1 && !strcmp(argv[1], "combined-click")) return CheckCombinedApply(0);
    if (argc > 1 && !strcmp(argv[1], "combined-key")) return CheckCombinedApply(1);
    if (argc > 1 && !strcmp(argv[1], "combined-invalid")) return CheckCombinedApply(2);
    if (argc > 1 && !strcmp(argv[1], "combined-stale-input")) return CheckCombinedApply(3);
    if (argc > 1 && !strcmp(argv[1], "combined-host-lock")) return CheckCombinedApply(4);
    if (argc > 1 && !strcmp(argv[1], "declared-reset")) return CheckDeclaredReset();
    if (argc > 1 && !strcmp(argv[1], "enum-reset")) return CheckEnumReset();
    if (argc > 1 && !strcmp(argv[1], "combined-retired")) return CheckCombinedReceipt(true);
    if (argc > 1 && !strcmp(argv[1], "combined-refused")) return CheckCombinedReceipt(false);
    if (argc > 1 && !strcmp(argv[1], "combined-receipt-order")) return CheckReceiptOrdering();
    if (argc > 1 && !strcmp(argv[1], "combined-unsaved")) return CheckAcceptedWithoutSave();
    if (argc > 1 && !strcmp(argv[1], "controls")) return CheckSharedControls();
    if (argc > 1 && !strcmp(argv[1], "catalog-targets")) return CheckExactPages();
    if (argc > 1 && !strcmp(argv[1], "ownership")) return CheckOwnership();
    if (argc > 1 && !strcmp(argv[1], "mods-restore")) return CheckModRestore();
    if (argc > 1 && !strcmp(argv[1], "mods-decimal")) return CheckModDecimal();
    if (argc > 1 && !strcmp(argv[1], "mods-changes")) return CheckModChanges();
    if (argc > 1 && !strcmp(argv[1], "mods-arrows")) return CheckModArrows();
    if (argc > 1 && !strcmp(argv[1], "mods-arrow-fallback")) return CheckModArrowFallback();
    if (argc > 1 && !strcmp(argv[1], "mods-toggle")) return CheckModToggle();
    if (argc > 1 && !strcmp(argv[1], "mods-ui")) return CheckModsInteraction();
    if (argc > 1 && !strcmp(argv[1], "mods-native-links")) return CheckModNativeLinks();
    if (argc > 1 && !strcmp(argv[1], "mods-legacy-restore")) return CheckModLegacyRestore();
    if (argc > 1 && !strcmp(argv[1], "mods-item-groups")) return CheckModsItemGroups();
    if (argc > 1 && !strcmp(argv[1], "section-keys")) return CheckSectionKeys();
    if (argc > 1 && !strcmp(argv[1], "nonflat")) return CheckNonflatRelocation();
    if (argc > 1 && !strcmp(argv[1], "relocation-navigation")) return CheckRelocationNavigation();
    assert(FixtureStartLayout(argc > 1 ? 2 : 1));
    const auto* layoutApi = FixtureLayouts();
    const HfApi* api = layoutApi->core;
    panel.Bind(sdk.Bind(api, FixtureEditor(), api));
    panel.Watch(8); panel.Tick();
    auto* a = panel.FieldGroup("test.owner", "tuning");
    auto* b = panel.FieldGroup("test.foreign", "tuning");
    assert(a && b);
    panel.GuardDispatch([](const Request& r) { return authorPage.CanSend(panel, r.expected, r.edits, NativePolicy, AuthorGrant); });
    catalog::Object page;
    page.id = "weapons/Calibration"; page.category = "primary";
    g_catalog.objects = {&page};
    catalog::Row damage, handling;
    damage.object = handling.object = &page;
    damage.category = handling.category = "weapons";
    damage.target = handling.target = "Calibration";
    damage.component = "DamageInfo"; damage.ref = 22;
    handling.component = "WeaponDataComponentData"; handling.ref = 8;
    damage.type = handling.type = HF_TYPE_U32;
    damage.key = "damage.standard"; damage.label = "Standard damage";
    damage.hasMin = damage.hasMax = true; damage.min = 100; damage.max = 1000;
    handling.key = "fixed.delay"; handling.label = "Delay";
    handling.component = "WeaponDataComponentData"; handling.ref = 8;
    page.rows = {&damage, &handling};
    catalog::Category section;
    section.key = page.id + "|c|handling"; section.parts.resize(1); section.parts[0].rows = page.rows;
    section.parts[0].prefix = "Stock direct hit";
    page.page = {section};

    /* Wrong-core or absent layout capability preserves the already supported ordinary provider presentation. */
    HfProviderLayoutApiV1 wrong = *layoutApi;
    wrong.core = nullptr;
    sdk.BindLayout(&wrong);
    assert(AuthorGroups(page).empty());
    sdk.BindLayout(layoutApi);
    layout = AuthorGroups(page);
    assert(layout.size() == 2 && layout[0].title == "Author calibration" && layout[1].title == "Independent monitor");
    for (const auto& group : layout) g_open.insert(AuthorGroupKey(group));
    std::vector<Item> source;
    Item category;
    category.header = category.category = category.open = true;
    category.title = "Handling"; category.key = section.key; category.count = 6;
    source.push_back(category);
    const auto append = [&](const Row* native, const ProviderRow& which)
    { Item item; item.row = native; item.provider = which; source.push_back(item); };
    const ProviderRow power{a->Read()->id.owner, "tuning", "limit", a->Read()->id.generation};
    const ProviderRow monitor{b->Read()->id.owner, "tuning", "active", b->Read()->id.generation};
    append(&damage, {}); append(&handling, {}); append(nullptr, power); append(nullptr, monitor);
    ApplyProviderAuthorLayout(page, source);
    const auto first = std::find_if(source.begin(), source.end(), [&damage](const Item& item) { return item.row == &damage; });
    assert(first != source.end() && !first->provider);
    assert(std::count_if(source.begin(), source.end(), [&damage](const Item& item) { return item.row == &damage; }) == 1);
    if (argc > 1) assert(first == source.begin() + 1); /* two providers requested it: keep the original placement */
    else
    {
        assert(first->prefix == "Stock direct hit");
        assert((first - 1)->provider == power && (first + 1)->provider.field == "opacity");
    }
    assert(source[0].count == 6); /* a native reference is not an extra provider field */
    assert(source[0].parts == 2);
    const auto& legacy = Browse(page, 6);
    assert(legacy.front().count == 6 && "legacy custom fields count once even when regrouped");

    BeginEdit(first->row, "1100", false, first->provider); CommitEdit();
    assert(g_pending.empty() && toast.find("Allowed range:") == 0);
    BeginEdit(first->row, "740", false, first->provider); CommitEdit();
    assert(g_pending.at(&damage).value == 740 && a->Drafts().empty() && b->Drafts().empty());
    StartProviderEdit(monitor); ApplyProvider(monitor);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(1) == 1 && FixtureValue(1) == 1 && FixtureBatches(0) == 0 && stockSaves == 0);
    hostLocked = true;
    paintedProvider = currentFocus = first->provider;
    ApplyFocusedShortcut();
    assert(stockSaves == 0 && g_pending.count(&damage) == 1);
    hostLocked = false;
    ApplyFocusedShortcut();
    assert(stockSaves == 1 && lastStock == &damage && g_pending.empty() && FixtureBatches(0) == 0);
    assert(a->Stage("limit", uint64_t{17})); ApplyProvider(power);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 1 && FixtureValue(0) == 17 && stockSaves == 1);
    FixtureUnloadAuthor(); panel.Tick();
    assert(AuthorGroups(page).size() == 1 && AuthorGroups(page).front().identity.owner == "test.foreign");
    std::cout << "Registered production metadata through real F8 layout, typed owner Apply and unmodified stock Stage/Apply: PASS\n";
}
#endif
