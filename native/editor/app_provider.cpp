/* Render-independent provider model; F8's normal browsing code draws the native rows and value controls. */
#include "app_provider.h"
#include "app_internal.h"
#include "provider_sdk.h"
#include "provider_authoring.h"
#include <algorithm>
#include <cstring>

namespace editorapp
{
using namespace provider;

static Panel panel;
static Sdk sdk;
static ProviderRow input, paintedProvider;
static AuthorPage authorPage;
static std::vector<ProviderEntry> providerEntries, legacyModEntries;
static unsigned providerEntryVersion;
static bool providerResets;
static std::vector<ProviderRow> resetRows;
static std::map<uint64_t, std::vector<ProviderEntry>> legacyResetRows;
static uint64_t nextProviderEntries;
static std::optional<ProviderEntry> providerReveal;
struct PendingNativeReveal { const Object* object = nullptr; const Row* row = nullptr; int index = 0; };
static PendingNativeReveal nativeReveal;
/* Registration supplies presentation, not authority over an engine row. There is no checked
 * owned-field authorization here; every reused native control retains the stock edit path. */
static bool AuthorGrant(const ExistingClaim&)
{
    return false;
}

static ExistingPolicy NativePolicy(const Row& row)
{
    double saved = 0;
    ExistingPolicy policy;
    policy.hostLocked = Locked();
    policy.nativeBlocked = !LockOf(&row).empty() || !SlotBlock(&row).empty();
    policy.hasStockDraftOrSaved = PendingOf(&row) || Saved(&row, &saved);
    const auto view = ViewOf(&row, false);
    policy.hasNativeDefault = view.hasBase;
    policy.nativeDefault = view.base;
    return policy;
}
static std::optional<Identity> inputIdentity, staleInputIdentity;
static unsigned staleInputFrame;
static std::string buffer;
static bool replaceOnType;
static int enumIndex;

static const HfApi* Attest()
{
#ifdef HF_PROVIDER_API_EXPORT
    const auto loader = GetModuleHandleW(L"hellforge_modloader.dll");
    if (loader)
    {
        const auto attest = reinterpret_cast<HfProviderApiExport>(GetProcAddress(loader, HF_PROVIDER_API_EXPORT));
        if (attest) return attest();
    }
#endif
    return nullptr;
}

#ifdef HF_PROVIDER_LAYOUT_EXPORT
static const HfProviderLayoutApiV1* AttestLayouts()
{
    const auto loader = GetModuleHandleW(L"hellforge_modloader.dll");
    if (!loader) return nullptr;
    const auto attest = reinterpret_cast<HfProviderLayoutExport>(GetProcAddress(loader, HF_PROVIDER_LAYOUT_EXPORT));
    return attest ? attest() : nullptr;
}
#endif

void InitProviderSettings(const Host& host)
{
    paintedProvider = {};
    CloseProviderSettings();
    panel.Bind(sdk.Bind(host.api, host.mod, Attest()));
#ifdef HF_PROVIDER_LAYOUT_EXPORT
    if (panel.Bound()) sdk.BindLayout(AttestLayouts());
#endif
    authorPage = {};
    providerEntries.clear();
    legacyModEntries.clear();
    providerResets = false;
    resetRows.clear();
    legacyResetRows.clear();
    staleInputIdentity.reset();
    ++providerEntryVersion;
    ++g_markVersion;
    nextProviderEntries = 0;
    providerReveal.reset();
    nativeReveal = {};
    panel.GuardDispatch([](const Request& request)
    {
        return authorPage.CanSend(panel, request.expected, request.edits, NativePolicy, AuthorGrant);
    });
}

static uint64_t Weapon(const Object* object)
{
    if (!object) return 0;
    std::vector<WeaponRow> rows;
    rows.reserve(object->rows.size());
    for (const Row* row : object->rows)
        rows.push_back({row->category, row->target, row->ref, row->component.find("ComponentData") != std::string::npos});
    return WeaponPage(object->category, object->id, rows);
}

static bool ExactPageObject(const Object* object)
{
    return object && object->visible && !object->id.empty() && !object->category.empty();
}

static PageTarget EditorPage(const Object* object)
{
    if (!object || !object->visible) return {};
    if (!ExactPageObject(object) ||
        std::count_if(g_catalog.objects.begin(), g_catalog.objects.end(), [&](const auto& page) {
            return ExactPageObject(page.get()) && page->category == object->category && page->id == object->id;
        }) != 1) return Weapon(object);
    return {Weapon(object), object->category, object->id};
}

static void RefreshProviderEntries(uint64_t now);
static void RefreshProviderResets();
static void ResolveProviderReveal();
static void ResolveNativeReveal();

static void ShowProviderApplyIssues()
{
    const auto issues = panel.TakeApplyIssues();
    std::string message;
    const auto add = [&](const char* line)
    {
        if (!message.empty()) message += " ";
        message += line;
    };
    if (issues.refusedGroups) add("Some mod groups refused edits. Their edits remain staged.");
    if (issues.expiredDrafts) add("Some mod drafts were cleared because their source changed.");
    if (issues.unsavedGroups) add("Some mod edits applied but could not be saved.");
    if (!message.empty()) Toast(message, ERROR_);
}

void ProviderSettingsTick(uint64_t now)
{
    static uint64_t next;
    if (!panel.Bound() || now < next) return;
    next = now + 125;
    panel.Watch(g_windowShown && g_view == BROWSE ? EditorPage(Current()) : PageTarget{});
    if (!g_windowShown || g_view != MODS || !panel.Open(ModsProviderOwner())) panel.Close();
    RefreshProviderEntries(now);
    panel.Tick();
    if (g_windowShown) ShowProviderApplyIssues();
    authorPage.Prune(panel);
    RefreshProviderResets();
    if (providerReveal || nativeReveal.row) ++g_layoutVersion; /* The watched page can change before the next frame. */
    ResolveProviderReveal();
    ResolveNativeReveal();
}

static void AddProviderGroup(std::vector<Item>& items, const Snapshot& snapshot, int depth)
{
    for (const auto& field : snapshot.fields)
    {
        Item item;
        item.depth = depth;
        item.key = "provider|" + snapshot.id.owner + "|" + snapshot.id.group + "|" + field.definition.key;
        item.prefix = snapshot.title;
        item.provider = {snapshot.id.owner, snapshot.id.group, field.definition.key, snapshot.id.generation};
        items.push_back(std::move(item));
    }
}

/* The old resource-and-section route has no entry in the exact-page index. */
static void RememberLegacyResetRows(const Snapshot& snapshot, const Object& object, const std::string& section)
{
    if (!snapshot.placement.resource || !snapshot.placement.id.empty()) return;
    auto [at, added] = legacyResetRows.try_emplace(snapshot.id.generation);
    if (!added) return;
    for (const Field& field : snapshot.fields)
        at->second.push_back({&object, {snapshot.id.owner, snapshot.id.group, field.definition.key, snapshot.id.generation},
            section, {}, {}, {}, {}});
    RefreshProviderResets();
}

std::vector<Item> WeaponProviderItems(const Object& object, const std::string& section, int depth)
{
    std::vector<Item> items;
    if (!panel.Bound()) return items;
    const auto weapon = Weapon(&object);
    for (auto* snapshot : panel.Snapshots())
        if (Attached(snapshot->placement, weapon, object.id, section))
        {
            AddProviderGroup(items, *snapshot, depth);
            RememberLegacyResetRows(*snapshot, object, section);
        }
    return items;
}

static std::vector<AuthoredGroup> AuthorGroups(const Object& object)
{
    const auto weapon = EditorPage(&object);
    if (!weapon) return {};
    auto layouts = sdk.Layouts(weapon, panel.Snapshots());
    return authorPage.Build(panel, object, weapon, layouts, NativePolicy, AuthorGrant);
}

static std::string AuthorGroupKey(const AuthoredGroup& group)
{
    if (!group.categoryKey.empty()) return group.categoryKey;
    return group.section + "|authored|" + group.identity.owner + "|" + group.identity.group;
}

const std::vector<ProviderEntry>& ProviderEntries() { return providerEntries; }
const std::vector<ProviderEntry>& LegacyModEntries() { return legacyModEntries; }
unsigned ProviderEntryVersion() { return providerEntryVersion; }

static std::optional<AuthoredGroup> ProviderOnlyGroup(const Snapshot& snapshot, const AuthorLayout& layout,
    const catalog::Category* section = nullptr)
{
    if (!AuthorPage::LayoutFits(layout, snapshot)) return {};
    AuthoredGroup group{snapshot.id, layout.title, section ? section->key : std::string{}, layout.order, 0, {},
        AuthorPage::CategoryKey(snapshot)};
    for (const auto& member : layout.fields)
        if (!member.native && member.reference.empty())
            group.rows.push_back({snapshot.id, member.field, nullptr, {}, {}});
    return group;
}

static std::optional<AuthoredGroup> PublishedGroup(const Object* object, const Snapshot& snapshot)
{
    if (!object)
        return snapshot.placement.untargeted ? ProviderOnlyGroup(snapshot, AuthorPage::RegisteredLayout(snapshot)) : std::nullopt;
    const PageTarget target{0, object->category, object->id};
    if (!TargetMatches(snapshot.placement, target)) return {};
    if (snapshot.placement.position != CategoryPosition::None && !AuthorPage::CategoryAnchor(snapshot, *object, target)) return {};
    const auto* section = AuthorPage::Section(snapshot, *object, target);
    if (!section && !snapshot.placement.section.empty()) return {};
    const auto layouts = sdk.Layouts(target, {&snapshot});
    return layouts.size() == 1 ? ProviderOnlyGroup(snapshot, layouts.front(), section) : std::nullopt;
}

static void AppendProviderEntries(std::vector<ProviderEntry>& entries, const Snapshot& snapshot, const Object* object,
    std::vector<ProviderRow>& resets)
{
    const auto group = PublishedGroup(object, snapshot);
    if (!group) return;
    const std::string header = AuthorGroupKey(*group);
    for (const auto& member : group->rows)
    {
        const auto found = std::find_if(snapshot.fields.begin(), snapshot.fields.end(),
            [&](const Field& field) { return field.definition.key == member.field; });
        if (found == snapshot.fields.end()) continue;
        const auto& def = found->definition;
        const ProviderRow row{snapshot.id.owner, snapshot.id.group, member.field, snapshot.id.generation};
        if (ConfiguredReset(*found)) resets.push_back(row);
        entries.push_back({object, row, group->section, header, group->title + SEP + (def.title.empty() ? member.field : def.title),
            Text(def, found->base), Text(def, found->effective)});
    }
}

using ProviderTargets = std::map<std::pair<std::string, std::string>, const Object*>;

/* A legacy resource may be shown on multiple pages. Mods needs one exact item, not the first page visited. */
static std::pair<const Object*, const catalog::Category*> LegacyModTarget(const Placement& placement, const ProviderTargets& targets,
    bool& attached)
{
    std::pair<const Object*, const catalog::Category*> match{};
    for (const auto& page : g_catalog.objects)
    {
        const auto* object = page.get();
        if (!ExactPageObject(object)) continue;
        const auto weapon = Weapon(object);
        if (!TargetMatches(placement, weapon)) continue;
        for (const auto& section : object->page)
        {
            if (!Attached(placement, weapon, object->id, section.key)) continue;
            attached = true;
            if (match.first || targets.at({object->category, object->id}) != object) return {};
            match = {object, &section};
        }
    }
    return match;
}

static void AppendLegacyModEntries(std::vector<ProviderEntry>& entries, const Snapshot& snapshot, const ProviderTargets& targets,
    std::vector<ProviderRow>& resets)
{
    bool attached = false;
    const auto [item, section] = LegacyModTarget(snapshot.placement, targets, attached);
    // A legacy field can have several Browse locations but only one saved value.
    if (attached) for (const auto& field : snapshot.fields)
        if (ConfiguredReset(field))
            resets.push_back({snapshot.id.owner, snapshot.id.group, field.definition.key, snapshot.id.generation});
    if (!item) return;
    for (const Field& field : snapshot.fields)
    {
        const auto& def = field.definition;
        entries.push_back({item, {snapshot.id.owner, snapshot.id.group, def.key, snapshot.id.generation},
            section->key, {}, snapshot.title + SEP + (def.title.empty() ? def.key : def.title),
            Text(def, field.base), Text(def, field.effective)});
    }
}

static std::vector<ProviderEntry> BuildProviderEntries(const std::map<uint64_t, Snapshot>& snapshots,
    std::vector<ProviderEntry>& legacy, std::vector<ProviderRow>& resets)
{
    std::vector<ProviderEntry> entries;
    if (snapshots.empty()) return entries;
    ProviderTargets targets;
    for (const auto& object : g_catalog.objects)
        if (ExactPageObject(object.get()) && !targets.emplace(std::make_pair(object->category, object->id), object.get()).second)
            targets[{object->category, object->id}] = nullptr; /* same exact target twice: neither one */
    for (const auto& [generation, snapshot] : snapshots)
    {
        auto at = targets.find({snapshot.placement.category, snapshot.placement.id});
        if (snapshot.placement.untargeted) AppendProviderEntries(entries, snapshot, nullptr, resets);
        else if (snapshot.placement.resource) AppendLegacyModEntries(legacy, snapshot, targets, resets);
        else if (at != targets.end() && at->second) AppendProviderEntries(entries, snapshot, at->second, resets);
    }
    return entries;
}

static void RefreshProviderEntries(uint64_t now)
{
    if (!g_windowShown) { nextProviderEntries = 0; return; }
    if (now < nextProviderEntries) return;
    nextProviderEntries = now + 250;
    std::vector<ProviderEntry> legacy;
    const auto& snapshots = sdk.BrowseSnapshots(g_view == MODS ? ModsProviderOwner() : std::string{});
    resetRows.clear();
    auto entries = BuildProviderEntries(snapshots, legacy, resetRows);
    std::set<std::string> owners;
    for (const auto& row : resetRows) owners.insert(row.owner);
    panel.RefreshForReset(std::move(owners));
    if (entries == providerEntries && legacy == legacyModEntries) return;
    if (!(entries == providerEntries)) ++g_markVersion;
    providerEntries = std::move(entries);
    legacyModEntries = std::move(legacy);
    ++providerEntryVersion;
}

/* A click belongs to the field painted before a list refresh, not its current index. */
static bool ConfirmPaintedProvider(const ProviderRow& row)
{
    if (row && row == paintedProvider) return true;
    Toast("The focused mod field changed. Review the field before editing.", PENDING);
    return false;
}

void RevealProviderEntry(const ProviderEntry& entry)
{
    if (!entry.object)
    {
        if (g_view == MODS && entry.field == FocusedProvider() && ConfirmPaintedProvider(entry.field))
            StartProviderEdit(entry.field);
        return;
    }
    if (!GotoObject(entry.object)) return;
    g_view = BROWSE;
    g_focus = FIELDS;
    if (!entry.section.empty()) Toggle(entry.section, 1);
    if (!entry.header.empty()) Toggle(entry.header, 1);
    nativeReveal = {};
    providerReveal = entry;
}

static const ProviderEntry* ProviderDestination(const ProviderRow& field)
{
    const auto find = [&](const std::vector<ProviderEntry>& rows) -> const ProviderEntry* {
        const auto at = std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row.field == field; });
        return at == rows.end() ? nullptr : &*at;
    };
    const auto legacy = legacyResetRows.find(field.generation);
    if (legacy != legacyResetRows.end()) return find(legacy->second);
    if (const auto* entry = find(providerEntries)) return entry;
    return find(legacyModEntries);
}

