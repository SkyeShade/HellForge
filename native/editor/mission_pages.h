#pragma once
#include <stdint.h>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace catalog { struct Catalog; }

namespace missionpages
{
constexpr const char* MISSION = "mod:mission-stats";
constexpr const char* OPERATION = "mod:operation-stats";

struct RawScope { uint32_t id, enabled, faction, low, high, title; };
struct Scope { uint32_t faction, type, low, high; };

struct RolePair { uint32_t id, nativeClass; };
struct RoleRow { RawScope scope; bool ambiguous = false; std::vector<RolePair> pairs; };
struct RoleSnapshot { bool complete = false; std::vector<RoleRow> rows; };

std::string EncodeRoleSnapshot(const RoleSnapshot& snapshot, std::string_view session);
using Titles = std::map<uint32_t, std::string>;

bool Decode(const RawScope& row, Scope& scope);
/* Reads only the supported build's mission headers; each scope keeps the levels the game offers. */
std::vector<Scope> Read(uintptr_t game, size_t size, const std::function<bool(uintptr_t, void*, size_t)>& read, RoleSnapshot* roles = nullptr);
/* The generated local-only title index exposes only the names these mission rows ask for. */
Titles ReadTitleIndex(size_t size, const std::vector<Scope>& scopes,
    const std::function<bool(size_t, void*, size_t)>& read);
void Add(catalog::Catalog& catalogue, const std::vector<Scope>& scopes, const Titles& titles, bool sandboxTimers = false, bool launchTimeLimitSupported = false);
}
