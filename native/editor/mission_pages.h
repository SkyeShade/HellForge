#pragma once
#include <stdint.h>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#include "../mod-loader/mission_countdown_scope.h"

namespace catalog { struct Catalog; struct Row; }

namespace missionpages
{
constexpr const char* MISSION = "mod:mission-stats";
constexpr const char* OBJECTIVE = "mod:mission-objective-xp";
constexpr const char* OPERATION = "mod:operation-stats";

const catalog::Row* InheritedRate(const catalog::Catalog& catalogue, const catalog::Row& row);

using RawScope = HfMissionRawScope;
enum class Layout : uint8_t { Unknown, NonCity, City, Factory, Any, Mixed };
struct Scope
{
    uint32_t faction, type, low, high, definition = 0;
    Layout layout = Layout::Unknown;
    uint64_t director = 0;
    uintptr_t deltaAddress = 0;
};

struct RolePair { uint32_t id, nativeClass; };
struct RoleRow { RawScope scope; bool ambiguous = false; std::vector<RolePair> pairs; uint8_t nativeKind = 0; };
struct RoleSnapshot { bool complete = false; std::vector<RoleRow> rows; };

std::string EncodeRoleSnapshot(const RoleSnapshot& snapshot, std::string_view session);
using Titles = std::map<uint32_t, std::string>;
void AddMissionTitleFallbacks(Titles& titles, const RoleSnapshot& snapshot, const Titles& objectiveTitles);
using ObjectiveTitleKeys = std::map<uint32_t, uint32_t>;
ObjectiveTitleKeys ReadObjectiveTitleKeys(uintptr_t game, size_t size, const std::function<bool(uintptr_t, void*, size_t)>& read);

bool Decode(const RawScope& row, Scope& scope);
/* Reads only the supported build's mission headers; each scope keeps the levels the game offers. */
std::vector<Scope> Read(uintptr_t game, size_t size, const std::function<bool(uintptr_t, void*, size_t)>& read, RoleSnapshot* roles = nullptr);
/* The generated local-only title index exposes only the names these mission rows ask for. */
Titles ReadTitleIndex(size_t size, const std::vector<Scope>& scopes,
    const std::function<bool(size_t, void*, size_t)>& read, const ObjectiveTitleKeys& objectiveKeys = {}, Titles* objectiveTitles = nullptr);
bool EnableLaunchTimeLimits(catalog::Catalog& catalogue);
void Add(catalog::Catalog& catalogue, const std::vector<Scope>& scopes, const Titles& titles, bool sandboxTimers = false,
    bool launchTimeLimitSupported = false, const RoleSnapshot* roles = nullptr, const Titles& objectiveTitles = {});
}
