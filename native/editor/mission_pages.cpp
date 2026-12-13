#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include "catalog.h"
#include "hellforge_mod.h"
#include "mission_pages.h"
#include "mission_time_limit.h"


namespace missionpages
{
namespace
{
constexpr uint32_t kMissionRva = 0x3773420u, kMissionRows = HF_MISSION_ROWS, kMissionStride = 0x380, kMaxLevel = 11;
constexpr const char* kNav = "mission-rewards";
struct FactionDisplay { const char* label; const char* emblem; const char* pagePrefix; };
constexpr FactionDisplay kFactions[] = {
    {"", "", ""},
    {"Super Earth", "super_earth", "missions-super-earth"},
    {"Terminids", "terminids", "missions-terminids"},
    {"Automatons", "automatons", "missions-automatons"},
    {"Illuminate", "illuminate", "missions-illuminate"},
};
struct Setting { const char* key; const char* label; };
using Definitions = std::map<uint32_t, const Scope*>;
struct ObjectiveControls { const RoleSnapshot* roles; const Titles& names; const Definitions& definitions; };
constexpr Setting kReward[] = {
    {"xp", "XP"}, {"medals", "Medals"}, {"requisition", "Requisition Slips"},
    {"forge_credits", "Forge Credits"}, {"common_samples", "Common Samples"},
    {"rare_samples", "Rare Samples"}, {"super_samples", "Super Samples"},
};

std::string Target(uint32_t faction, uint32_t type, uint32_t level)
{
    return type ? missionlimit::Target({faction, type, level}) : std::to_string(faction) + ":" + std::to_string(level);
}

bool IsMissionXp(const Setting& field, uint32_t type)
{
    return type && std::strcmp(field.key, "xp") == 0;
}

catalog::Row& AddValue(catalog::Catalog& catalogue, catalog::Object& page, catalog::Part& part, const char* category,
    const std::string& target, const std::string& key, const std::string& label)
{
    auto& row = catalogue.rows.emplace_back();
    row.object = &page;
    row.category = category;
    row.target = target;
    row.key = key;
    row.label = label;
    row.type = HF_TYPE_U32;
    row.hasMin = true;
    row.applies = "debrief";
    row.link = row.category + '\t' + target + '\t' + row.key;
    part.rows.push_back(&row);
    page.rows.push_back(&row);
    catalogue.byEntry.emplace(row.link, &row);
    catalogue.byLink[row.link].push_back(&row);
    return row;
}

void AddField(catalog::Catalog& catalogue, catalog::Object& page, catalog::Part& part, const Setting& field, uint32_t type,
    const std::string& target)
{
    auto& row = AddValue(catalogue, page, part, type ? MISSION : OPERATION, target, field.key, field.label);
    row.note = type ? "Exact reward on success. Leave blank for the stock amount."
                    : "Paid once on completion. Leave blank for no separate reward.";
}

bool HasRoleCandidates(const RoleRow& row)
{
    return row.scope.low <= 10 && (row.scope.high <= kMaxLevel || row.scope.high == 100) && !row.pairs.empty() &&
        std::none_of(row.pairs.begin(), row.pairs.end(), [](auto p) { return p.nativeClass > 4; });
}

std::string ObjectiveTitle(uint32_t id, const Titles& names)
{
    if (const auto it = names.find(id); it != names.end()) return it->second;
    char text[21];
    std::snprintf(text, sizeof text, "Objective 0x%08X", (unsigned)id);
    return text;
}

void AddObjectivePart(catalog::Catalog& catalogue, catalog::Object& page, catalog::Category& group, const RoleRow& row,
    uint32_t level, const Titles& names)
{
    const std::string definition = std::to_string(row.scope.id);
    const std::string target = definition + ":" + std::to_string(level);
    const auto& key = group.key;
    if (std::any_of(row.pairs.begin(), row.pairs.end(), [](auto pair) { return pair.nativeClass == 0; }))
    {
        auto& primary = group.parts.emplace_back(catalog::Part{"Primary", key + "|primary", "", false, {}});
        AddValue(catalogue, page, primary, OBJECTIVE, target, "primary", "Primary objective XP").note =
            "Total primary objective XP on success. Leave blank for stock XP.";
    }
    for (uint32_t role : {2u, 3u})
    {
        catalog::Part side{role == 2 ? "Secondary objectives" : "Optional objectives",
            key + "|" + std::to_string(role), "", false, {}};
        for (auto pair : row.pairs)
            if (pair.nativeClass == role)
                AddValue(catalogue, page, side, OBJECTIVE, target, std::to_string(pair.id), ObjectiveTitle(pair.id, names)).note =
                    "XP if this objective is completed. The list shows eligible objectives, not which will spawn. Blank uses stock.";
        if (!side.rows.empty()) group.parts.push_back(std::move(side));
    }
}

using RoleByDefinition = std::map<uint32_t, const RoleRow*>;
RoleByDefinition ObjectiveRows(const RoleSnapshot* snapshot, uint32_t faction, uint32_t type, uint32_t level)
{
    RoleByDefinition chosen;
    if (!snapshot || level > 10) return chosen;
    for (const auto& row : snapshot->rows)
    {
        const auto& scope = row.scope;
        if (scope.faction != faction || scope.title != type || scope.low > level || scope.high < level) continue;
        if (!chosen.try_emplace(scope.id, &row).second) chosen[scope.id] = nullptr;
    }
    return chosen;
}

const char* LayoutName(Layout layout)
{
    switch (layout)
    {
        case Layout::NonCity: return "Non-city";
        case Layout::City: return "City";
        case Layout::Factory: return "Factory";
        case Layout::Any: return "Any map layout";
        case Layout::Mixed: return "Multiple map layouts";
        default: return "Map layout unverified";
    }
}

Definitions MissionDefinitions(const std::vector<Scope>& scopes, uint32_t faction, uint32_t type)
{
    Definitions chosen;
    for (const auto& scope : scopes)
    {
        if (!scope.definition || scope.faction != faction || scope.type != type) continue;
        if (!chosen.try_emplace(scope.definition, &scope).second) chosen[scope.definition] = nullptr;
    }
    return chosen;
}

std::string DefinitionLabel(const Definitions& definitions, Definitions::const_iterator selected)
{
    const auto sameLayout = [selected](const auto& entry) {
        return entry.second && entry.second->layout == selected->second->layout;
    };
    const char* name = LayoutName(selected->second->layout);
    if (std::count_if(definitions.begin(), definitions.end(), sameLayout) == 1) return name;
    const auto ordinal = std::count_if(definitions.begin(), selected, sameLayout) + 1;
    return std::string(name) + ", variant " + std::to_string(ordinal);
}

void AddDefinitionGroups(catalog::Catalog& catalogue, catalog::Object& page, const ObjectiveControls& controls,
    uint32_t faction, uint32_t type, uint32_t level)
{
    const auto& definitions = controls.definitions;
    const auto roles = ObjectiveRows(controls.roles, faction, type, level);
    const auto levelTitle = "Difficulty " + std::to_string(level);
    const auto levelKey = page.id + "|d" + std::to_string(level);
    for (auto it = definitions.begin(); it != definitions.end(); ++it)
    {
        const auto [definition, scope] = *it;
        if (!scope || scope->low > level || scope->high < level) continue;
        const auto id = std::to_string(definition);
        auto& group = page.page.emplace_back(catalog::Category{
            levelTitle + ": " + DefinitionLabel(definitions, it), levelKey + "|definition:" + id, "", false, false, {},
            "Mission definition ID: " + id});
        if (auto row = roles.find(definition); row != roles.end() && row->second && !row->second->ambiguous && HasRoleCandidates(*row->second))
            AddObjectivePart(catalogue, page, group, *row->second, level, controls.names);
        if (group.parts.empty()) group.note += ". No exact objective XP controls for this definition at this difficulty.";
    }
}

catalog::Part& TimerPart(catalog::Object& page, size_t rewardIndex, uint32_t level)
{
    const auto key = page.page[rewardIndex].key + "|timers";
    const auto at = page.page.begin() + rewardIndex + 1;
    if (at != page.page.end() && at->key == key) return at->parts.front();
    const auto title = "Difficulty " + std::to_string(level) + ": Mission timers";
    catalog::Part part{title, key + "|fields", "", false, {}};
    return page.page.insert(at, {title, key, "", true, false, {std::move(part)}})->parts.front();
}

void AddExtractionTimer(catalog::Catalog& catalogue, catalog::Object& page, catalog::Part& part, uint32_t type,
    const std::string& target)
{
    AddField(catalogue, page, part, {"extraction_seconds", "Extraction call-in delay (s)"}, type, target);
    auto& timer = catalogue.rows.back();
    timer.type = HF_TYPE_F32;
    timer.hasMax = true;
    timer.max = 300;
    timer.applies = "mission";
    timer.note = "Normal extraction only. Blank keeps the existing delay.";
}

void AddLevel(catalog::Catalog& catalogue, catalog::Object& page, uint32_t faction, uint32_t type, uint32_t level, bool sandboxTimers,
    const ObjectiveControls& controls)
{
    std::string label = "Difficulty " + std::to_string(level);
    std::string target = Target(faction, type, level);
    std::string key = page.id + "|d" + std::to_string(level);
    catalog::Part part{label, key + "|rewards", "", false, {}};
    for (const auto& field : kReward)
        if (!IsMissionXp(field, type)) AddField(catalogue, page, part, field, type, target);
    page.page.push_back({type ? label + ": Mission rewards" : label, key, "", true, false, {std::move(part)}});
    if (sandboxTimers && type && faction >= 2 && faction <= 4)
        AddExtractionTimer(catalogue, page, TimerPart(page, page.page.size() - 1, level), type, target);
    if (type && faction >= 2 && faction <= 4) AddDefinitionGroups(catalogue, page, controls, faction, type, level);
}

void AddPage(catalog::Catalog& catalogue, uint32_t faction, uint32_t type, const std::set<uint32_t>& levels,
    const std::string& title, bool sandboxTimers, const ObjectiveControls& controls)
{
    auto page = std::make_unique<catalog::Object>();
    const auto& display = kFactions[faction];
    page->category = kNav;
    page->name = title;
    page->id = std::string(display.pagePrefix) + "/" + std::to_string(type);
    page->subtitle = display.label;
    page->faction = display.emblem;
    page->detail = type ? "Rewards and extraction changes require the local operation flow. Blank keeps stock settings."
                        : "Separate local rewards paid once when all missions in the operation are won.";
    for (uint32_t level : levels)
    {
        page->authoredDifficulties |= uint16_t(1u << level);
        AddLevel(catalogue, *page, faction, type, level, sandboxTimers, controls);
    }
    catalogue.objects.push_back(std::move(page));
}
}

bool Decode(const RawScope& row, Scope& scope)
{
    if (!row.id || !row.enabled || !row.faction || row.faction >= sizeof kFactions / sizeof kFactions[0] ||
        !row.title || !row.low || row.low > kMaxLevel || row.high < row.low) return false;
    scope = {row.faction, row.title, row.low, std::min(row.high, kMaxLevel), row.id};
    return true;
}

static RoleRow ReadRoleRow(const RawScope& scope, const uint8_t* bytes)
{
    RoleRow row{scope, false, {}, bytes[0x34]};
    std::map<uint32_t, uint32_t> classes;
    std::set<std::pair<uint32_t, uint32_t>> seen;
    for (uint32_t i = 0; i < 32; ++i)
    {
        uint32_t id, nativeClass;
        const uint8_t* entry = bytes + 0x40 + i * 0x18;
        std::memcpy(&id, entry, 4);
        std::memcpy(&nativeClass, entry + 0xC, 4);
        if (!id || !seen.emplace(id, nativeClass).second) continue;
        const auto [found, added] = classes.emplace(id, nativeClass);
        // One objective ID with conflicting roles cannot safely identify primary XP.
        if (!added && found->second != nativeClass) row.ambiguous = true;
        row.pairs.push_back({id, nativeClass});
    }
    return row;
}

static void AppendRolePairs(std::string& result, const RoleRow& row)
{
    if (!HasRoleCandidates(row)) { result += "-\n"; return; }
    const char* separator = "";
    for (const auto& pair : row.pairs)
    {
        char text[18];
        std::snprintf(text, sizeof text, "%08X:%08X", (unsigned)pair.id, (unsigned)pair.nativeClass);
        result += separator;
        result += text;
        separator = ",";
    }
    result += '\n';
}

std::string EncodeRoleSnapshot(const RoleSnapshot& snapshot, std::string_view session)
{
    if (!snapshot.complete || session.size() != 32 || session.find_first_not_of("0123456789abcdef") != session.npos ||
        session.find_first_not_of('0') == session.npos) return {};
    std::string result = "v2 " + std::string(session) + " 25480438 loaded_candidates\n";
    unsigned count = 0;
    for (const auto& row : snapshot.rows)
    {
        const auto& scope = row.scope;
        if (scope.faction < 2 || scope.faction > 4) continue;
        const auto high = scope.high == 100 ? scope.high : std::min(scope.high, kMaxLevel);
        result += std::to_string(scope.id) + ' ' + std::to_string(scope.title) + ' ' + std::to_string(scope.faction) +
            ' ' + std::to_string(scope.low) + ' ' + std::to_string(high) + ' ' + (row.ambiguous ? "1 " : "0 ");
        ++count;
        AppendRolePairs(result, row);
    }
    return count ? result + "end " + std::to_string(count) + '\n' : std::string{};
}

// RowHasLayout in difficulty_missions.c uses this bounded list; a leading zero allows every layout.
static Layout ReadLayout(uintptr_t row, const std::function<bool(uintptr_t, void*, size_t)>& read)
{
    uint8_t header[12], layouts[16];
    if (!read(row + 0x368, header, sizeof header)) return Layout::Unknown;
    uint64_t address;
    uint32_t count;
    std::memcpy(&address, header, sizeof address);
    std::memcpy(&count, header + 8, 4);
    if (!address || !count || count > sizeof layouts || !read(static_cast<uintptr_t>(address), layouts, count)) return Layout::Unknown;
    if (!layouts[0]) return Layout::Any;
    unsigned set = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (layouts[i] < 1 || layouts[i] > 5) return Layout::Unknown;
        set |= 1u << layouts[i];
    }
    if (set == (1u << 3)) return Layout::City;
    if (set == (1u << 5)) return Layout::Factory;
    if ((set & ((1u << 3) | (1u << 5))) == 0) return Layout::NonCity;
    return Layout::Mixed;
}

