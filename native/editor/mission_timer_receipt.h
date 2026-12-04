#pragma once

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <set>

namespace missiontimer
{
struct Deployment
{
    uint64_t operation;
    uint32_t slot, faction, difficulty, title;
    std::string generation;
};

template<class T>
inline bool TakeNumber(std::string_view& source, T& number, bool final = false)
{
    const auto sep = source.find(':');
    if ((sep == source.npos) != final) return false;
    const auto word = source.substr(0, sep);
    if (word.empty()) return false;
    const auto result = std::from_chars(word.data(), word.data() + word.size(), number);
    if (result.ec != std::errc{} || result.ptr != word.data() + word.size()) return false;
    if (!final) source.remove_prefix(sep + 1);
    return true;
}

// Missing, closed and malformed data may not arm a timer; only the run-local backend receipt names a deployment.
inline std::optional<Deployment> Decode(std::string_view source)
{
    constexpr std::string_view prefix = "2:active:";
    if (source.size() > 112 || source.substr(0, prefix.size()) != prefix) return std::nullopt;
    source.remove_prefix(prefix.size());
    Deployment result{};
    if (!TakeNumber(source, result.operation) || !TakeNumber(source, result.slot) ||
        !TakeNumber(source, result.faction) || !TakeNumber(source, result.difficulty) || !TakeNumber(source, result.title))
        return std::nullopt;
    if (result.operation > INT64_MAX || result.slot >= 16 || result.faction < 2 || result.faction > 4 ||
        result.difficulty < 1 || result.difficulty > 11 || result.title == 0) return std::nullopt;
    if (source.size() != 32 || source.find_first_not_of("0123456789abcdef") != source.npos ||
        source.find_first_not_of('0') == source.npos) return std::nullopt;
    result.generation = source;
    return result;
}

class Layer
{
    std::string active;
    std::set<std::string> retired;
    std::optional<float> attempted;
    bool applied = false;
public:
    template<class Write>
    void Update(const std::optional<Deployment>& deployment, std::optional<float> requested, Write write)
    {
        const std::string next = deployment ? deployment->generation : "";
        if (next != active || requested != attempted)
        {
            if (applied && !write(std::nullopt)) return;
            applied = false;
            attempted.reset();
        }
        if (next != active)
        {
            if (!active.empty() && retired.size() < 4096) retired.insert(active);
            active.clear();
            if (next.empty() || retired.size() == 4096 || retired.count(next)) return;
            active = next;
        }
        if (active.empty() || !requested || requested == attempted) return;
        attempted = requested;
        applied = write(requested);
    }
};
}
