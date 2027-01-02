/* The private provider ABI is optional. An older SDK or loader supplies no settings to the F8 panel. */
#pragma once
#include "provider_panel.h"
#include "provider_authoring.h"
#include "hellforge_mod.h"

namespace editorapp::provider
{
#if defined(HF_PROVIDER_MAX_FIELDS)

class Sdk
{
public:
    Transport Bind(const HfApi* api, HfMod* mod, const HfApi* attested)
    {
#ifdef HF_PROVIDER_LAYOUT_EXPORT
        layout_ = nullptr;
#endif
        api_ = api;
        mod_ = mod;
        tickets.clear();
        browse.clear();
        if (!mod || !api || api != attested || api->size < offsetof(HfApi, provider_poll) + sizeof api->provider_poll ||
            !api->provider_group || !api->provider_field || !api->provider_submit || !api->provider_poll) return {};
        return {this, Owners, Read, Submit, Poll, AttachedOwners};
    }

#ifdef HF_PROVIDER_LAYOUT_EXPORT
    void BindLayout(const HfProviderLayoutApiV1* layouts)
    {
        layout_ = layouts && layouts->size >= sizeof *layouts && layouts->core == api_ && layouts->get ? layouts : nullptr;
    }
#endif

    std::vector<AuthorLayout> Layouts(const PageTarget& target, const std::vector<const Snapshot*>& snapshots) const
    {
        std::vector<AuthorLayout> out;
#ifdef HF_PROVIDER_LAYOUT_EXPORT
        if (layout_) for (auto* group : snapshots)
        {
            if (!group || !TargetMatches(group->placement, target)) continue;
            if (auto layout = Layout(*group)) out.push_back(std::move(*layout));
            else if (!group->placement.id.empty()) out.push_back(AuthorPage::RegisteredLayout(*group));
        }
#else
        (void)target; (void)snapshots;
#endif
        return out;
    }

    const std::map<uint64_t, Snapshot>& BrowseSnapshots(const std::string& valuesFor)
    {
        std::set<uint64_t> live;
        for (const auto& group : List())
        {
            const auto placement = Target(group);
            if (placement.id.empty() && !placement.untargeted && (!placement.resource || placement.section.empty())) continue;
            const auto found = browse.find(group.generation);
            if (found == browse.end() || found->second.id.revision != group.revision || found->second.id.owner == valuesFor)
            {
                auto fields = Fields(group);
                if (!fields) continue;
                browse.insert_or_assign(group.generation, Convert(group, *fields));
            }
            live.insert(group.generation);
        }
        for (auto it = browse.begin(); it != browse.end();)
            if (!live.count(it->first)) it = browse.erase(it); else ++it;
        return browse;
    }

private:
    std::map<uint64_t, Snapshot> browse;
    struct Ticket { uint64_t id, local; Identity expected; };

    template<size_t N>
    static std::string String(const char (&text)[N])
    {
        return std::string(text, std::find(text, text + N, '\0'));
    }

#ifdef HF_PROVIDER_LAYOUT_EXPORT
    std::optional<AuthorLayout> Layout(const Snapshot& group) const
    {
        HfProviderLayoutView h{};
        HfProviderLayoutMember members[HF_PROVIDER_LAYOUT_MAX_MEMBERS];
        h.size = sizeof h;
        if (!layout_->get(mod_, group.id.generation, group.id.revision, &h, members, HF_PROVIDER_LAYOUT_MAX_MEMBERS) ||
            h.size < sizeof h || h.generation != group.id.generation || h.revision != group.id.revision || h.reserved ||
            !h.count || h.count > HF_PROVIDER_LAYOUT_MAX_MEMBERS) return {};
        AuthorLayout value{group.id, group.title, h.order, {}};
        for (uint32_t i = 0; i < h.count; ++i)
        {
            const auto& member = members[i];
            if (member.size < sizeof member) return {};
            if (member.kind == HF_PROVIDER_LAYOUT_NATIVE) value.fields.emplace_back("", std::nullopt, String(member.key));
            else if (member.kind == HF_PROVIDER_LAYOUT_FIELD) value.fields.emplace_back(String(member.key), std::nullopt);
            else return {};
        }
        return value;
    }

    const HfProviderLayoutApiV1* layout_ = nullptr;
#endif

    static Type FieldType(uint32_t type)
    {
        switch (type)
        {
            case HF_PROVIDER_BOOL: return Type::Bool;
            case HF_PROVIDER_I64: return Type::Signed;
            case HF_PROVIDER_F64: return Type::Real;
            case HF_PROVIDER_ENUM: return Type::Enum;
            case HF_PROVIDER_KEY: return Type::Key;
            case HF_PROVIDER_REF: return Type::Content;
            default: return Type::Unsigned;
        }
    }

