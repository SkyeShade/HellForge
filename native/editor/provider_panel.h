/* A provider's settings in F8. Only Tick touches the transport. The view works on the model's own snapshots. */
#pragma once
#include "provider_values.h"
#include <algorithm>
#include <functional>
#include <set>

namespace editorapp::provider
{
struct SaveReceipt { uint64_t ticket; Identity id; Persistence state; };
using Receipt = std::variant<Result, SaveReceipt>;
struct Transport
{
    void* context = nullptr;
    std::vector<std::string> (*owners)(void*) = nullptr;
    /* No snapshot can mean data is temporarily unavailable. An empty snapshot means no groups remain. */
    std::optional<std::vector<Snapshot>> (*read)(void*, const std::string&) = nullptr;
    bool (*submit)(void*, const Request&, std::string& refusal) = nullptr;
    std::vector<Receipt> (*poll)(void*) = nullptr;
    std::vector<std::string> (*attached)(void*, const PageTarget&) = nullptr;
    explicit operator bool() const { return owners && read && submit && poll; }
};

template<class T>
static inline std::optional<Value> ParseNumber(const std::string& text)
{
    T value{};
    const char* end = text.data() + text.size();
    auto parsed = std::from_chars(text.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) return {};
    return Value(value);
}

inline std::optional<Value> Parse(Type type, const std::string& text)
{
    switch (type)
    {
        case Type::Signed: return ParseNumber<int64_t>(text);
        case Type::Unsigned: return ParseNumber<uint64_t>(text);
        case Type::Real:
        {
            auto value = ParseNumber<double>(text);
            if (value && std::isfinite(std::get<double>(*value))) return value;
            return {};
        }
        default: return {};
    }
}

struct ApplyIssues { int refusedGroups = 0, expiredDrafts = 0, unsavedGroups = 0; };

class Panel
{
public:
    /* The adapter polls only tickets it submitted for this binding. A rebind must also clear its ticket map. */
    void Bind(Transport value)
    {
        *this = Panel{};
        transport = value;
    }
    void GuardDispatch(std::function<bool(const Request&)> guard)
    {
        dispatchGuard = std::move(guard);
    }

    void Watch(const PageTarget& target)
    {
        if (watched != target) attachedOwners.clear();
        watched = target;
    }
    void RefreshForReset(std::set<std::string> ids) { resetOwners = std::move(ids); }
    std::vector<const Snapshot*> Snapshots() const
    {
        std::vector<const Snapshot*> out;
        for (const auto& [key, group] : groups)
            if (const Snapshot* value = group.Read(); value && attachedOwners.count(key.first) && TargetMatches(value->placement, watched))
                out.push_back(value);
        return out;
    }
    Group* FieldGroup(const std::string& owner, const std::string& group)
    {
        const auto it = groups.find({owner, group});
        return it != groups.end() && it->second.Read() ? &it->second : nullptr;
    }
    int DraftCount() const
    {
        int count = 0;
        for (const auto& [key, group] : groups) count += (int)group.Drafts().size();
        return count;
    }
    bool HasEditableDrafts() const
    {
        return std::any_of(groups.begin(), groups.end(), [](const auto& item)
        {
            return item.second.CanEdit() && !item.second.Drafts().empty();
        });
    }
    void DiscardDrafts()
    {
        for (auto& [key, group] : groups) group.DiscardDrafts();
    }
    std::vector<Identity> DraftGroups() const
    {
        std::vector<Identity> ids;
        for (const auto& [key, group] : groups)
            if (group.Read() && !group.Drafts().empty()) ids.push_back(group.Read()->id);
        return ids;
    }
    ApplyIssues TakeApplyIssues() { return std::exchange(issues, {}); }
    bool Bound() const { return static_cast<bool>(transport); }
    bool Available(const std::string& id) const { return owners.count(id) != 0; }
    const std::string& Owner() const { return owner; }
    bool Open(const std::string& id)
    {
        if (!Available(id)) return false;
        owner = id;
        return true;
    }
    void Close() { owner.clear(); }

    std::vector<std::string> Groups() const
    {
        std::vector<std::string> keys;
        for (auto& [key, group] : groups)
            if (key.first == owner && group.Read()) keys.push_back(key.second);
        return keys;
    }
    Group* Find(const std::string& key)
    {
        auto it = groups.find({owner, key});
        return it != groups.end() && it->second.Read() ? &it->second : nullptr;
    }
    bool Queue(const std::string& key) { return Queue(owner, key); }
    bool Queue(const std::string& owner, const std::string& key, std::optional<uint64_t> generation = {})
    {
        Group* group = FieldGroup(owner, key);
        if (!group || (generation && group->Read()->id.generation != *generation)) return false;
        auto request = group->Submit();
        if (!request) return false;
        outgoing.push_back(std::move(*request));
        return true;
    }

