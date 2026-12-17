/* The F8 model for registered mod settings. It owns its copies so a provider can unload while F8 is open. */
#pragma once
#include "provider_placement.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <charconv>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace editorapp::provider
{
enum class Type { Bool, Signed, Unsigned, Real, Key, Content, Enum };
enum class Outcome { Idle, Queued, Applied, Refused, Stale };
enum class Timing { Unknown, Now, NextUse, Reequip, Mission, Ship };
enum class Persistence { NotRequested, Pending, Saved, Failed };

struct Automatic {};
struct Unavailable {};
struct Key { uint32_t code; };
struct ContentKey { uint32_t kind; std::string name; std::string owner = {}; };
using Value = std::variant<Automatic, Unavailable, bool, int64_t, uint64_t, double, Key, ContentKey>;

inline std::string Text(const Value& value)
{
    if (std::holds_alternative<Automatic>(value)) return "Auto";
    if (std::holds_alternative<Unavailable>(value)) return "Unavailable";
    if (const auto* boolean = std::get_if<bool>(&value)) return *boolean ? "On" : "Off";
    if (const auto* integer = std::get_if<int64_t>(&value)) return std::to_string(*integer);
    if (const auto* integer = std::get_if<uint64_t>(&value)) return std::to_string(*integer);
    if (const auto* real = std::get_if<double>(&value))
    {
        char out[32];
        auto result = std::to_chars(out, out + sizeof(out), *real);
        return result.ec == std::errc{} ? std::string(out, result.ptr) : "Unavailable";
    }
    if (const auto* key = std::get_if<Key>(&value)) return std::to_string(key->code);
    return std::get<ContentKey>(value).name;
}

struct Identity
{
    std::string owner, group;
    uint64_t generation, revision;
    bool SameGroup(const Identity& rhs) const { return owner == rhs.owner && group == rhs.group; }
    bool operator==(const Identity& rhs) const { return SameGroup(rhs) && generation == rhs.generation && revision == rhs.revision; }
};

struct Choice { uint64_t value; std::string label; };

struct Definition
{
    std::string key;
    Type type;
    bool automatic;
    std::string title = {}, unit = {};
    std::optional<Value> min = {}, max = {};
    std::vector<Choice> choices = {};
};
inline const Choice* ChoiceOf(const Definition& def, const Value& value)
{
    const auto* id = std::get_if<uint64_t>(&value);
    if (id) for (const Choice& choice : def.choices) if (choice.value == *id) return &choice;
    return nullptr;
}

inline std::string Text(const Definition& def, const Value& value)
{
    const auto* choice = def.type == Type::Enum ? ChoiceOf(def, value) : nullptr;
    return choice ? choice->label : Text(value);
}

inline int ChoiceCount(const Definition& def)
{
    if (def.type != Type::Bool && (def.type != Type::Enum || def.choices.empty())) return 0;
    return (def.type == Type::Bool ? 2 : (int)def.choices.size()) + (def.automatic ? 1 : 0);
}

inline std::optional<Value> ChoiceAt(const Definition& def, int index)
{
    if (index < 0 || index >= ChoiceCount(def)) return {};
    if (def.automatic && index-- == 0) return Value(Automatic{});
    if (def.type == Type::Bool) return Value(index != 0);
    return Value(def.choices[index].value);
}

inline int ChoiceIndex(const Definition& def, const Value& value)
{
    const int first = def.automatic ? 1 : 0;
    if (def.type == Type::Bool)
        if (const auto* selected = std::get_if<bool>(&value)) return first + (*selected ? 1 : 0);
    if (def.type == Type::Enum)
        if (const auto* choice = ChoiceOf(def, value)) return first + (int)(choice - def.choices.data());
    return -1;
}

/* A reported value can be absent without making a valid configured edit disappear. */
struct Field
{
    Definition definition;
    Value configured, effective, base;
    std::string source, inactive;
    bool editable = true;
};
inline bool IsConcrete(const Value& value)
{
    return !std::holds_alternative<Automatic>(value) && !std::holds_alternative<Unavailable>(value);
}

inline const Value& ControlValue(const Field& field, const Value* draft = nullptr)
{
    if (draft && std::holds_alternative<Automatic>(*draft)) return field.base;
    if (draft && IsConcrete(*draft)) return *draft;
    if (IsConcrete(field.effective)) return field.effective;
    return IsConcrete(field.configured) ? field.configured : field.effective;
}

struct Snapshot { Identity id; std::vector<Field> fields; std::string title = {}; Placement placement = {}; };
using Draft = std::map<std::string, Value>;
struct Request { uint64_t ticket; Identity expected; Draft edits; };
struct Result
{
    uint64_t ticket;
    Identity expected;
    Outcome outcome;
    Timing timing;
    Persistence persistence;
    std::optional<Snapshot> observed;
    std::string reason = {};
};

inline bool Accepts(const Definition& def, const Value& value, bool allowAuto)
{
    if (std::holds_alternative<Automatic>(value)) return allowAuto && def.automatic;
    switch (def.type)
    {
        case Type::Bool: return std::holds_alternative<bool>(value);
        case Type::Signed: return std::holds_alternative<int64_t>(value);
        case Type::Unsigned: return std::holds_alternative<uint64_t>(value);
        case Type::Enum: return ChoiceOf(def, value) != nullptr;
        case Type::Real:
            if (const auto* real = std::get_if<double>(&value)) return std::isfinite(*real);
            return false;
        case Type::Key: return std::holds_alternative<Key>(value);
        case Type::Content:
            if (const auto* ref = std::get_if<ContentKey>(&value)) return ref->kind && !ref->name.empty();
            return false;
    }
    return false;
}

inline bool WithinEditLimits(const Definition& def, const Value& value)
{
    if (!def.min && !def.max) return true;
    if (std::holds_alternative<Automatic>(value)) return true;
    return std::visit([&](const auto& number) {
        using T = std::decay_t<decltype(number)>;
        if constexpr (std::is_arithmetic_v<T>)
        {
            const auto* lower = def.min ? std::get_if<T>(&*def.min) : nullptr;
            const auto* upper = def.max ? std::get_if<T>(&*def.max) : nullptr;
            return (!def.min || (lower && number >= *lower)) && (!def.max || (upper && number <= *upper));
        }
        return false;
    }, value);
}

/* Move integer controls in their storage type. A double cannot distinguish adjacent 64-bit integers. */
template<class T>
inline T NudgedNumber(const Definition& def, T current, int direction, double step)
{
    constexpr auto lo = std::numeric_limits<T>::lowest();
    constexpr auto hi = std::numeric_limits<T>::max();
    const T amount = static_cast<T>(step);
    T result = direction < 0 ? (current < lo + amount ? lo : current - amount) :
        (current > hi - amount ? hi : current + amount);
    if (def.min) if (auto lower = std::get_if<T>(&*def.min)) result = std::max(result, *lower);
    if (def.max) if (auto upper = std::get_if<T>(&*def.max)) result = std::min(result, *upper);
    return result;
}

inline bool AcceptsEdit(const Definition& def, const Value& value)
{
    return Accepts(def, value, true) && WithinEditLimits(def, value);
}

inline std::optional<Value> ResetEdit(const Field& field)
{
    if (field.definition.automatic) return Value(Automatic{});
    if (IsConcrete(field.base) && AcceptsEdit(field.definition, field.base)) return field.base;
    return {};
}

/* Automatic is a mode, not the concrete number it currently produces. */
inline bool SameSetting(const Value& left, const Value& right)
{
    return std::visit([&](const auto& value)
    {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, Automatic>) return std::holds_alternative<Automatic>(right);
        if constexpr (std::is_arithmetic_v<T>)
            if (const auto* other = std::get_if<T>(&right)) return *other == value;
        return false;
    }, left);
}

