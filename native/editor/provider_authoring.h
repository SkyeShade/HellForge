/* Opt-in presentation is separate from group settings and native stock drafts. */
#pragma once
#include "existing_row_binding.h"
#include "provider_panel.h"

namespace editorapp::provider
{
struct AuthorField
{
    std::string field;
    std::optional<ExistingAddress> native;
    std::string reference;
    AuthorField(std::string field, std::optional<ExistingAddress> native, std::string reference = {})
        : field(std::move(field)), native(std::move(native)), reference(std::move(reference)) {}
};
struct AuthorLayout { Identity identity; std::string title; int order; std::vector<AuthorField> fields; };
using ExistingRule = std::function<ExistingPolicy(const catalog::Row&)>;
using ExistingGrant = std::function<bool(const ExistingClaim&)>;

struct AuthoredRow
{
    Identity identity;
    std::string field;
    const catalog::Row* stock = nullptr;
    std::optional<ExistingBinding> link;
    std::string prefix;
};

struct AuthoredGroup
{
    Identity identity;
    std::string title, section;
    int order, fieldCountDelta;
    std::vector<AuthoredRow> rows;
    std::string categoryKey = {};
    CategoryPosition categoryPosition = CategoryPosition::None;
    std::string categoryAnchor = {};
};

class AuthorPage
{
public:
    std::vector<AuthoredGroup> Build(Panel& panel, const catalog::Object& page, const PageTarget& selected,
        const std::vector<AuthorLayout>& proposals, const ExistingRule& policy = {}, const ExistingGrant& grant = {})
    {
        auto admitted = Placed(panel, page, selected, proposals);
        std::vector<ClaimView> claims;
        for (const auto& p : admitted)
            for (const auto& f : p.layout->fields)
                if (f.native) claims.push_back({{*f.native, p.group->Read()->id, f.field}, p.group});
        std::vector<AuthoredGroup> groups;
        for (const auto& p : admitted) groups.push_back(Present(p, page, selected.resource, admitted, claims, policy, grant));
        std::sort(groups.begin(), groups.end(), [](const auto& a, const auto& b)
        {
            return std::tie(a.order, a.identity.owner, a.identity.group) < std::tie(b.order, b.identity.owner, b.identity.group);
        });
        return groups;
    }

    static const catalog::Category* Section(const Snapshot& snapshot,
        const catalog::Object& page, const PageTarget& selected)
    {
        return FindSection(snapshot.placement, page, selected);
    }

    static std::optional<std::string> CategoryAnchor(const Snapshot& snapshot,
        const catalog::Object& page, const PageTarget& selected)
    {
        const auto& placement = snapshot.placement;
        if (!TargetMatches(placement, selected)) return {};
        if (placement.position == CategoryPosition::First || placement.position == CategoryPosition::Last)
            return placement.anchor.empty() ? std::optional<std::string>{""} : std::nullopt;
        if (placement.position != CategoryPosition::Before && placement.position != CategoryPosition::After) return {};
        auto target = placement;
        target.section = placement.anchor;
        if (const auto* section = FindSection(target, page, selected)) return section->key;
        return {};
    }

    static AuthorLayout RegisteredLayout(const Snapshot& snapshot)
    {
        AuthorLayout layout{snapshot.id, snapshot.title, 0, {}};
        for (const auto& field : snapshot.fields) layout.fields.emplace_back(field.definition.key, std::nullopt);
        return layout;
    }

    static bool LayoutFits(const AuthorLayout& layout, const Snapshot& snapshot)
    {
        if (snapshot.placement.position != CategoryPosition::None && std::any_of(layout.fields.begin(), layout.fields.end(),
            [](const AuthorField& field) { return field.native || !field.reference.empty(); })) return false;
        return !layout.title.empty() && layout.title.size() <= 128 && WholeGroup(layout, snapshot);
    }

    static std::string CategoryKey(const Snapshot& snapshot)
    {
        if (snapshot.placement.position == CategoryPosition::None) return {};
        /* Stock and older authored header keys contain a pipe. This key belongs to neither namespace. */
        std::string key = "hf-authored-category:v1";
        for (const auto* part : {&snapshot.placement.category, &snapshot.placement.id, &snapshot.id.owner, &snapshot.id.group})
        {
            key += ':';
            for (unsigned char byte : *part)
            {
                constexpr char hex[] = "0123456789abcdef";
                key += hex[byte >> 4];
                key += hex[byte & 15];
            }
        }
        return key;
    }

