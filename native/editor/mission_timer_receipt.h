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

// This describes the local receipt feature, not a live progression or reward result.
class ScopeTrace
{
    enum class Mode { Inactive, Unsupported, NoLocalFeed, Local };
    Mode last = Mode::Inactive;

    const char* Update(Mode next)
    {
        if (next == last) return nullptr;
        last = next;
        switch (next)
        {
            case Mode::Unsupported: return "scope=unknown outcome=local_receipt_api_unavailable";
            case Mode::NoLocalFeed: return "scope=local outcome=local_receipt_feed_unavailable";
            case Mode::Local: return "scope=local outcome=local_receipt_waiting";
            case Mode::Inactive: return nullptr;
        }
        return nullptr;
    }

public:
    const char* Unavailable() { return Update(Mode::Unsupported); }
    const char* Observe(bool inMission, bool hasFeed)
    {
        return Update(!inMission ? Mode::Inactive : hasFeed ? Mode::Local : Mode::NoLocalFeed);
    }
};

enum class Outcome { ReceiptStock, ReceiptOverride, Applied, ApplyRefused, Restored, RestoreRetry };
inline const char* OutcomeLabel(Outcome event)
{
    switch (event)
    {
        case Outcome::ReceiptStock: return "receipt_accepted_stock";
        case Outcome::ReceiptOverride: return "receipt_accepted_override";
        case Outcome::Applied: return "applied_verified";
        case Outcome::ApplyRefused: return "apply_refused";
        case Outcome::Restored: return "override_removed";
        case Outcome::RestoreRetry: return "restore_refused_retrying";
    }
    return "";
}

enum class WriteResult { Refused, Verified, RestoreNeeded };

template<class Set, class Matches>
WriteResult WriteChecked(std::optional<float> requested, Set set, Matches matches)
{
    if (!set(requested)) return WriteResult::Refused;
    if (!requested || matches(*requested)) return WriteResult::Verified;
    return set(std::nullopt) ? WriteResult::Refused : WriteResult::RestoreNeeded;
}

struct Silent { void operator()(Outcome) const {} };

class Layer
{
    std::string active;
    std::set<std::string> retired;
    std::optional<float> attempted;
    WriteResult lastWrite = WriteResult::Refused;
    bool restoreReported = false, applyReported = false;

    template<class Write, class Report>
    bool ResetOverride(Write& write, Report& report)
    {
        if (lastWrite != WriteResult::Refused && !RestoreOverride(write, report)) return false;
        attempted.reset();
        applyReported = false;
        return true;
    }

    template<class Write, class Report>
    bool RestoreOverride(Write& write, Report& report)
    {
        if (write(std::nullopt) != WriteResult::Verified)
        {
            if (!restoreReported) report(Outcome::RestoreRetry);
            restoreReported = true;
            return false;
        }
        lastWrite = WriteResult::Refused;
        restoreReported = false;
        report(Outcome::Restored);
        return true;
    }

    bool StartGeneration(const std::string& next)
    {
        if (!active.empty() && retired.size() < 4096) retired.insert(active);
        active.clear();
        if (next.empty() || retired.size() == 4096 || retired.count(next)) return false;
        active = next;
        return true;
    }

public:
    template<class Write, class Report = Silent>
    void Update(const std::optional<Deployment>& deployment, std::optional<float> requested, Write write, Report report = {})
    {
        const std::string next = deployment ? deployment->generation : "";
        if ((next != active || requested != attempted) && !ResetOverride(write, report)) return;
        // A successful write without readback can still leave our layer installed.
        if (lastWrite == WriteResult::RestoreNeeded && !RestoreOverride(write, report)) return;
        if (next != active)
        {
            if (!StartGeneration(next)) return;
            report(requested ? Outcome::ReceiptOverride : Outcome::ReceiptStock);
        }
        if (active.empty() || !requested || lastWrite == WriteResult::Verified) return;
        attempted = requested;
        lastWrite = write(requested);
        if (lastWrite == WriteResult::Verified) report(Outcome::Applied);
        else if (!applyReported)
        {
            report(Outcome::ApplyRefused);
            applyReported = true;
        }
    }
};
}