/* An effective value may differ from its configuration without being a player edit. */
inline std::optional<Value> ConfiguredReset(const Field& field)
{
    if (!field.editable || !IsConcrete(field.configured)) return {};
    const auto value = ResetEdit(field);
    return value && !SameSetting(field.configured, *value) ? value : std::nullopt;
}

class Group
{
public:
    const Field* Get(const std::string& key) const
    {
        if (current) for (const Field& field : current->fields) if (field.definition.key == key) return &field;
        return nullptr;
    }

    const Snapshot* Read() const { return current ? &*current : nullptr; }
    bool CanEdit() const { return current.has_value() && !pending; }
    const Draft& Drafts() const { return drafts; }
    Outcome LastOutcome() const { return outcome; }
    Timing LastTiming() const { return timing; }
    Persistence LastPersistence() const { return persistence; }
    const std::string& LastReason() const { return reason; }

    bool Remove(const Identity& id)
    {
        if (!current || !current->id.SameGroup(id) || current->id.generation != id.generation) return false;
        retired = id;
        current.reset();
        Forget();
        outcome = Outcome::Stale;
        return true;
    }

    bool Observe(Snapshot next)
    {
        if (!Valid(next) || !AcceptsIdentity(next.id)) return false;
        if (current && !(next.id == current->id)) InvalidateDrafts();
        current = std::move(next);
        return true;
    }

    bool Stage(const std::string& key, Value value)
    {
        const Field* field = Get(key);
        if (pending || !field || !field->editable || !AcceptsEdit(field->definition, value)) return false;
        drafts.insert_or_assign(key, std::move(value));
        if (outcome == Outcome::Refused) { outcome = Outcome::Idle; timing = Timing::Unknown; reason.clear(); }
        return true;
    }

    bool Discard(const std::string& key) { return !pending && drafts.erase(key) != 0; }