static void ResolveProviderReveal()
{
    if (!providerReveal) return;
    const auto& entry = *providerReveal;
    const auto* destination = ProviderDestination(entry.field);
    if (!g_windowShown || g_view != BROWSE || Current() != entry.object || !destination || destination->object != entry.object)
    {
        providerReveal.reset();
        return;
    }
    const auto& items = Items(entry.object);
    for (int i = 0; i < (int)items.size(); i++)
        if (items[i].provider == entry.field)
        {
            FocusRevealedField(i);
            providerReveal.reset();
            break;
        }
}

void RememberNativeReveal(const Row* row)
{
    providerReveal.reset();
    if (panel.Bound()) nativeReveal = {row->object, row, g_field};
}

static void ResolveNativeReveal()
{
    auto intent = std::exchange(nativeReveal, {});
    if (!intent.row || !g_windowShown || g_view != BROWSE || g_focus != FIELDS ||
        Current() != intent.object || g_field != intent.index) return;
    if (const auto header = ProviderAuthorHeader(intent.row); !header.empty()) Toggle(header, 1);
    FocusNativeRow(intent.row);
}

static ProviderRow AuthorLink(const AuthoredRow& row)
{
    return {row.identity.owner, row.identity.group, row.field, row.identity.generation};
}

static Item AuthorItem(const Item& header, const AuthoredRow& row)
{
    Item item;
    const auto native = row.field.empty() && row.stock;
    item.key = header.key + "|" + (native ? "native|" + row.stock->key : row.field);
    item.depth = header.depth + 1;
    item.prefix = row.prefix;
    item.row = row.stock;
    if (!native) item.provider = AuthorLink(row);
    return item;
}