    bool Moves(const std::vector<AuthoredGroup>& groups, const catalog::Row* row) const
    {
        for (const auto& g : groups) for (const auto& r : g.rows) if (r.stock == row) return true;
        return false;
    }

    bool StageStock(Panel& panel, const AuthoredRow& row, const ExistingRule& policy,
        const ExistingGrant& grant, const Value& value)
    {
        if (!row.stock || !row.link || !policy || !grant) return false;
        auto* group = panel.FieldGroup(row.identity.owner, row.identity.group);
        if (!group || !StageExistingRow(*row.link, *group, policy(*row.stock), grant, value)) return false;
        stockDrafts.insert_or_assign(Key(row.identity, row.field), *row.link);
        return true;
    }

    bool CanSend(Panel& panel, const Identity& identity, const Draft& edits,
        const ExistingRule& policy, const ExistingGrant& grant)
    {
        auto* group = panel.FieldGroup(identity.owner, identity.group);
        if (!group || !(group->Read()->id == identity)) return false;
        for (const auto& [field, unused] : edits)
        {
            const auto known = stockDrafts.find(Key(identity, field));
            if (known == stockDrafts.end()) continue;
            const auto& binding = known->second;
            if (!policy || !grant || !CanApplyExistingRow(binding, *group, policy(*binding.native), grant)) return false;
        }
        return true;
    }

    bool Queue(Panel& panel, const std::string& owner, const std::string& name, uint64_t generation,
        const ExistingRule& policy, const ExistingGrant& grant)
    {
        auto* group = panel.FieldGroup(owner, name);
        if (!group || group->Read()->id.generation != generation ||
            !CanSend(panel, group->Read()->id, group->Drafts(), policy, grant)) return false;
        return panel.Queue(owner, name, generation);
    }

    void Prune(Panel& panel)
    {
        for (auto it = stockDrafts.begin(); it != stockDrafts.end();)
        {
            const auto& id = it->second.identity;
            const auto* group = panel.FieldGroup(id.owner, id.group);
            if (!group || !(group->Read()->id == id) || !group->Drafts().count(it->second.claim.field))
                it = stockDrafts.erase(it);
            else ++it;
        }
    }

private:
    struct Located
    {
        const AuthorLayout* layout;
        const catalog::Category* section;
        Group* group;
        std::string categoryAnchor = {};
    };

    static const catalog::Category* FindSection(const Placement& placement, const catalog::Object& page,
        const PageTarget& selected)
    {
        if (!TargetMatches(placement, selected) || placement.section.empty()) return nullptr;
        const catalog::Category* match = nullptr;
        for (const auto& category : page.page)
        {
            if (category.plain) continue;
            const bool fits = category.providerSection.empty() ? Attached(placement, selected, page.id, category.key) :
                placement.section == category.providerSection;
            if (!fits) continue;
            if (match) return nullptr;
            match = &category;
        }
        return match;
    }

    static std::tuple<std::string, std::string, uint64_t, std::string> Key(const Identity& id,
        const std::string& field) { return {id.owner, id.group, id.generation, field}; }

    static bool HasField(const Snapshot& snapshot, const std::string& key)
    {
        return std::any_of(snapshot.fields.begin(), snapshot.fields.end(),
            [&](const Field& field) { return field.definition.key == key; });
    }

    static bool WholeGroup(const AuthorLayout& layout, const Snapshot& snapshot)
    {
        std::set<std::string> keys, references;
        for (const auto& f : layout.fields)
        {
            if (!f.reference.empty())
            {
                if (!f.field.empty() || f.native || !references.insert(f.reference).second) return false;
            }
            else if (!HasField(snapshot, f.field) || !keys.insert(f.field).second) return false;
        }
        return keys.size() == snapshot.fields.size();
    }