    static Value Decode(const HfProviderValue& value)
    {
        if (value.flags & HF_PROVIDER_AUTO) return Automatic{};
        if (!(value.flags & HF_PROVIDER_PRESENT)) return Unavailable{};
        switch (value.type)
        {
            case HF_PROVIDER_BOOL: return value.data.u64 != 0;
            case HF_PROVIDER_I64: return value.data.i64;
            case HF_PROVIDER_U64: case HF_PROVIDER_ENUM: return value.data.u64;
            case HF_PROVIDER_F64: return value.data.f64;
            case HF_PROVIDER_KEY: return Key{(uint32_t)value.data.u64};
            case HF_PROVIDER_REF:
                return ContentKey{value.data.reference.kind, String(value.data.reference.identity), String(value.data.reference.owner)};
            default: return Unavailable{};
        }
    }

    template<class T>
    static bool EncodeScalar(const Value& value, HfProviderValue& out, uint32_t type, T& dest)
    {
        if (auto* number = std::get_if<T>(&value)) { out.type = type; dest = *number; return true; }
        return false;
    }

    static bool Encode(const Value& value, const HfProviderField& field, const Definition& def, HfProviderValue& out)
    {
        if (!(field.flags & HF_PROVIDER_EDITABLE) || field.type < HF_PROVIDER_BOOL ||
            (field.type > HF_PROVIDER_F64 && (def.type != Type::Enum || def.choices.empty())) || !AcceptsEdit(def, value)) return false;
        if (std::holds_alternative<Automatic>(value))
        {
            out.type = field.type;
            out.flags = HF_PROVIDER_AUTO;
            return (field.flags & HF_PROVIDER_ALLOW_AUTO) != 0;
        }
        out.flags = HF_PROVIDER_PRESENT;
        switch (field.type)
        {
            case HF_PROVIDER_BOOL:
                if (const auto* on = std::get_if<bool>(&value)) { out.type = field.type; out.data.u64 = *on ? 1 : 0; return true; }
                return false;
            case HF_PROVIDER_I64: return EncodeScalar(value, out, field.type, out.data.i64);
            case HF_PROVIDER_U64: case HF_PROVIDER_ENUM: return EncodeScalar(value, out, field.type, out.data.u64);
            case HF_PROVIDER_F64: return EncodeScalar(value, out, field.type, out.data.f64);
            default: return false;
        }
    }

    std::vector<HfProviderGroup> List() const
    {
        std::vector<HfProviderGroup> groups;
        for (uint32_t i = 0; i < 1024; ++i)
        {
            HfProviderGroup group{};
            group.size = sizeof group;
            if (!api_->provider_group(mod_, i, &group)) break;
            if (group.generation && group.field_count <= HF_PROVIDER_MAX_FIELDS && group.owner[0] && group.key[0])
                groups.push_back(group);
        }
        return groups;
    }

    static std::vector<std::string> Owners(void* raw)
    {
        std::set<std::string> owners;
        for (const auto& group : static_cast<Sdk*>(raw)->List()) owners.insert(String(group.owner));
        return {owners.begin(), owners.end()};
    }

#ifdef HF_PROVIDER_CATEGORY_POSITION_V1
    static CategoryPosition CategorySlot(const HfProviderGroup& group)
    {
        if (group.size < offsetof(HfProviderGroup, category_reserved) + sizeof group.category_reserved ||
            group.category_reserved) return CategoryPosition::None;
        const bool anchor = group.target_section[0] != 0;
        switch (group.category_position)
        {
            case HF_PROVIDER_CATEGORY_FIRST: return !anchor ? CategoryPosition::First : CategoryPosition::None;
            case HF_PROVIDER_CATEGORY_LAST: return !anchor ? CategoryPosition::Last : CategoryPosition::None;
            case HF_PROVIDER_CATEGORY_BEFORE: return anchor ? CategoryPosition::Before : CategoryPosition::None;
            case HF_PROVIDER_CATEGORY_AFTER: return anchor ? CategoryPosition::After : CategoryPosition::None;
            default: return CategoryPosition::None;
        }
    }
#endif