static bool HasProviderFields(const AuthoredGroup& group)
{
    return std::any_of(group.rows.begin(), group.rows.end(),
        [](const AuthoredRow& row) { return !row.stock && !row.field.empty(); });
}

static void AppendAuthorGroup(std::vector<Item>& out, const AuthoredGroup& group, bool category)
{
    Item h;
    h.header = true;
    h.category = category;
    h.depth = category ? 0 : 1;
    if (category) h.providerOwner = group.identity.owner;
    h.title = group.title;
    h.key = AuthorGroupKey(group);
    h.open = g_open.count(h.key) != 0;
    h.count = (int)group.rows.size();
    h.providerFields = HasProviderFields(group);
    for (const auto& row : group.rows) if (row.stock) h.rows.push_back(row.stock);
    out.push_back(h);
    if (h.open) for (const auto& row : group.rows) out.push_back(AuthorItem(h, row));
}

static void AppendAuthored(std::vector<Item>& out, const std::vector<AuthoredGroup>& groups, const std::string& section)
{
    for (const auto& group : groups)
        if (group.categoryKey.empty() && group.section == section && !group.rows.empty()) AppendAuthorGroup(out, group, false);
}

static void AppendPositioned(std::vector<Item>& out, const std::vector<AuthoredGroup>& groups, CategoryPosition position,
    const std::string& anchor = {})
{
    for (const auto& group : groups)
        if (group.categoryPosition == position && group.categoryAnchor == anchor && !group.rows.empty())
            AppendAuthorGroup(out, group, true);
}