static const char* ObjectiveModePrefix(uint8_t kind)
{
    switch (kind)
    {
        case 2: return "Horde: ";
        case 4: return "Opportunity: ";
        case 5: return "Tutorial: ";
        case 6: return "Blitz: ";
        case 7: return "Gloom: ";
        case 8: return "Infiltration: ";
        default: return "";
    }
}

static uint32_t SinglePrimary(const RoleRow& row)
{
    if (row.ambiguous) return 0;
    uint32_t primary = 0;
    for (const auto& pair : row.pairs)
    {
        if (pair.nativeClass != 0) continue;
        if (primary && primary != pair.id) return 0;
        primary = pair.id;
    }
    return primary;
}

static bool IsBatteryTowerMission(const RoleRow& row, uint32_t primary)
{
    // This unnamed definition pairs Objective_gen_tfs with Objective_gen_battery_tower.
    return row.scope.id == 0x8D997B78u && row.scope.title == 0xC25D1132u && row.scope.faction == 2 &&
        row.nativeKind == 1 && primary == 0x99D78B2Au &&
        std::any_of(row.pairs.begin(), row.pairs.end(), [](const auto& pair) {
            return pair.id == 0x4AA93FA9u && pair.nativeClass == 1;
        });
}

static void AddUnlocalizedTitle(Titles& fallback, const RoleRow& row, const Titles& objectiveTitles)
{
    constexpr const char* unknown = "Mission title unavailable";
    const auto primary = SinglePrimary(row);
    const auto objective = objectiveTitles.find(primary);
    std::string label = unknown;
    if (primary && objective != objectiveTitles.end())
        label = ObjectiveModePrefix(row.nativeKind) + objective->second + " (objective label)";
    else if (IsBatteryTowerMission(row, primary))
        label = "TFS / Battery Towers (objective label)";
    auto [it, added] = fallback.try_emplace(row.scope.title, label);
    if (!added && it->second != label) it->second = unknown;
}