    static std::vector<Located> Placed(Panel& panel, const catalog::Object& page, const PageTarget& selected,
        const std::vector<AuthorLayout>& layouts)
    {
        std::vector<Located> out;
        for (const auto& layout : layouts)
        {
            const auto& id = layout.identity;
            auto* group = panel.FieldGroup(id.owner, id.group);
            if (!group || !group->Read() || group->Read()->id.generation != id.generation ||
                !LayoutFits(layout, *group->Read())) continue;
            const auto duplicate = std::count_if(layouts.begin(), layouts.end(), [&](const AuthorLayout& other)
            { return other.identity.SameGroup(id) && other.identity.generation == id.generation; });
            if (duplicate != 1) continue;
            const auto& placement = group->Read()->placement;
            if (placement.position != CategoryPosition::None)
            {
                if (auto anchor = CategoryAnchor(*group->Read(), page, selected))
                    out.push_back({&layout, nullptr, group, std::move(*anchor)});
            }
            else if (!placement.id.empty() && placement.section.empty() && TargetMatches(placement, selected))
                out.push_back({&layout, nullptr, group});
            else if (const auto* section = Section(*group->Read(), page, selected))
                out.push_back({&layout, section, group});
        }
        return out;
    }

    static const catalog::Row* Exact(const catalog::Object& page, const catalog::Category& section,
        const ExistingAddress& key)
    {
        for (const auto& part : section.parts)
            for (const auto* row : part.rows)
                if (row && AddressOf(page, *row) == key) return row;
        return nullptr;
    }

    static size_t NativeReferences(const std::vector<Located>& layouts, const catalog::Category* section, const std::string& key)
    {
        size_t count = 0;
        for (const auto& other : layouts)
        {
            if (other.section != section) continue;
            for (const auto& f : other.layout->fields) count += f.reference == key;
        }
        return count;
    }

    static AuthoredRow FindReference(const catalog::Category& section, const std::string& key)
    {
        AuthoredRow result{};
        for (const auto& part : section.parts) for (const auto* row : part.rows)
        {
            if (!row || row->key != key) continue;
            if (result.stock) return {};
            result.stock = row;
            result.prefix = section.flat ? std::string{} : part.prefix;
        }
        return result;
    }

    static AuthoredRow NativeReference(const Located& p, const catalog::Object& page, const std::string& key,
        const std::vector<Located>& layouts, const ExistingRule& policy)
    {
        /* Contested references keep their original presentation. A successful move has no provider edit link. */
        if (!p.section || !policy || NativeReferences(layouts, p.section, key) != 1) return {};
        auto result = FindReference(*p.section, key);
        if (!result.stock || !ScalarOf(*result.stock) || !SingleOccurrence(page, *p.section, *result.stock) ||
            policy(*result.stock).nativeBlocked) return {};
        return result;
    }

    static std::optional<AuthoredRow> NativeClaim(const Located& p, const catalog::Object& page,
        uint64_t selected, const AuthorField& member, const std::vector<ClaimView>& claims,
        const ExistingRule& policy, const ExistingGrant& grant)
    {
        if (!p.section || !policy || !grant) return {};
        const auto* row = Exact(page, *p.section, *member.native);
        if (!row) return {};
        const auto& id = p.group->Read()->id;
        auto link = ResolveExistingRow(page, *p.section, selected, *row, claims, policy(*row), grant);
        if (!link || !(link->identity == id) || link->claim.field != member.field) return {};
        return AuthoredRow{id, member.field, row, std::move(link), {}};
    }

    static AuthoredGroup Present(const Located& p, const catalog::Object& page, uint64_t selected,
        const std::vector<Located>& admissible, const std::vector<ClaimView>& claims,
        const ExistingRule& policy, const ExistingGrant& grant)
    {
        const auto& id = p.group->Read()->id;
        /* Legacy entity sections already counted the provider's fields; exact-page groups add them here. */
        const int extra = p.group->Read()->placement.id.empty() ? 0 : (int)p.group->Read()->fields.size();
        AuthoredGroup out{id, p.layout->title, p.section ? p.section->key : std::string{}, p.layout->order, extra, {},
            CategoryKey(*p.group->Read()), p.group->Read()->placement.position, p.categoryAnchor};
        for (const auto& member : p.layout->fields)
        {
            if (!member.reference.empty())
            {
                auto row = NativeReference(p, page, member.reference, admissible, policy);
                if (row.stock) out.rows.push_back(std::move(row));
                continue;
            }
            if (!member.native) { out.rows.push_back({id, member.field, nullptr, {}, {}}); continue; }
            --out.fieldCountDelta;
            if (auto row = NativeClaim(p, page, selected, member, claims, policy, grant))
                out.rows.push_back(std::move(*row));
        }
        return out;
    }

    std::map<std::tuple<std::string, std::string, uint64_t, std::string>, ExistingBinding> stockDrafts;
};
}