static void InsertPositioned(std::vector<Item>& stock, const std::vector<AuthoredGroup>& groups)
{
    if (std::none_of(groups.begin(), groups.end(), [](const AuthoredGroup& group) { return !group.categoryKey.empty(); })) return;
    /* Insert after native regrouping, so an anchored section never splits the stock section's children. */
    std::vector<Item> out;
    std::string section;
    for (auto& item : stock)
    {
        if (item.header && item.category)
        {
            if (section.empty()) AppendPositioned(out, groups, CategoryPosition::First);
            else AppendPositioned(out, groups, CategoryPosition::After, section);
            AppendPositioned(out, groups, CategoryPosition::Before, item.key);
            section = item.key;
        }
        out.push_back(std::move(item));
    }
    if (section.empty()) AppendPositioned(out, groups, CategoryPosition::First);
    else AppendPositioned(out, groups, CategoryPosition::After, section);
    stock = std::move(out);
}

static bool OwnedGroup(const AuthoredGroup& group, const ProviderRow& item)
{
    return group.identity.owner == item.owner && group.identity.group == item.group && group.identity.generation == item.generation;
}

static void CountAuthored(Item& category, const std::vector<AuthoredGroup>& groups)
{
    for (const auto& group : groups) if (group.section == category.key)
    {
        category.count = std::max(0, category.count + group.fieldCountDelta);
        category.providerFields |= HasProviderFields(group);
        if (!group.rows.empty()) category.parts++;
    }
}

static bool ReplacedByAuthor(const Item& item, const AuthoredGroup& group, const std::string& section)
{
    if (!group.categoryKey.empty() || group.section != section) return false;
    if (item.provider && OwnedGroup(group, item.provider)) return true;
    if (!item.row || item.header) return false;
    return std::any_of(group.rows.begin(), group.rows.end(), [&](const AuthoredRow& row) { return row.stock == item.row; });
}

static std::set<const Row*> MovedNativeRows(const std::vector<AuthoredGroup>& groups, const std::string& section)
{
    std::set<const Row*> moved;
    for (const auto& group : groups) if (group.section == section)
        for (const auto& row : group.rows) if (row.stock) moved.insert(row.stock);
    return moved;
}

static int EmptiedNativeParts(const Object& object, const Item& category, const std::set<const Row*>& moved)
{
    if (moved.empty()) return 0;
    const auto source = std::find_if(object.page.begin(), object.page.end(),
        [&](const catalog::Category& section) { return section.key == category.key; });
    if (source == object.page.end()) return 0;
    auto relocated = [&](const Row* row) {
        return moved.count(row) && std::find(category.rows.begin(), category.rows.end(), row) != category.rows.end();
    };
    return (int)std::count_if(source->parts.begin(), source->parts.end(), [&](const catalog::Part& part) {
        return std::any_of(part.rows.begin(), part.rows.end(), relocated) &&
            std::all_of(part.rows.begin(), part.rows.end(), [&](const Row* row) { return relocated(row) || Hidden(row); });
    });
}

static bool TrimMovedPart(Item& part, const std::set<const Row*>& moved)
{
    if (!part.header || part.category || moved.empty()) return false;
    auto& rows = part.rows;
    const auto end = std::remove_if(rows.begin(), rows.end(), [&](const Row* row) { return moved.count(row); });
    if (end == rows.end()) return false;
    rows.erase(end, rows.end());
    part.count = (int)rows.size();
    return std::all_of(rows.begin(), rows.end(), Hidden);
}