    static Placement Target(const HfProviderGroup& group)
    {
        if (group.size < offsetof(HfProviderGroup, target_section) + sizeof group.target_section ||
            group.target_reserved) return {};
#ifdef HF_PROVIDER_TARGET_EDITOR_PAGE
        const bool hasPage = group.size >= offsetof(HfProviderGroup, target_page) + sizeof group.target_page;
        if (group.target_kind == HF_PROVIDER_TARGET_EDITOR_PAGE && !group.target && hasPage)
            return {0, String(group.target_section), String(group.target_category), String(group.target_page)};
#ifdef HF_PROVIDER_CATEGORY_POSITION_V1
        if (group.target_kind == HF_PROVIDER_TARGET_EDITOR_CATEGORY)
        {
            const auto slot = CategorySlot(group);
            if (slot == CategoryPosition::None || group.target || !group.target_category[0] || !group.target_page[0]) return {};
            return {0, {}, String(group.target_category), String(group.target_page), false, slot, String(group.target_section)};
        }
#endif
        if (hasPage && (group.target_category[0] || group.target_page[0])) return {};
#endif
        if (!group.target_kind && !group.target && !group.target_section[0])
            return {0, {}, {}, {}, true};
        if (group.target_kind != HF_KIND_ENTITY) return {};
        return {group.target, String(group.target_section)};
    }

    static std::vector<std::string> AttachedOwners(void* raw, const PageTarget& selected)
    {
        std::set<std::string> owners;
        for (const auto& group : static_cast<Sdk*>(raw)->List())
            if (auto target = Target(group); TargetMatches(target, selected) && (!target.section.empty() || !target.id.empty())) owners.insert(String(group.owner));
        return {owners.begin(), owners.end()};
    }

    std::optional<std::vector<HfProviderField>> Fields(const HfProviderGroup& group) const
    {
        std::vector<HfProviderField> fields;
        for (uint32_t i = 0; i < group.field_count; ++i)
        {
            HfProviderField field{};
            field.size = sizeof field;
            if (!api_->provider_field(mod_, group.generation, group.revision, i, &field)) return {};
            fields.push_back(field);
        }
        return fields;
    }

    std::vector<Choice> EnumChoices(const HfProviderGroup& group, const HfProviderField& field) const
    {
        std::vector<Choice> choices;
#ifdef HF_PROVIDER_MAX_CHOICES
        if (field.type != HF_PROVIDER_ENUM || api_->size < offsetof(HfApi, provider_enum_choice) + sizeof api_->provider_enum_choice ||
            !api_->provider_enum_choice) return choices;
        for (uint32_t i = 0; i < HF_PROVIDER_MAX_CHOICES; ++i)
        {
            HfProviderChoice choice{};
            choice.size = sizeof choice;
            if (!api_->provider_enum_choice(mod_, group.generation, group.revision, field.key, i, &choice)) break;
            if (!choice.title[0]) return {};
            choices.push_back({choice.value, String(choice.title)});
        }
#else
        (void)group; (void)field;
#endif
        return choices;
    }

    Field Convert(const HfProviderGroup& group, const HfProviderField& field) const
    {
        Definition def{String(field.key), FieldType(field.type), (field.flags & HF_PROVIDER_ALLOW_AUTO) != 0, String(field.title), String(field.unit)};
        def.choices = EnumChoices(group, field);
        const bool editable = (field.flags & HF_PROVIDER_EDITABLE) != 0 && (field.type <= HF_PROVIDER_F64 || !def.choices.empty());
        if (field.flags & HF_PROVIDER_BOUNDED)
        {
            def.min = Decode(field.minimum);
            def.max = Decode(field.maximum);
        }
        return {std::move(def), Decode(field.configured), Decode(field.effective), Decode(field.default_value),
                "Mod provider", editable ? "" : "Read only", editable};
    }

    Snapshot Convert(const HfProviderGroup& group, const std::vector<HfProviderField>& fields) const
    {
        Snapshot view{{String(group.owner), String(group.key), group.generation, group.revision}, {}, String(group.title), Target(group)};
        for (auto& field : fields) view.fields.push_back(Convert(group, field));
        return view;
    }

    static std::optional<std::vector<Snapshot>> Read(void* raw, const std::string& owner)
    {
        auto& sdk = *static_cast<Sdk*>(raw);
        std::vector<Snapshot> result;
        for (const auto& group : sdk.List())
        {
            if (String(group.owner) != owner) continue;
            auto fields = sdk.Fields(group);
            if (!fields) return {};
            result.push_back(sdk.Convert(group, *fields));
        }
        return result;
    }

