/* The native row (and its stock entry) is not copied or claimed by a provider. */
#pragma once
#include "catalog.h"
#include "provider_values.h"
#include "hellforge_mod.h"
#include <algorithm>
#include <climits>
#include <limits>

namespace editorapp::provider
{
struct ExistingAddress
{
    std::string page, category, target, key;
    bool operator==(const ExistingAddress& b) const
    { return page == b.page && category == b.category && target == b.target && key == b.key; }
};

struct ExistingClaim
{
    ExistingAddress address;
    Identity identity;
    std::string field;
};

struct ClaimView { ExistingClaim claim; Group* provider = nullptr; };
struct ExistingBinding
{
    const catalog::Row* native;
    Identity identity;
    ExistingClaim claim;
};

struct ExistingPolicy
{
    bool explicitOptIn = false, hostLocked = false, nativeBlocked = false, hasStockDraftOrSaved = false;
    bool hasNativeDefault = false;
    double nativeDefault = 0;

    bool Permits() const { return explicitOptIn && !hostLocked && !nativeBlocked && !hasStockDraftOrSaved; }
};

inline ExistingAddress AddressOf(const catalog::Object& page, const catalog::Row& native)
{
    return {page.id, native.category, native.target, native.key};
}

/* Keep native picker, linked status, mount and sentinel semantics native.
 * This attachment is for supported native scalar controls only. */
inline std::optional<Type> ScalarOf(const catalog::Row& row)
{
    if ((!row.Live() && !row.Stat()) || (!row.pick.empty() || !row.choice.empty() || !row.options.empty()) ||
        row.slot || !row.slots.empty() || !row.fires.empty() || !row.mountSlot.empty() || row.code || row.unlimited)
        return {};
    if (row.toggle) return Type::Bool;
    if (row.type == HF_TYPE_I32) return Type::Signed;
    if (row.type == HF_TYPE_U8 || row.type == HF_TYPE_U32) return Type::Unsigned;
    if (row.type == HF_TYPE_F32) return Type::Real;
    return {};
}

inline bool SingleOccurrence(const catalog::Object& page, const catalog::Category& section,
                              const catalog::Row& native)
{
    if (native.object != &page || page.id.empty() || native.category.empty() ||
        native.target.empty() || native.key.empty()) return false;
    const ExistingAddress key = AddressOf(page, native);
    unsigned occurrences = 0;
    for (const auto* row : page.rows)
        if (row && AddressOf(page, *row) == key && ++occurrences > 1) return false;
    unsigned selected = 0;
    for (const auto& part : section.parts)
        for (const auto* row : part.rows) selected += row == &native;
    return occurrences == 1 && selected == 1;
}

template<class VerifyGrant>
inline std::optional<ExistingBinding> ResolveExistingRow(const catalog::Object& page,
    const catalog::Category& section, uint64_t selected, const catalog::Row& native,
    const std::vector<ClaimView>& claims, const ExistingPolicy& policy, VerifyGrant&& trusted)
{
    const auto type = ScalarOf(native);
    if (!type || !policy.Permits() || !SingleOccurrence(page, section, native)) return {};
    const auto address = AddressOf(page, native);
    std::optional<ExistingBinding> result;
    for (const auto& entry : claims)
    {
        const auto& claim = entry.claim;
        const auto* group = entry.provider;
        const auto* snapshot = group ? group->Read() : nullptr;
        if (!snapshot || !(address == claim.address) || !(snapshot->id == claim.identity) ||
            !Attached(snapshot->placement, selected, page.id, section.key) || !trusted(claim)) continue;
        const auto* field = group->Get(claim.field);
        if (!field || !field->editable || field->definition.type != *type) continue;
        if (result) return {}; /* ambiguous even if both claim the same value */
        result = ExistingBinding{&native, snapshot->id, claim};
    }
    return result;
}

inline bool ScalarNumber(const catalog::Row& native, const Field& field, const Value& value, double& number)
{
    if (!Accepts(field.definition, value, false) || ScalarOf(native) != field.definition.type) return false;
    switch (field.definition.type)
    {
        case Type::Bool: number = std::get<bool>(value) ? 1 : 0; return true;
        case Type::Signed:
        {
            const auto x = std::get<int64_t>(value);
            if (x < INT32_MIN || x > INT32_MAX) return false;
            number = double(x);
            return true;
        }
        case Type::Unsigned:
        {
            const auto x = std::get<uint64_t>(value);
            if (x > (native.type == HF_TYPE_U8 ? UINT8_MAX : UINT32_MAX)) return false;
            number = double(x);
            return true;
        }
        case Type::Real:
            number = std::get<double>(value);
            return std::fabs(number) <= std::numeric_limits<float>::max();
        default:
            return false;
    }
}

template<class T>
inline bool Between(const Definition& field, T offered)
{
    const auto* min = field.min ? std::get_if<T>(&*field.min) : nullptr;
    const auto* max = field.max ? std::get_if<T>(&*field.max) : nullptr;
    return (!field.min || (min && *min <= offered)) && (!field.max || (max && *max >= offered));
}

inline bool ProviderBounds(const Definition& field, const Value& value)
{
    if (const auto* v = std::get_if<int64_t>(&value)) return Between(field, *v);
    if (const auto* v = std::get_if<uint64_t>(&value)) return Between(field, *v);
    if (const auto* v = std::get_if<double>(&value)) return Between(field, *v);
    return true;
}

template<class VerifyGrant>
inline bool ValidateExistingValue(const ExistingBinding& binding, const Group& group,
                                  const ExistingPolicy& policy, VerifyGrant&& trusted, const Value& value)
{
    if (!binding.native || !policy.Permits() || !trusted(binding.claim) ||
        !group.Read() || !(group.Read()->id == binding.identity)) return false;
    const auto* field = group.Get(binding.claim.field);
    double number;
    if (!field || !field->editable || !ScalarNumber(*binding.native, *field, value, number)) return false;
    const auto range = binding.native->RangeWith(policy.hasNativeDefault, policy.nativeDefault);
    return (!range.hasMin || number >= range.min) && (!range.hasMax || number <= range.max) &&
        ProviderBounds(field->definition, value);
}

template<class VerifyGrant>
inline bool StageExistingRow(const ExistingBinding& binding, Group& group,
                             const ExistingPolicy& policy, VerifyGrant&& trusted, const Value& value)
{
    /* Take a fresh binding from the current page before routing input. */
    return ValidateExistingValue(binding, group, policy, trusted, value) && group.Stage(binding.claim.field, value);
}

template<class VerifyGrant>
inline bool CanApplyExistingRow(const ExistingBinding& binding, const Group& group,
                                const ExistingPolicy& policy, VerifyGrant&& trusted)
{
    const auto it = group.Drafts().find(binding.claim.field);
    return it != group.Drafts().end() && ValidateExistingValue(binding, group, policy, trusted, it->second);
}
}