static void SetAuthorHeaders(const std::vector<AuthoredGroup>& groups, std::vector<std::string>& headers)
{
    for (const auto& group : groups)
        if (!group.rows.empty()) headers.push_back(AuthorGroupKey(group));
}

int ApplyProviderAuthorLayout(const Object& object, std::vector<Item>& items, std::vector<std::string>* headers)
{
    const auto groups = AuthorGroups(object);
    if (groups.empty()) return 0;
    if (headers) { SetAuthorHeaders(groups, *headers); return 0; }
    std::vector<Item> out;
    std::string section;
    std::set<const Row*> moved;
    bool open = false;
    for (auto& item : items)
    {
        if (item.header && item.category)
        {
            if (open) AppendAuthored(out, groups, section);
            section = item.key;
            open = item.open;
            moved = MovedNativeRows(groups, section);
            item.parts -= EmptiedNativeParts(object, item, moved);
            CountAuthored(item, groups);
        }
        if (TrimMovedPart(item, moved)) continue;
        const bool suppress = std::any_of(groups.begin(), groups.end(), [&](const AuthoredGroup& group)
        { return ReplacedByAuthor(item, group, section); });
        if (!suppress) out.push_back(std::move(item));
    }
    if (open) AppendAuthored(out, groups, section);
    InsertPositioned(out, groups);
    AppendAuthored(out, groups, "");
    AppendPositioned(out, groups, CategoryPosition::Last);
    items = std::move(out);
    int delta = 0;
    for (const auto& group : groups) delta += group.fieldCountDelta;
    return delta;
}

std::string ProviderAuthorHeader(const Row* row)
{
    if (!row || !row->object) return {};
    for (const auto& group : AuthorGroups(*row->object))
        for (const auto& member : group.rows) if (member.stock == row) return AuthorGroupKey(group);
    return {};
}

static std::optional<AuthoredRow> FindNative(const Row* row, const ProviderRow& link)
{
    if (!link || !row || !row->object || Current() != row->object) return {};
    for (const auto& group : AuthorGroups(*row->object))
        for (const auto& member : group.rows)
            if (member.stock == row && AuthorLink(member) == link) return member;
    return {};
}

static Group* Match(const ProviderRow& row)
{
    auto* group = panel.FieldGroup(row.owner, row.group);
    return group && group->Read()->id.generation == row.generation ? group : nullptr;
}

ProviderRow FocusedProvider()
{
    if (!g_windowShown) return {};
    if (g_view == MODS) return FocusedModsProvider();
    if (g_view != BROWSE || g_focus != FIELDS) return {};
    const auto& items = Items(Current());
    return g_field >= 0 && g_field < (int)items.size() ? items[g_field].provider : ProviderRow{};
}

void CloseProviderSettings()
{
    input = {};
    inputIdentity.reset();
}

static const Value* DraftOf(const Group& group, const Field& field)
{
    auto it = group.Drafts().find(field.definition.key);
    return it == group.Drafts().end() ? nullptr : &it->second;
}

static bool ActiveInput(const ProviderRow& row, const Group& group)
{
    return inputIdentity && input == row && *inputIdentity == group.Read()->id;
}

std::optional<double> ProviderNativeValue(const Row* row, const ProviderRow& link, uint64_t* revision)
{
    const auto native = FindNative(row, link);
    const auto* group = native ? Match(link) : nullptr;
    const auto* field = group ? group->Get(link.field) : nullptr;
    if (!field) return {};
    if (revision) *revision = native->identity.revision;
    const Value* draft = DraftOf(*group, *field);
    const Value& configured = draft ? *draft : field->configured;
    const Value& value = std::holds_alternative<Automatic>(configured) ? field->effective : configured;
    double number;
    return ScalarNumber(*row, *field, value, number) ? std::optional<double>(number) : std::nullopt;
}

bool StageProviderNative(const Row* row, const ProviderRow& link, uint64_t revision, double number)
{
    const auto native = FindNative(row, link);
    const auto scalar = native ? ScalarOf(*row) : std::optional<Type>{};
    double checked;
    std::string error;
    if (!scalar || native->identity.revision != revision || !Valid(row, number, &checked, &error)) return false;
    Value value;
    switch (*scalar)
    {
        case Type::Bool: value = checked != 0; break;
        case Type::Signed: value = (int64_t)checked; break;
        case Type::Unsigned: value = (uint64_t)checked; break;
        case Type::Real: value = checked; break;
        default: return false;
    }
    return authorPage.StageStock(panel, *native, NativePolicy, AuthorGrant, value);
}

static bool Numeric(const Definition& def)
{
    return def.type == Type::Signed || def.type == Type::Unsigned || def.type == Type::Real;
}

static bool CanSet(const Group& group, const Field& field)
{
    const Definition& def = field.definition;
    return field.editable && group.CanEdit() &&
        (Numeric(def) || def.type == Type::Bool || (def.type == Type::Enum && !def.choices.empty()));
}

static bool StageProviderValue(Group& group, const Field& field, const Value& value)
{
    const Definition& def = field.definition;
    if (!WithinEditLimits(def, value))
    {
        Toast("Allowed range: " + (def.min ? Text(*def.min) : "-inf") + " to " +
            (def.max ? Text(*def.max) : "inf") + ".", ERROR_);
        return false;
    }
    if (group.Stage(def.key, value)) return true;
    Toast("This mod field no longer accepts that value.", ERROR_);
    return false;
}