    void Tick()
    {
        if (!Bound()) return;
        auto listed = transport.owners(transport.context);
        owners = {listed.begin(), listed.end()};
        for (auto& [key, group] : groups)
            if (!Available(key.first)) Retire(group);
        if (!owner.empty() && !Available(owner)) Close();
        for (auto& receipt : transport.poll(transport.context)) Deliver(std::move(receipt));
        RefreshWatched();
        if (!owner.empty()) ReadOwner(owner);
        for (const auto& id : std::exchange(resetOwners, {}))
            if (Available(id) && id != owner && !attachedOwners.count(id)) ReadOwner(id);
        for (const auto& next : std::exchange(outgoing, {})) Dispatch(next);
    }

private:
    void Retire(Group& group)
    {
        const int drafts = (int)group.Drafts().size();
        if (const auto* snapshot = group.Read(); snapshot && group.Remove(snapshot->id)) issues.expiredDrafts += drafts;
    }
    Group* Match(const Identity& id)
    {
        auto it = groups.find({id.owner, id.group});
        return it != groups.end() && it->second.Read() ? &it->second : nullptr;
    }
    void RefreshWatched()
    {
        attachedOwners.clear();
        if (!watched || !transport.attached) return;
        for (const auto& id : transport.attached(transport.context, watched))
            if (attachedOwners.insert(id).second) ReadOwner(id);
    }

    void ReadOwner(const std::string& owner)
    {
        auto snapshots = transport.read(transport.context, owner);
        if (!snapshots) return;
        std::set<std::string> seen;
        for (auto& snapshot : *snapshots)
        {
            if (snapshot.id.owner != owner) continue;
            auto& group = groups[{owner, snapshot.id.group}];
            seen.insert(snapshot.id.group);
            const auto* current = group.Read();
            /* Our callback can commit after Poll and before this read. Take its receipt before interpreting a new revision. */
            if (current && !group.CanEdit() && current->id.generation == snapshot.id.generation &&
                current->id.revision != snapshot.id.revision) continue;
            const int drafts = (int)group.Drafts().size();
            if (group.Observe(std::move(snapshot)) && group.Drafts().empty()) issues.expiredDrafts += drafts;
        }
        for (auto& [key, group] : groups)
            if (key.first == owner && !seen.count(key.second)) Retire(group);
    }
    void Finish(Group& group, Result result)
    {
        const Outcome outcome = result.outcome;
        const auto persistence = result.persistence;
        const int drafts = (int)group.Drafts().size();
        if (!group.Finish(std::move(result))) return;
        if (outcome == Outcome::Refused) ++issues.refusedGroups;
        if (outcome == Outcome::Stale) issues.expiredDrafts += drafts;
        if (outcome == Outcome::Applied && persistence == Persistence::Failed) ++issues.unsavedGroups;
    }
    void Deliver(Receipt receipt)
    {
        if (auto* result = std::get_if<Result>(&receipt))
        {
            if (auto* group = Match(result->expected)) Finish(*group, std::move(*result));
            return;
        }
        auto& saved = std::get<SaveReceipt>(receipt);
        if (auto* group = Match(saved.id); group && group->FinishSave(saved.ticket, saved.id, saved.state) &&
            saved.state == Persistence::Failed) ++issues.unsavedGroups;
    }
    void Dispatch(const Request& request)
    {
        Group* group = Match(request.expected);
        if (!group || !(group->Read()->id == request.expected)) return;
        std::string refusal;
        if (dispatchGuard && !dispatchGuard(request))
        {
            refusal = "A reused field is now locked or no longer belongs to this provider.";
            Finish(*group, {request.ticket, request.expected, Outcome::Refused, Timing::Unknown, Persistence::NotRequested, {}, std::move(refusal)});
            return;
        }
        if (!transport.submit(transport.context, request, refusal))
            Finish(*group, {request.ticket, request.expected, Outcome::Refused, Timing::Unknown, Persistence::NotRequested, {}, std::move(refusal)});
    }

    Transport transport;
    std::function<bool(const Request&)> dispatchGuard;
    std::string owner;
    PageTarget watched;
    std::set<std::string> owners, attachedOwners, resetOwners;
    std::map<std::pair<std::string, std::string>, Group> groups;
    std::vector<Request> outgoing;
    ApplyIssues issues;
};
}
