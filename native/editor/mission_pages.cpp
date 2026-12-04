#include <algorithm>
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

std::vector<Scope> Read(uintptr_t game, size_t size, const std::function<bool(uintptr_t, void*, size_t)>& read)
{
    if (!game || size < kMissionRva + kMissionRows * kMissionStride || !read) return {};
    std::vector<Scope> scopes;
    for (uint32_t row = 0; row < kMissionRows; ++row)
    {
        uint8_t bytes[0x344];
        if (!read(game + kMissionRva + row * kMissionStride, bytes, sizeof bytes)) return {};
        Scope scope{};
        if (Decode(ReadHeader(bytes), scope)) scopes.push_back(scope);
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