bool NudgeProvider(const ProviderRow& row, int direction, bool shift, bool ctrl)
{
    auto* group = Match(row);
    const auto* field = group ? group->Get(row.field) : nullptr;
    if (!field || !Numeric(field->definition) || !CanSet(*group, *field)) return false;
    if (!ConfirmPaintedProvider(row)) return true;
    const Value value = ControlValue(*field, DraftOf(*group, *field));
    if (!IsConcrete(value)) return false;
    std::visit([&](const auto& current)
    {
        using T = std::decay_t<decltype(current)>;
        if constexpr (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
        {
            const double step = NudgeStep(std::is_integral_v<T>, (double)current, shift, ctrl);
            const auto next = NudgedNumber(field->definition, current, direction, step);
            if (next == current) return;
            if (SameSetting(field->configured, next)) group->Discard(row.field);
            else StageProviderValue(*group, *field, next);
        }
    }, value);
    return true;
}

void StartProviderEdit(const ProviderRow& row)
{
    Group* group = Match(row);
    const Field* field = group ? group->Get(row.field) : nullptr;
    if (!field || !CanSet(*group, *field) || ActiveInput(row, *group)) return;
    const Value* draft = DraftOf(*group, *field);
    const Value& value = ControlValue(*field, draft);
    if (const auto* on = std::get_if<bool>(&value))
    {
        const bool next = !*on;
        if (draft && SameSetting(field->configured, next)) group->Discard(row.field);
        else StageProviderValue(*group, *field, next);
        return;
    }
    input = row;
    inputIdentity = group->Read()->id;
    if (!Numeric(field->definition))
    {
        enumIndex = ChoiceIndex(field->definition, value);
        g_scroll["provider-enum"] = std::max(0, enumIndex - 4);
        g_seen.erase("provider-enum");
        return;
    }
    buffer = IsConcrete(value) ? Text(value) : "";
    replaceOnType = true;
}

static bool ResetProviderField(const ProviderRow& row, bool stage = true)
{
    Group* group = Match(row);
    const Field* field = group ? group->Get(row.field) : nullptr;
    if (!field || !CanSet(*group, *field)) return false;
    const auto value = ConfiguredReset(*field);
    return value && (!stage || StageProviderValue(*group, *field, *value));
}

bool RestoreProviderDefault(const ProviderRow& row, bool stage)
{
    Group* group = Match(row);
    const Field* field = group ? group->Get(row.field) : nullptr;
    if (!field || !CanSet(*group, *field)) return false;
    const Value* draft = DraftOf(*group, *field);
    if (!draft) return ResetProviderField(row, stage);
    const auto value = ResetEdit(*field);
    if (!value || SameSetting(*draft, *value)) return false;
    if (!ConfiguredReset(*field)) return !stage || group->Discard(row.field);
    return !stage || StageProviderValue(*group, *field, *value);
}

void RevertProviderEdit(const ProviderRow& row)
{
    if (input == row) CloseProviderSettings();
    if (auto* group = Match(row); group && !group->Discard(row.field)) ResetProviderField(row);
}

bool HasProviderDrafts() { return panel.HasEditableDrafts(); }

void DiscardProviderEdits()
{
    CloseProviderSettings();
    panel.DiscardDrafts();
}

static int ResetProviderRows(bool stage)
{
    int count = 0;
    const auto reset = [&](const ProviderRow& row)
    {
        if (!ResetProviderField(row, stage)) return false;
        ++count;
        return !stage;
    };
    for (const auto& row : resetRows) if (reset(row)) return count;
    return count;
}

static void RefreshProviderResets()
{
    for (auto at = legacyResetRows.begin(); at != legacyResetRows.end();)
        if (at->second.empty() || !Match(at->second.front().field)) at = legacyResetRows.erase(at);
        else ++at;
    providerResets = ResetProviderRows(false) > 0;
}

bool HasProviderResets() { return providerResets; }

int StageProviderResets() { return ResetProviderRows(true); }

static void TypeInput(const std::vector<std::string>& chars, bool ctrl)
{
    if (!ctrl)
        for (const auto& text : chars)
        {
            if (text.size() != 1 || !std::strchr("0123456789.,-+eE", text[0]) || (!replaceOnType && buffer.size() >= 31)) continue;
            if (replaceOnType) buffer.clear();
            replaceOnType = false;
            buffer += text;
        }
    if (!Pressed(ImGuiKey_Backspace)) return;
    if (replaceOnType) buffer.clear();
    else if (!buffer.empty()) buffer.pop_back();
    replaceOnType = false;
}

static void StageChoice(Group& group, const Field& field, int index)
{
    const auto value = ChoiceAt(field.definition, index);
    if (value && StageProviderValue(group, field, *value)) CloseProviderSettings();
}

static void EnumKeys(Group& group, const Field& field)
{
    const int last = ChoiceCount(field.definition) - 1;
    if (Pressed(ImGuiKey_UpArrow)) enumIndex = enumIndex < 0 ? last : std::max(0, enumIndex - 1);
    if (Pressed(ImGuiKey_DownArrow)) enumIndex = std::min(last, enumIndex + 1);
    if (Pressed(ImGuiKey_Home)) enumIndex = 0;
    if (Pressed(ImGuiKey_End)) enumIndex = last;
    if (Pressed(ImGuiKey_Enter) || Pressed(ImGuiKey_KeypadEnter)) StageChoice(group, field, enumIndex);
}

static bool CommitProviderInput(const ProviderRow& row, Group& group)
{
    const Field* field = group.Get(row.field);
    if (!ActiveInput(row, group) || !field || !CanSet(group, *field)) return false;
    if (!Numeric(field->definition))
    {
        Toast("Choose or cancel the option before applying.", PENDING);
        return false;
    }
    if (!replaceOnType)
    {
        auto value = Parse(field->definition.type, DecimalText(buffer));
        if (!value) { Toast("Enter a valid number.", ERROR_); return false; }
        if (!StageProviderValue(group, *field, *value)) return false;
    }
    CloseProviderSettings();
    return true;
}

static bool CloseStaleProviderInput(bool confirm, bool cancel)
{
    staleInputIdentity = inputIdentity;
    staleInputFrame = g_frame;
    CloseProviderSettings();
    if (!confirm) return cancel;
    Toast("This mod field changed. Review it before editing.", PENDING);
    return true;
}

bool ProviderNumberOpen()
{
    if (!inputIdentity) return false;
    auto* group = Match(input);
    const Field* field = group && ActiveInput(FocusedProvider(), *group) ? group->Get(input.field) : nullptr;
    return field && Numeric(field->definition);
}

void CommitProviderClick()
{
    if (ProviderNumberOpen())
        if (auto* group = Match(input)) CommitProviderInput(input, *group);
}

static void NumberKeys(Group& group, const std::vector<std::string>& chars, bool ctrl, bool confirm)
{
    TypeInput(chars, ctrl);
    if (confirm) CommitProviderInput(input, group);
    else if (Pressed(ImGuiKey_UpArrow) || Pressed(ImGuiKey_DownArrow))
    {
        const int direction = Pressed(ImGuiKey_UpArrow) ? -1 : 1;
        if (!CommitProviderInput(input, group)) CloseProviderSettings();
        if (g_view == MODS) MoveModInput(direction);
        else g_field = std::max(0, g_field + direction);
    }
}

static bool EditKeys(const std::vector<std::string>& chars, bool ctrl, const ProviderRow& focused)
{
    const bool confirm = Pressed(ImGuiKey_Enter) || Pressed(ImGuiKey_KeypadEnter) || Pressed(ImGuiKey_Tab);
    const bool cancel = Pressed(ImGuiKey_Escape) || Pressed(ImGuiKey_Delete);
    Group* group = Match(input);
    if (!group || !ActiveInput(focused, *group))
        return CloseStaleProviderInput(confirm, cancel || Pressed(ImGuiKey_UpArrow) || Pressed(ImGuiKey_DownArrow));
    if (cancel) { CloseProviderSettings(); return true; }
    const Field* field = group->Get(input.field);
    if (!field || !CanSet(*group, *field)) { CloseProviderSettings(); return true; }
    if (!Numeric(field->definition)) { EnumKeys(*group, *field); return true; }
    NumberKeys(*group, chars, ctrl, confirm);
    return true;
}

bool ProviderSettingsKeys(const std::vector<std::string>& chars, bool ctrl)
{
    return inputIdentity && EditKeys(chars, ctrl, FocusedProvider());
}

void DrawProviderEnumPicker()
{
    if (!inputIdentity || !(FocusedProvider() == input)) return;
    Group* group = Match(input);
    const Field* field = group ? group->Get(input.field) : nullptr;
    if (!field || !ActiveInput(input, *group) || Numeric(field->definition) || !CanSet(*group, *field)) return;
    const Definition& def = field->definition;
    const float w = 560, h = std::min(ChoiceCount(def) * 36.0f + 112, g_panelH - 96);
    const float x = (PANEL_W - w) / 2, y = (g_panelH - h) / 2;
    g_cv.Block();
    g_cv.Rect(0, 0, PANEL_W, g_panelH, C(0, 0, 0, 120), 8);
    g_cv.Rect(x, y, w, h, PANEL_ALT, 9);
    g_cv.Frame(x, y, w, h, LINE_STRONG, 10);
    g_cv.Rect(x, y, w, 3, GOLD, 10);
    g_cv.Text(def.title.empty() ? def.key : def.title, x + 24, y + 27, Raw(T(SZ_LABEL, TEXT, ui::TITLE, ui::LEFT, w - 48, 11)));
    ListOpts list;
    list.x = x + 8; list.y = y + 48; list.w = w - 16; list.h = h - 100; list.rowH = 36; list.layer = 12;
    list.count = ChoiceCount(def); list.selected = enumIndex; list.key = "provider-enum"; list.focused = true;
    list.click = [&](int i) { StageChoice(*group, *field, i); };
    list.draw = [&](int i, float rx, float ry, float rw, float rh, bool hover) {
        g_cv.Rect(rx, ry + 1, rw, rh - 2, i == enumIndex ? SELECT : hover ? HOVER : PANEL_ALT, 12);
        if (const auto value = ChoiceAt(def, i))
            g_cv.Text(IsConcrete(*value) ? Text(def, *value) : "Use mod default", rx + 14, ry + rh / 2, Raw(T(SZ_LABEL, TEXT, ui::BODY, ui::LEFT, rw - 28, 13)));
    };
    List(list);
    g_cv.Text("Enter stages the option.", x + 20, y + h - 24, T(SZ_TINY, FAINT, ui::BODY, ui::LEFT, w - 178, 11));
    if (Button("CANCEL", {x + w - 142, y + h - 40, 122, 30}, NORMAL, ui::Id("provider-enum-cancel"), 11)) CloseProviderSettings();
}

int ProviderDraftCount() { return panel.DraftCount(); }

static ProviderEntry DraftEntry(const Snapshot& snapshot, const Field& field, const Value& value)
{
    ProviderEntry entry;
    const auto& id = snapshot.id;
    const auto& def = field.definition;
    entry.field = {id.owner, id.group, def.key, id.generation};
    if (const auto* destination = ProviderDestination(entry.field)) entry = *destination;
    if (entry.label.empty()) entry.label = snapshot.title + SEP + (def.title.empty() ? def.key : def.title);
    entry.base = Text(def, field.base);
    entry.now = Text(def, value);
    return entry;
}

void AppendProviderChanges(std::vector<Change>& changes)
{
    for (const auto& id : panel.DraftGroups())
    {
        const auto& group = *panel.FieldGroup(id.owner, id.group);
        for (const auto& [key, value] : group.Drafts())
            if (const auto* field = group.Get(key))
                changes.push_back({nullptr, 0, 1, false, DraftEntry(*group.Read(), *field, value), id.revision, group.CanEdit()});
    }
}

void UndoProviderChange(const Change& change)
{
    const auto& row = change.provider.field;
    auto* group = Match(row);
    if (!group || group->Read()->id.revision != change.revision || !group->Discard(row.field)) return;
    if (input == row) CloseProviderSettings();
}

static bool ApplyProvider(const ProviderRow& row)
{
    auto* group = Match(row);
    if (group && inputIdentity && input == row)
    {
        if (!ActiveInput(row, *group)) { CloseProviderSettings(); Toast("This mod field changed. Review it before applying.", PENDING); return false; }
        if (!CommitProviderInput(row, *group)) return false;
    }
    if (authorPage.Queue(panel, row.owner, row.group, row.generation, NativePolicy, AuthorGrant)) return true;
    if (!group) Toast("This mod group changed. Review the field again.", ERROR_);
    else if (!group->CanEdit()) Toast("This mod group is already applying.", PENDING);
    else if (group->Drafts().empty()) Toast("No staged changes in this mod group.", PENDING);
    else Toast("Some staged fields in this mod group are no longer editable.", ERROR_);
    return false;
}

static std::optional<Identity> FinishApplyInput()
{
    if (!inputIdentity)
    {
        // Frame input runs before the footer; a stale buffer must not submit its older draft.
        if (staleInputFrame == g_frame && staleInputIdentity)
        {
            Toast("This mod field changed. Review it before applying.", PENDING);
            return staleInputIdentity;
        }
        return {};
    }
    const Identity id = *inputIdentity;
    auto* group = Match(input);
    if (group && ActiveInput(FocusedProvider(), *group))
        return CommitProviderInput(input, *group) ? std::nullopt : std::make_optional(id);
    CloseProviderSettings();
    Toast("This mod field changed. Review it before applying.", PENDING);
    return id;
}

ProviderApplyWork QueueProviderEdits()
{
    ProviderApplyWork work;
    const auto blocked = FinishApplyInput();
    work.inputBlocked = blocked.has_value();
    for (const auto& id : panel.DraftGroups())
    {
        if (blocked && id.SameGroup(*blocked)) continue;
        auto* group = panel.FieldGroup(id.owner, id.group);
        if (!group || !(group->Read()->id == id)) { work.deferred++; continue; }
        const ProviderRow field{id.owner, id.group, group->Drafts().begin()->first, id.generation};
        if (ApplyProvider(field)) work.queued++;
        else work.deferred++;
    }
    if (work.queued) RefreshProviderResets();
    return work;
}

void RememberProviderApplyFocus() { paintedProvider = FocusedProvider(); }

void ApplyFocusedShortcut() { Apply(); }

static std::string Detail(const Group& group, const Field& field, const ProviderRow& row)
{
    const Definition& def = field.definition;
    std::string detail = row.owner + " | Current: " + Text(def, field.effective);
    if (std::holds_alternative<Automatic>(field.configured)) detail += " | Using mod default";
    else if (IsConcrete(field.configured) && Text(def, field.configured) != Text(def, field.effective))
        detail += " | Configured: " + Text(def, field.configured);
    if (const auto* draft = DraftOf(group, field); draft && std::holds_alternative<Automatic>(*draft))
        detail += " | Reset staged";
    if (group.LastOutcome() != Outcome::Idle) detail += " | " + StateText(group.LastOutcome(), group.LastPersistence());
    if (group.LastTiming() != Timing::Unknown) detail += std::string(" | ") + TimingText(group.LastTiming());
    if (!group.LastReason().empty()) detail += " | " + group.LastReason();
    return detail;
}

std::optional<ProviderFace> ProviderDisplay(const ProviderRow& row)
{
    Group* group = Match(row);
    const Field* field = group ? group->Get(row.field) : nullptr;
    if (!field) return {};
    const Value* draft = DraftOf(*group, *field);
    const Value& value = ControlValue(*field, draft);
    ProviderFace face;
    face.label = field->definition.title.empty() ? row.field : field->definition.title;
    face.base = Text(field->definition, field->base);
    face.value = Text(field->definition, value);
    face.effective = Text(field->definition, field->effective);
    face.unit = field->definition.unit;
    face.editing = Numeric(field->definition) && ActiveInput(row, *group);
    if (face.editing) face.value = buffer + "_";
    if (const auto* tick = std::get_if<bool>(&value)) face.tick = *tick;
    face.editable = CanSet(*group, *field);
    face.staged = draft != nullptr;
    const bool configuredOnly = !IsConcrete(field->effective) && IsConcrete(field->configured);
    face.state = face.staged && group->LastOutcome() == Outcome::Refused ? "REFUSED" :
        face.staged ? "PENDING" : !face.editable ? "READ ONLY" : configuredOnly ? "CONFIGURED" : "MOD";
    face.detail = Detail(*group, *field, row);
    return face;
}
}
