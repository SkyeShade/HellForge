#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include "mission_timer_receipt.h"

namespace missionlimit
{
constexpr const char* Key = "mission_limit_seconds";
constexpr float MinSeconds = 60.0f, MaxSeconds = 2500.0f;

struct Scope { uint32_t faction, title, difficulty; };

inline std::string Target(Scope scope)
{
    return std::to_string(scope.faction) + ":" + std::to_string(scope.title) + ":" + std::to_string(scope.difficulty);
}

inline std::optional<Scope> DecodeTarget(std::string_view target)
{
    Scope scope{};
    if (!missiontimer::TakeNumber(target, scope.faction) || !missiontimer::TakeNumber(target, scope.title) ||
        !missiontimer::TakeNumber(target, scope.difficulty, true) || scope.faction < 2 || scope.faction > 4 ||
        !scope.title || scope.difficulty < 1 || scope.difficulty > 10) return {};
    return scope;
}

// This reads a preference for a scope supplied by the launch path. It cannot establish that identity itself.
template <typename Reader>
std::optional<float> Read(Scope scope, Reader read)
{
    if (!scope.faction || scope.faction > 4 || !scope.title || !scope.difficulty || scope.difficulty > 11) return {};
    double value;
    if (!read("mod:mission-stats", Target(scope), Key, &value) || !(value >= MinSeconds && value <= MaxSeconds)) return {};
    return static_cast<float>(value);
}
}