    void DiscardDrafts()
    {
        if (CanEdit()) drafts.clear();
    }

    std::optional<Request> Submit()
    {
        if (pending || !current || drafts.empty() || lastTicket == UINT64_MAX) return {};
        for (const auto& [key, value] : drafts)
        {
            const Field* field = Get(key);
            if (!field || !field->editable || !AcceptsEdit(field->definition, value)) return {};
        }
        pending = Request{++lastTicket, current->id, drafts};
        reason.clear();
        outcome = Outcome::Queued;
        timing = Timing::Unknown;
        persistence = Persistence::NotRequested;
        return pending;
    }

    bool FinishSave(uint64_t ticket, const Identity& id, Persistence state)
    {
        if (ticket != lastTicket || !current || !(id == current->id) || persistence != Persistence::Pending ||
            (state != Persistence::Saved && state != Persistence::Failed)) return false;
        persistence = state;
        return true;
    }

    bool Finish(Result result)
    {
        if (!pending || result.ticket != pending->ticket || !(result.expected == pending->expected)) return false;
        if (result.outcome == Outcome::Applied)
        {
            if (!result.observed || !Valid(*result.observed)) return false;
            const Identity& next = result.observed->id;
            if (!next.SameGroup(result.expected) || next.generation != result.expected.generation ||
                next.revision <= result.expected.revision) return false;
            current = std::move(result.observed);
            drafts.clear();
        }
        else if (result.outcome != Outcome::Queued && result.outcome != Outcome::Refused && result.outcome != Outcome::Stale)
            return false;
        if (result.outcome == Outcome::Stale) drafts.clear();
        if (result.outcome != Outcome::Queued) pending.reset();
        outcome = result.outcome;
        timing = result.timing;
        persistence = result.persistence;
        reason = std::move(result.reason);
        return true;
    }

private:
    bool AcceptsIdentity(const Identity& next) const
    {
        if (retired && (!next.SameGroup(*retired) || next.generation <= retired->generation)) return false;
        if (!current) return true;
        const Identity& old = current->id;
        if (!next.SameGroup(old) || next.generation < old.generation) return false;
        return next.generation != old.generation || next.revision >= old.revision;
    }

    void InvalidateDrafts()
    {
        const bool stale = pending || !drafts.empty();
        Forget();
        if (stale) outcome = Outcome::Stale;
    }

    static bool ReadableType(const Definition& def, const Value& value)
    {
        return std::holds_alternative<Unavailable>(value) || Accepts(def, value, false) ||
            (def.type == Type::Enum && def.choices.empty() && std::holds_alternative<uint64_t>(value));
    }

    static bool Valid(const Snapshot& snapshot)
    {
        if (snapshot.id.owner.empty() || snapshot.id.group.empty() || !snapshot.id.generation) return false;
        std::map<std::string, bool> keys;
        for (const Field& field : snapshot.fields)
        {
            const Definition& def = field.definition;
            const bool legacyEnum = def.type == Type::Enum && def.choices.empty() && !field.editable &&
                std::holds_alternative<uint64_t>(field.configured);
            if (def.key.empty() || !keys.emplace(def.key, true).second ||
                (!legacyEnum && !std::holds_alternative<Unavailable>(field.configured) && !Accepts(def, field.configured, true)) ||
                !ReadableType(def, field.effective) || !ReadableType(def, field.base)) return false;
        }
        return true;
    }

    void Forget()
    {
        pending.reset();
        drafts.clear();
        reason.clear();
        outcome = Outcome::Idle;
        timing = Timing::Unknown;
        persistence = Persistence::NotRequested;
    }

    std::optional<Snapshot> current;
    std::optional<Identity> retired;
    std::optional<Request> pending;
    Draft drafts;
    uint64_t lastTicket = 0;
    std::string reason;
    Outcome outcome = Outcome::Idle;
    Timing timing = Timing::Unknown;
    Persistence persistence = Persistence::NotRequested;
};

inline const char* TimingText(Timing timing)
{
    switch (timing)
    {
        case Timing::Now: return "Now";
        case Timing::NextUse: return "Next use";
        case Timing::Reequip: return "Next re-equip";
        case Timing::Mission: return "Next mission";
        case Timing::Ship: return "On the ship";
        default: return "Not known";
    }
}

inline std::string StateText(Outcome outcome, Persistence persistence)
{
    switch (outcome)
    {
        case Outcome::Idle: return {};
        case Outcome::Queued: return "Pending";
        case Outcome::Refused: return "Refused";
        case Outcome::Stale: return "Source changed. Review the values again.";
        case Outcome::Applied: break;
    }
    switch (persistence)
    {
        case Persistence::Pending: return "Applied · Save pending";
        case Persistence::Saved: return "Applied · Saved";
        case Persistence::Failed: return "Applied · Save failed";
        default: return "Applied";
    }
}
}