void AddMissionTitleFallbacks(Titles& titles, const RoleSnapshot& snapshot, const Titles& objectiveTitles)
{
    if (!snapshot.complete) return;
    Titles fallback;
    for (const auto& row : snapshot.rows)
        if (titles.find(row.scope.title) == titles.end()) AddUnlocalizedTitle(fallback, row, objectiveTitles);
    titles.merge(fallback);
}

std::vector<Scope> Read(uintptr_t game, size_t size, const std::function<bool(uintptr_t, void*, size_t)>& read, RoleSnapshot* roles)
{
    if (roles) *roles = {};
    // Publish roles only after every row is readable, so a partial scan cannot decide rewards.
    RoleSnapshot pending;
    if (!game || size < kMissionRva + kMissionRows * kMissionStride || !read) return {};
    std::vector<Scope> scopes;
    for (uint32_t row = 0; row < kMissionRows; ++row)
    {
        uint8_t bytes[HF_MISSION_SCOPE_BYTES];
        const uintptr_t address = game + kMissionRva + row * kMissionStride;
        if (!read(address, bytes, sizeof bytes)) return {};
        Scope scope{};
        const RawScope header = HfMissionReadScope(bytes);
        if (!Decode(header, scope)) continue;
        scope.layout = ReadLayout(address, read);
        scopes.push_back(scope);
        if (roles) pending.rows.push_back(ReadRoleRow(header, bytes));
    }
    if (roles)
    {
        pending.complete = true;
        *roles = std::move(pending);
    }
    return scopes;
}

