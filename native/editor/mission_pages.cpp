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
constexpr uint32_t kMissionRva = 0x3773420u, kMissionRows = 162, kMissionStride = 0x380, kMaxLevel = 11;
constexpr const char* kFactions[] = {"", "Super Earth", "Terminids", "Automatons", "Illuminate"};
constexpr const char* kNavs[] = {"", "missions-super-earth", "missions-terminids", "missions-automatons", "missions-illuminate"};
struct Setting { const char* key; const char* label; };
constexpr Setting kReward[] = {
    {"xp", "XP"}, {"medals", "Medals"}, {"requisition", "Requisition Slips"},
    {"forge_credits", "Forge Credits"}, {"common_samples", "Common Samples"},
    {"rare_samples", "Rare Samples"}, {"super_samples", "Super Samples"},
};

std::string Target(uint32_t faction, uint32_t type, uint32_t level)
{
    return type ? missionlimit::Target({faction, type, level}) : std::to_string(faction) + ":" + std::to_string(level);
}

void AddField(catalog::Catalog& catalogue, catalog::Object& page, catalog::Part& part, const Setting& field, uint32_t type,
    const std::string& target)
{
    auto& row = catalogue.rows.emplace_back();
    row.object = &page;
    row.category = type ? MISSION : OPERATION;
    row.target = target;
    row.key = field.key;
    const bool objectiveXp = type && std::strcmp(field.key, "xp") == 0;
    row.label = objectiveXp ? "Objective XP" : field.label;
    row.type = HF_TYPE_U32;
    row.hasMin = true;
    row.applies = "debrief";
    row.note = type ? "Exact reward on success. Leave blank for the stock amount."
                    : "Paid once on completion. Leave blank for no separate reward.";
    if (objectiveXp) row.note = "Total objective XP on success. Base mission XP is unchanged. Leave blank for stock.";
    row.link = row.category + '\t' + target + '\t' + row.key;
    part.rows.push_back(&row);
    page.rows.push_back(&row);
    catalogue.byEntry.emplace(row.link, &row);
    catalogue.byLink[row.link].push_back(&row);
}

void AddLevel(catalog::Catalog& catalogue, catalog::Object& page, uint32_t faction, uint32_t type, uint32_t level, bool sandboxTimers, bool launchTimeLimitSupported)
{
    std::string label = "Difficulty " + std::to_string(level);
    std::string target = Target(faction, type, level);
    std::string key = page.id + "|d" + std::to_string(level);
    catalog::Part part{label, key + "|rewards", "", false, {}};
    for (const auto& field : kReward) AddField(catalogue, page, part, field, type, target);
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
    if (launchTimeLimitSupported && sandboxTimers && type && faction >= 2 && faction <= 4)
    {
        AddField(catalogue, page, part, {missionlimit::Key, "Mission Time Limit (s)"}, type, target);
        auto& timer = catalogue.rows.back();
        timer.type = HF_TYPE_F32;
        timer.min = missionlimit::MinSeconds;
        timer.hasMax = true;
        timer.max = missionlimit::MaxSeconds;
        timer.applies = "mission";
        timer.note = "Applied on launch. Blank keeps the stock mission time limit.";
    }
    page.page.push_back({label, key, "", true, false, {std::move(part)}});
}

void AddPage(catalog::Catalog& catalogue, uint32_t faction, uint32_t type, const std::set<uint32_t>& levels, const std::string& title, bool sandboxTimers, bool launchTimeLimitSupported)
{
    auto page = std::make_unique<catalog::Object>();
    page->category = kNavs[faction];
    page->name = title;
    page->id = page->category + "/" + std::to_string(type);
    page->subtitle = kFactions[faction];
    page->detail = type ? "Mission rewards for this faction and mission type. Blank uses stock."
                        : "Separate local rewards paid once when all missions in the operation are won.";
    for (uint32_t level : levels) AddLevel(catalogue, *page, faction, type, level, sandboxTimers, launchTimeLimitSupported);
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

static RawScope ReadHeader(const uint8_t* bytes)
{
    RawScope row{};
    std::memcpy(&row.id, bytes, 4);
    row.enabled = bytes[4];
    std::memcpy(&row.faction, bytes + 8, 4);
    std::memcpy(&row.low, bytes + 0xC, 4);
    std::memcpy(&row.high, bytes + 0x10, 4);
    std::memcpy(&row.title, bytes + 0x340, 4);
    return row;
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
    std::string result = "v1 " + std::string(session) + " 25480438 loaded_candidates\n";
    unsigned count = 0;
    for (const auto& row : snapshot.rows)
    {
        const auto& scope = row.scope;
        if (scope.faction < 2 || scope.faction > 4 || scope.low > 10 || (scope.high > 11 && scope.high != 100) ||
            row.pairs.empty() || std::any_of(row.pairs.begin(), row.pairs.end(), [](auto p) { return p.nativeClass > 4; }))
            continue;
        result += std::to_string(scope.id) + ' ' + std::to_string(scope.title) + ' ' + std::to_string(scope.faction) +
            ' ' + std::to_string(scope.low) + ' ' + std::to_string(scope.high) + ' ' + (row.ambiguous ? "1 " : "0 ");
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
        ++count;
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
        uint8_t bytes[0x344];
        if (!read(game + kMissionRva + row * kMissionStride, bytes, sizeof bytes)) return {};
        Scope scope{};
        const RawScope header = ReadHeader(bytes);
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

Titles ReadTitleIndex(size_t size, const std::vector<Scope>& scopes, const ReadAt& read)
{
    IndexBounds index;
    if (!IndexHeader(size, read, index)) return {};
    std::set<uint32_t> wanted;
    for (const auto& scope : scopes) if (scope.type) wanted.insert(scope.type);
    Titles result;
    for (uint32_t id : wanted)
        if (auto title = TitleAt(size, read, index, id); !title.empty()) result.emplace(id, std::move(title));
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

void Add(catalog::Catalog& catalogue, const std::vector<Scope>& scopes, const Titles& titles, bool sandboxTimers, bool launchTimeLimitSupported)
{
    for (const auto& [faction, kinds] : GroupScopes(scopes, titles))
    {
        const char* nav = kNavs[faction];
        if (std::any_of(catalogue.navs.begin(), catalogue.navs.end(), [&](const auto& n) { return n.id == nav; })) continue;
        catalogue.navs.push_back({nav, kFactions[faction], "MISSIONS", "", {}, false, false});
        for (const auto& [type, levels] : kinds)
            if (type) AddPage(catalogue, faction, type, levels, titles.at(type), sandboxTimers, launchTimeLimitSupported);
        AddPage(catalogue, faction, 0, kinds.at(0), "Operation completion", false, false);
    }
}
}