    std::optional<std::vector<HfProviderEdit>> Edits(const Request& request) const
    {
        auto groups = List();
        auto current = std::find_if(groups.begin(), groups.end(), [&](const HfProviderGroup& g) {
            return g.generation == request.expected.generation && g.revision == request.expected.revision &&
                String(g.owner) == request.expected.owner && String(g.key) == request.expected.group;
        });
        if (current == groups.end()) return {};
        auto fields = Fields(*current);
        if (!fields) return {};
        std::vector<HfProviderEdit> edits;
        for (const auto& pair : request.edits)
        {
            const auto& key = pair.first;
            auto field = std::find_if(fields->begin(), fields->end(), [&](const HfProviderField& f) { return String(f.key) == key; });
            HfProviderEdit edit{};
            if (key.size() >= sizeof edit.key || field == fields->end() || !Encode(pair.second, *field, Convert(*current, *field).definition, edit.value)) return {};
            std::copy(key.begin(), key.end(), edit.key);
            edits.push_back(edit);
        }
        return edits;
    }

    static bool Submit(void* raw, const Request& request, std::string& refusal)
    {
        auto& sdk = *static_cast<Sdk*>(raw);
        auto edits = sdk.Edits(request);
        if (!edits || edits->empty()) { refusal = "The provider changed or no longer allows these edits."; return false; }
        HfProviderBatch batch{sizeof batch, (uint32_t)edits->size(), request.expected.generation, request.expected.revision, edits->data()};
        uint64_t ticket = sdk.api_->provider_submit(sdk.mod_, &batch);
        if (!ticket) { refusal = "The loader declined the setting changes."; return false; }
        sdk.tickets.push_back({ticket, request.ticket, request.expected});
        return true;
    }

    static Timing ApplyTiming(uint32_t value)
    {
        switch (value)
        {
            case HF_PROVIDER_EFFECT_NOW: return Timing::Now;
            case HF_PROVIDER_EFFECT_NEXT_USE: return Timing::NextUse;
            case HF_PROVIDER_EFFECT_REEQUIP: return Timing::Reequip;
            case HF_PROVIDER_EFFECT_NEXT_MISSION: return Timing::Mission;
            default: return Timing::Unknown;
        }
    }

    static Persistence SaveState(uint32_t value)
    {
        if (value == HF_PROVIDER_PERSIST_SAVED) return Persistence::Saved;
        if (value == HF_PROVIDER_PERSIST_FAILED) return Persistence::Failed;
        return Persistence::NotRequested;
    }

    std::optional<Snapshot> Committed(const Ticket& ticket, const HfProviderReceipt& reply) const
    {
        for (const auto& group : List())
        {
            if (group.generation != reply.generation || group.revision != reply.revision ||
                String(group.owner) != ticket.expected.owner || String(group.key) != ticket.expected.group) continue;
            auto fields = Fields(group);
            return fields ? std::make_optional(Convert(group, *fields)) : std::nullopt;
        }
        return {};
    }

    Result ReadReceipt(const Ticket& ticket) const
    {
        HfProviderReceipt reply{};
        reply.size = sizeof reply;
        Result result{ticket.local, ticket.expected, Outcome::Stale, Timing::Unknown, Persistence::NotRequested, {}};
        if (!api_->provider_poll(mod_, ticket.id, &reply) || reply.ticket != ticket.id || reply.generation != ticket.expected.generation)
            return result;
        result.reason = String(reply.reason);
        result.timing = ApplyTiming(reply.effect);
        if (reply.status == HF_PROVIDER_QUEUED || reply.status == HF_PROVIDER_RUNNING) result.outcome = Outcome::Queued;
        if (reply.status == HF_PROVIDER_REFUSED) result.outcome = Outcome::Refused;
        if (reply.status == HF_PROVIDER_COMMITTED)
        {
            result.observed = Committed(ticket, reply);
            if (result.observed) result.outcome = Outcome::Applied;
            else result.reason = "The applied settings changed again before the editor could read them.";
            result.persistence = SaveState(reply.persistence);
        }
        return result;
    }

    static std::vector<Receipt> Poll(void* raw)
    {
        auto& sdk = *static_cast<Sdk*>(raw);
        std::vector<Receipt> replies;
        auto& tickets = sdk.tickets;
        for (auto it = tickets.begin(); it != tickets.end(); )
        {
            auto result = sdk.ReadReceipt(*it);
            if (result.outcome == Outcome::Queued) ++it;
            else it = tickets.erase(it);
            replies.emplace_back(std::move(result));
        }
        return replies;
    }

    const HfApi* api_ = nullptr;
    HfMod* mod_ = nullptr;
    std::vector<Ticket> tickets;
};
#else
struct Sdk
{
    Transport Bind(const HfApi*, HfMod*, const HfApi*) { return {}; }
    std::vector<AuthorLayout> Layouts(uint64_t, const std::vector<const Snapshot*>&) const { return {}; }
};
#endif
}