ObjectiveTitleKeys ReadObjectiveTitleKeys(uintptr_t game, size_t size, const std::function<bool(uintptr_t, void*, size_t)>& read)
{
    // The objective resolver's pinned table supplies the HUD string key at +0x34.
    constexpr size_t table = 0x32EF870, stride = 0xA0, count = 0x99;
    if (!game || size < table + stride * count || !read) return {};
    std::vector<uint8_t> bytes(stride * count);
    if (!read(game + table, bytes.data(), bytes.size())) return {};
    ObjectiveTitleKeys keys;
    for (size_t i = 0; i < count; ++i)
    {
        uint32_t id, title;
        std::memcpy(&id, bytes.data() + i * stride, sizeof id);
        std::memcpy(&title, bytes.data() + i * stride + 0x34, sizeof title);
        if (!id || !title) continue;
        if (!keys.emplace(id, title).second && keys.at(id) != title) keys[id] = 0;
    }
    return keys;
}

namespace
{
using ReadAt = std::function<bool(size_t, void*, size_t)>;
constexpr uint32_t kIndexBuild = 25480438, kIndexHeaderBytes = 24, kIndexRowBytes = 12;
struct IndexBounds { uint32_t count, strings; };

bool IndexHeader(size_t size, const ReadAt& read, IndexBounds& bounds)
{
    if (!read || size < kIndexHeaderBytes || size >= 32u * 1024u * 1024u) return false;
    struct Header { char magic[8]; uint32_t format, build, count, strings; } header;
    if (!read(0, &header, sizeof header) || memcmp(header.magic, "HFMTIDX", 8) || header.format != 1 ||
        header.build != kIndexBuild || header.count == 0 || header.count > 250000 ||
        header.strings != kIndexHeaderBytes + kIndexRowBytes * header.count || header.strings >= size) return false;
    bounds = {header.count, header.strings};
    return true;
}

struct IndexRow { uint32_t id, offset, length; };

std::string ReadIndexedValue(size_t size, const ReadAt& read, const IndexBounds& index, const IndexRow& row)
{
    if (row.offset < index.strings || row.offset >= size || !row.length || row.length > 191 || row.length > size - row.offset)
        return {};
    std::string result(row.length, '\0');
    if (!read(row.offset, result.data(), result.size())) return {};
    for (unsigned char c : result) if (c < 0x20 || c == 0x7f) return {};
    return result;
}

std::string TitleAt(size_t size, const ReadAt& read, const IndexBounds& index, uint32_t id)
{
    for (uint32_t low = 0, high = index.count; low < high;)
    {
        uint32_t mid = low + (high - low) / 2;
        IndexRow row;
        if (!read(kIndexHeaderBytes + mid * kIndexRowBytes, &row, sizeof row)) return {};
        if (row.id < id) { low = mid + 1; continue; }
        if (row.id > id) { high = mid; continue; }
        return ReadIndexedValue(size, read, index, row);
    }
    return {};
}
}

