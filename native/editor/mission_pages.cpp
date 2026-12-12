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
constexpr const char* kObjectiveExperience = "mod:mission-objective-xp";
struct FactionDisplay { const char* label; const char* emblem; const char* pagePrefix; };
constexpr FactionDisplay kFactions[] = {
    {"", "", ""},
    {"Super Earth", "super_earth", "missions-super-earth"},
    {"Terminids", "terminids", "missions-terminids"},
    {"Automatons", "automatons", "missions-automatons"},
    {"Illuminate", "illuminate", "missions-illuminate"},
};
struct Setting { const char* key; const char* label; };
struct ObjectiveControls { const RoleSnapshot* roles; const Titles& names; };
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
    const bool primary = IsMissionXp(field, type);
    auto& row = AddValue(catalogue, page, part, type ? MISSION : OPERATION, target, field.key,
        primary ? "Primary objective XP" : field.label);
    row.note = type ? "Exact reward on success. Leave blank for the stock amount."
                    : "Paid once on completion. Leave blank for no separate reward.";
    if (primary) row.note = "Total primary objective XP on success. Base mission XP is unchanged, as is other objective XP. Leave blank for stock.";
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
    const std::string key = group.key + "|definition:" + definition;
    const std::string suffix = " (mission ID " + definition + ")";
    if (std::any_of(row.pairs.begin(), row.pairs.end(), [](auto pair) { return pair.nativeClass == 0; }))
    {
        auto& primary = group.parts.emplace_back(catalog::Part{"Primary" + suffix, key + "|primary", "", false, {}});
        AddValue(catalogue, page, primary, kObjectiveExperience, target, "primary", "Primary objective XP").note =
            "Total primary objective XP on success. Blank uses the old shared setting if present, otherwise stock.";
    }
    for (uint32_t role : {2u, 3u})
    {
        catalog::Part side{(role == 2 ? "Secondary objectives" : "Optional objectives") + suffix,
            key + "|" + std::to_string(role), "", false, {}};
        for (auto pair : row.pairs)
            if (pair.nativeClass == role)
                AddValue(catalogue, page, side, kObjectiveExperience, target, std::to_string(pair.id), ObjectiveTitle(pair.id, names)).note =
                    "XP if this objective is completed. The list shows eligible objectives, not which will spawn. Blank uses stock.";
        if (!side.rows.empty()) group.parts.push_back(std::move(side));
    }
}

void AddObjectiveParts(catalog::Catalog& catalogue, catalog::Object& page, catalog::Category& group, const ObjectiveControls& controls,
    uint32_t faction, uint32_t type, uint32_t level)
{
    std::map<uint32_t, const RoleRow*> chosen;
    for (const auto& row : controls.roles->rows)
    {
        const auto& scope = row.scope;
        if (scope.faction != faction || scope.title != type || scope.low > level || scope.high < level) continue;
        if (!chosen.try_emplace(scope.id, &row).second) chosen[scope.id] = nullptr;
    }
    for (const auto& [id, row] : chosen)
        if (row && id && !row->ambiguous && HasRoleCandidates(*row)) AddObjectivePart(catalogue, page, group, *row, level, controls.names);
}

void AddLevel(catalog::Catalog& catalogue, catalog::Object& page, uint32_t faction, uint32_t type, uint32_t level, bool sandboxTimers,
    const ObjectiveControls& controls)
{
    std::string label = "Difficulty " + std::to_string(level);
    std::string target = Target(faction, type, level);
    std::string key = page.id + "|d" + std::to_string(level);
    catalog::Part part{label, key + "|rewards", "", false, {}};
    for (const auto& field : kReward)
        if (!IsMissionXp(field, type) || (level <= 10 && !controls.roles)) AddField(catalogue, page, part, field, type, target);
    if (sandboxTimers && type && faction >= 2 && faction <= 4)
    {
        AddField(catalogue, page, part, {"extraction_seconds", "Extraction call-in delay (s)"}, type, target);
        auto& timer = catalogue.rows.back();
        timer.type = HF_TYPE_F32;
        timer.hasMax = true;
        timer.max = 300;
        timer.applies = "mission";
        timer.note = "Normal extraction only. Blank keeps the existing delay.";
    }
    page.page.push_back({label, key, "", true, false, {std::move(part)}});
    if (controls.roles && type && faction >= 2 && faction <= 4 && level <= 10)
    {
        auto& group = page.page.back();
        AddObjectiveParts(catalogue, page, group, controls, faction, type, level);
        if (group.parts.size() > 1)
        {
            group.flat = false;
            group.parts.front().title = "Mission rewards";
        }
    }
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
    page->detail = type ? "Mission rewards for this faction and mission type. Blank uses stock."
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
    scope = {row.faction, row.title, row.low, std::min(row.high, kMaxLevel)};
    return true;
}

static RoleRow ReadRoleRow(const RawScope& scope, const uint8_t* bytes)
{
    RoleRow row{scope, false, {}};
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
        const bool haveRoles = HasRoleCandidates(row);
        result += std::to_string(scope.id) + ' ' + std::to_string(scope.title) + ' ' + std::to_string(scope.faction) +
            ' ' + std::to_string(scope.low) + ' ' + std::to_string(high) + ' ' + (row.ambiguous ? "1 " : "0 ");
        ++count;
        if (!haveRoles) { result += "-\n"; continue; }
        bool first = true;
        for (const auto& pair : row.pairs)
        {
            if (!first) result += ',';
            first = false;
            char text[18];
            std::snprintf(text, sizeof text, "%08X:%08X", (unsigned)pair.id, (unsigned)pair.nativeClass);
            result += text;
        }
        result += '\n';
    }
    return count ? result + "end " + std::to_string(count) + '\n' : std::string{};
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
        if (!read(game + kMissionRva + row * kMissionStride, bytes, sizeof bytes)) return {};
        Scope scope{};
        const RawScope header = HfMissionReadScope(bytes);
        if (!Decode(header, scope)) continue;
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

bool EnableLaunchTimeLimits(catalog::Catalog& catalogue)
{
    bool any = false;
    for (auto& object : catalogue.objects)
        for (auto& group : object->page)
            for (auto& part : group.parts)
            {
                const auto* anchor = part.rows.empty() ? nullptr : part.rows.front();
                if (!anchor || anchor->category != MISSION) continue;
                const auto scope = missionlimit::DecodeTarget(anchor->target);
                if (!scope) continue;
                any = true;
                if (catalogue.Entry(MISSION, anchor->target, missionlimit::Key)) continue;
                AddField(catalogue, *object, part, {missionlimit::Key, "Mission Time Limit (s)"}, scope->title, anchor->target);
                auto& timer = catalogue.rows.back();
                timer.type = HF_TYPE_F32;
                timer.min = missionlimit::MinSeconds;
                timer.hasMax = true;
                timer.max = missionlimit::MaxSeconds;
                timer.applies = "mission";
                timer.note = "Applied on launch. Blank keeps the stock mission time limit.";
            }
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
            if (type) AddPage(catalogue, faction, type, levels, titles.at(type), sandboxTimers, {roles, objectiveTitles});
        AddPage(catalogue, faction, 0, kinds.at(0), "Operation completion", false, {nullptr, objectiveTitles});
    }
    if (!nav.filters.empty()) catalogue.navs.push_back(std::move(nav));
    if (launchTimeLimitSupported) EnableLaunchTimeLimits(catalogue);
}
}
