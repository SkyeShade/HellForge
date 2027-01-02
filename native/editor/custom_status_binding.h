#pragma once
#include "custom_status_choices.h"
#include "custom_status_settings.h"
#include "custom_status_transaction.h"
#include "hellforge_mod.h"
#include <cmath>
#include <cstring>
#include <optional>

namespace customstatus
{
struct Binding
{
    std::string current, base, unavailable;
    float currentStrength, baseStrength;
    bool overridden;
    uint64_t sourceGeneration;
    std::optional<Override> currentSlot{}, baseSlot{};
};

inline uint32_t BindingKind(Delivery route)
{
    switch (route)
    {
    case Delivery::Hit: return HF_STATUS_BIND_HIT;
    case Delivery::Splash: return HF_STATUS_BIND_SPLASH;
    case Delivery::Area: return 0;
    case Delivery::NativeArea: return HF_STATUS_BIND_NATIVE_AREA;
    case Delivery::Beam: return HF_STATUS_BIND_BEAM;
    case Delivery::Arc: return HF_STATUS_BIND_ARC;
    case Delivery::Spray: return HF_STATUS_BIND_SPRAY;
    }
    return 0;
}

inline bool BindingApi(const HfApi* api)
{
    return api && api->size >= offsetof(HfApi, get_status_binding) + sizeof api->get_status_binding &&
        api->get_status_binding && api->set_status_binding;
}

inline bool PreparedBindingApi(const HfApi* api)
{
    return BindingApi(api) && api->size >= offsetof(HfApi, finish_status_binding) + sizeof api->finish_status_binding &&
        api->prepare_status_binding && api->finish_status_binding;
}

inline HfStatusBindingTarget BindingTarget(Delivery route, uint64_t source, uint32_t slot)
{
    return {sizeof(HfStatusBindingTarget), BindingKind(route), source, slot, 0};
}

template<std::size_t N>
bool BindingName(const char (&text)[N], std::string& output)
{
    const auto* end = static_cast<const char*>(std::memchr(text, 0, N));
    if (!end) return false;
    output.assign(text, end);
    return output.empty() || QualifiedSeparator(output) != std::string::npos;
}

inline bool BindingStrength(const std::string& name, float strength)
{
    return name.empty() ? strength == 0 : std::isfinite(strength) && strength > 0 && strength <= 1000;
}

inline std::optional<Binding> ReadNamedBinding(const HfApi* api, HfMod* mod, Delivery route, uint64_t source, uint32_t slot)
{
    const HfStatusBindingTarget target = BindingTarget(route, source, slot);
    const bool validSource = source && (route == Delivery::Spray || source <= UINT32_MAX);
    if (!BindingApi(api) || !mod || !target.kind || !validSource || slot > 3) return {};
    HfStatusBindingValue value{};
    value.size = sizeof value;
    if (!api->get_status_binding(mod, &target, &value) || value.size != sizeof value ||
        !(value.flags & HF_STATUS_BIND_READY) || !value.source_generation) return {};
    Binding result{{}, {}, {}, value.current_strength, value.base_strength,
        (value.flags & HF_STATUS_BIND_OVERRIDDEN) != 0, value.source_generation};
    if (!BindingName(value.current, result.current) || !BindingName(value.base, result.base) ||
        !BindingStrength(result.current, result.currentStrength) || !BindingStrength(result.base, result.baseStrength)) return {};
    if (value.flags & HF_STATUS_BIND_UNAVAILABLE)
    {
        if (!result.overridden || !result.current.empty() || !BindingName(value.unavailable, result.unavailable) ||
            result.unavailable.empty()) return {};
    }
    return result;
}

inline bool SlotBindingApi(const HfApi* api)
{
    return PreparedBindingApi(api) && api->size >= offsetof(HfApi, prepare_status_slot) + sizeof api->prepare_status_slot &&
        api->get_status_slot && api->prepare_status_slot;
}

inline bool SlotValueValid(const Override& value)
{
    if (value.choice == SlotChoice::Stock)
        return value.name.empty() && value.stock && std::isfinite(value.strength);
    if (value.stock) return false;
    if (value.choice == SlotChoice::Inherit || value.choice == SlotChoice::Empty)
        return value.name.empty() && value.strength == 0;
    return value.choice == SlotChoice::Custom && QualifiedSeparator(value.name) != std::string::npos &&
        BindingStrength(value.name, value.strength);
}

inline uint32_t NativeSlotKind(SlotChoice choice)
{
    switch (choice)
    {
    case SlotChoice::Inherit: return HF_STATUS_SLOT_INHERIT;
    case SlotChoice::Empty: return HF_STATUS_SLOT_EMPTY;
    case SlotChoice::Stock: return HF_STATUS_SLOT_STOCK;
    case SlotChoice::Custom: return HF_STATUS_SLOT_CUSTOM;
    default: return UINT32_MAX;
    }
}

inline std::optional<Override> DecodeSlot(const HfStatusSlotChoice& value)
{
    Override result{{}, value.strength, SlotChoice::Legacy, value.stock_id};
    if (value.size != sizeof value || value.reserved || !BindingName(value.name, result.name)) return {};
    for (auto choice : {SlotChoice::Inherit, SlotChoice::Empty, SlotChoice::Stock, SlotChoice::Custom})
        if (NativeSlotKind(choice) == value.kind) result.choice = choice;
    return SlotValueValid(result) ? std::optional<Override>(std::move(result)) : std::nullopt;
}

inline std::optional<Binding> ReadSlotBinding(const HfApi* api, HfMod* mod, Delivery route, uint64_t source, uint32_t slot)
{
    const auto target = BindingTarget(route, source, slot);
    if (!SlotBindingApi(api) || !mod || !target.kind || !source || slot > 3 || (route != Delivery::Spray && source > UINT32_MAX)) return {};
    HfStatusSlotValue value{};
    value.size = sizeof value;
    if (!api->get_status_slot(mod, &target, &value) || value.size != sizeof value ||
        !(value.flags & HF_STATUS_BIND_READY) || !value.source_generation) return {};
    auto current = DecodeSlot(value.current), base = DecodeSlot(value.base);
    if (!current || !base) return {};
    const bool unavailable = (value.flags & HF_STATUS_BIND_UNAVAILABLE) != 0;
    if (unavailable && current->choice != SlotChoice::Custom) return {};
    return Binding{unavailable ? std::string{} : current->name, base->name, unavailable ? current->name : std::string{},
        current->strength, base->strength, (value.flags & HF_STATUS_BIND_OVERRIDDEN) != 0,
        value.source_generation, std::move(current), std::move(base)};
}

inline std::optional<Binding> ReadBinding(const HfApi* api, HfMod* mod, Delivery route, uint64_t source, uint32_t slot)
{
    if (MixedSlots(route))
    {
        auto binding=ReadSlotBinding(api,mod,route,source,slot);
        if (binding || route!=Delivery::NativeArea) return binding;
    }
    return ReadNamedBinding(api,mod,route,source,slot);
}

inline uint64_t PrepareSlotBinding(const HfApi* api, HfMod* mod, Delivery route, uint32_t slot, EditStamp stamp,
    const Override& value, bool replay)
{
    if (!SlotBindingApi(api) || !stamp.generation || !SlotValueValid(value) || value.name.size() >= sizeof(HfStatusSlotChoice{}.name)) return 0;
    if (value.choice == SlotChoice::Custom ? !stamp.definition && !replay : stamp.definition != 0) return 0;
    HfStatusSlotChoice choice{sizeof choice, NativeSlotKind(value.choice), value.stock, 0, value.strength, {}};
    if (!value.name.empty()) std::memcpy(choice.name, value.name.data(), value.name.size());
    const auto target = BindingTarget(route, stamp.source, slot);
    return api->prepare_status_slot(mod, &target, &choice, stamp.generation, stamp.definition, replay ? HF_STATUS_SLOT_REPLAY : 0);
}

inline uint64_t PrepareNamedBinding(const HfApi* api,HfMod* mod,const HfStatusBindingTarget& target,EditStamp stamp,const Override* value)
{
    if (value && value->choice!=SlotChoice::Legacy) return 0;
    if ((value && !value->name.empty())!=(stamp.definition!=0)) return 0;
    if (value && ((!value->name.empty() && QualifiedSeparator(value->name)==std::string::npos) ||
        !BindingStrength(value->name,value->strength))) return 0;
    return api->prepare_status_binding(mod,&target,value ? value->name.c_str() : nullptr,value ? value->strength : 0,
        stamp.generation,stamp.definition);
}

inline uint64_t PrepareBinding(const HfApi* api,HfMod* mod,Delivery route,uint32_t slot,EditStamp stamp,const Override* value,bool replay=false)
{
    if (!PreparedBindingApi(api) || !stamp.generation) return 0;
    const auto state=ReadBinding(api,mod,route,stamp.source,slot);
    if (!state || state->sourceGeneration!=stamp.generation) return 0;
    /* Old field settings remain named-only; clearing one must not clear the underlying stock slot. */
    const bool legacyField=route==Delivery::NativeArea && value && value->choice==SlotChoice::Legacy;
    if (state->currentSlot && !legacyField)
        return PrepareSlotBinding(api,mod,route,slot,stamp,value ? *value : Override{{},0,SlotChoice::Inherit},replay);
    return PrepareNamedBinding(api,mod,BindingTarget(route,stamp.source,slot),stamp,value);
}

inline FinishResult FinishBinding(const HfApi* api, HfMod* mod, uint64_t token, bool prepared)
{
    if (!PreparedBindingApi(api) || !mod || !token) return FinishResult::Invalid;
    switch (api->finish_status_binding(mod, token, prepared ? 1 : 0))
    {
    case HF_STATUS_SAVE_COMMITTED: return FinishResult::Committed;
    case HF_STATUS_SAVE_CANCELLED: return FinishResult::Cancelled;
    case HF_STATUS_SAVE_STALE: return FinishResult::Stale;
    default: return FinishResult::Invalid;
    }
}

}