Titles ReadTitleIndex(size_t size, const std::vector<Scope>& scopes, const ReadAt& read,
    const ObjectiveTitleKeys& objectiveKeys, Titles* objectiveTitles)
{
    IndexBounds index;
    if (!IndexHeader(size, read, index)) return {};
    std::set<uint32_t> wanted;
    for (const auto& scope : scopes) if (scope.type) wanted.insert(scope.type);
    Titles result;
    for (uint32_t id : wanted)
        if (auto title = TitleAt(size, read, index, id); !title.empty()) result.emplace(id, std::move(title));
    if (!objectiveTitles) return result;
    for (const auto& [id, key] : objectiveKeys)
    {
        if (!key) continue;
        if (auto title = TitleAt(size, read, index, key); !title.empty()) objectiveTitles->emplace(id, std::move(title));
    }
    return result;
}

using FactionScopes = std::map<uint32_t, std::map<uint32_t, std::set<uint32_t>>>;
static FactionScopes GroupScopes(const std::vector<Scope>& scopes, const Titles& titles)
{
    FactionScopes factions;
    for (const Scope& s : scopes)
    {
        if (!s.faction || s.faction >= sizeof kFactions / sizeof kFactions[0] || !s.type || !s.low || s.low > kMaxLevel || s.low > s.high) continue;
        auto& kinds = factions[s.faction];
        for (uint32_t level = s.low; level <= std::min(s.high, kMaxLevel); ++level)
        {
            if (titles.find(s.type) != titles.end()) kinds[s.type].insert(level);
            kinds[0].insert(level);
        }
    }
    return factions;
}

static void AddLaunchTimeLimit(catalog::Catalog& catalogue, catalog::Object& object, catalog::Part& part,
    uint32_t title, const std::string& target)
{
    AddField(catalogue, object, part, {missionlimit::Key, "Mission Time Limit (s)"}, title, target);
    auto& timer = catalogue.rows.back();
    timer.type = HF_TYPE_F32;
    timer.min = missionlimit::MinSeconds;
    timer.hasMax = true;
    timer.max = missionlimit::MaxSeconds;
    timer.applies = "mission";
    timer.note = "Applied on launch. Blank keeps the stock mission time limit.";
}

static bool EnablePageTimers(catalog::Catalog& catalogue, catalog::Object& object)
{
    bool any = false;
    for (size_t i = 0; i < object.page.size(); ++i)
    {
        const auto& group = object.page[i];
        if (!group.flat || group.parts.empty() || group.parts.front().rows.empty()) continue;
        const auto* row = group.parts.front().rows.front();
        if (row->category != MISSION || row->key != "medals") continue;
        const auto scope = missionlimit::DecodeTarget(row->target);
        if (!scope) continue;
        if (!catalogue.Entry(MISSION, row->target, missionlimit::Key))
            AddLaunchTimeLimit(catalogue, object, TimerPart(object, i, scope->difficulty), scope->title, row->target);
        any = true;
    }
    return any;
}

bool EnableLaunchTimeLimits(catalog::Catalog& catalogue)
{
    bool any = false;
    for (auto& object : catalogue.objects) any |= EnablePageTimers(catalogue, *object);
    return any;
}

void Add(catalog::Catalog& catalogue, const std::vector<Scope>& scopes, const Titles& titles, bool sandboxTimers,
    bool launchTimeLimitSupported, const RoleSnapshot* roles, const Titles& objectiveTitles)
{
    if (std::any_of(catalogue.navs.begin(), catalogue.navs.end(), [](const auto& n) { return n.id == kNav; })) return;
    const auto grouped = GroupScopes(scopes, titles);
    catalog::Nav nav{kNav, "Mission", "MISSIONS", "", {}, true, true};
    for (uint32_t faction : {2u, 3u, 4u, 1u})
    {
        const auto found = grouped.find(faction);
        if (found == grouped.end()) continue;
        nav.filters.emplace_back(kFactions[faction].label);
        const auto& kinds = found->second;
        for (const auto& [type, levels] : kinds)
            if (type) AddPage(catalogue, faction, type, levels, titles.at(type), sandboxTimers, {roles, objectiveTitles, MissionDefinitions(scopes, faction, type)});
        AddPage(catalogue, faction, 0, kinds.at(0), "Operation completion", false, {nullptr, objectiveTitles, {}});
    }
    if (!nav.filters.empty()) catalogue.navs.push_back(std::move(nav));
    if (launchTimeLimitSupported) EnableLaunchTimeLimits(catalogue);
}
}
