#include "hellforge_mod.h"
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include "../custom_status_binding.h"

static bool Check(bool safe, const char* reason)
{
    if (!safe) std::fprintf(stderr, "%s\n", reason);
    return safe;
}

static int Fixture()
{
    using namespace customstatus;
    HfApi api{};
    api.size = sizeof api;
    static bool shortReply;
    api.get_status_binding = [](HfMod*, const HfStatusBindingTarget* target, HfStatusBindingValue* out) {
        if (target->size != sizeof *target || out->size != sizeof *out || target->slot > 3) return 0;
        if (target->source != 19 || target->slot == 2) return 1;
        out->flags = HF_STATUS_BIND_READY;
        if (shortReply) out->size = HF_STATUS_BIND_BASE_SIZE;
        else out->source_generation = 23;
        if (target->kind == HF_STATUS_BIND_NATIVE_AREA)
        {
            out->flags |= HF_STATUS_BIND_OVERRIDDEN;
            std::strcpy(out->base, "mod.beta:guard");
            out->base_strength = 10;
        }
        return 1;
    };
    static int writes;
    static uint32_t writtenKind, writtenSlot;
    static uint64_t writtenSource;
    static std::string writtenName;
    api.set_status_binding = [](HfMod*, const HfStatusBindingTarget*, const char*, float, uint32_t) { return 0; };
    api.prepare_status_binding = [](HfMod*, const HfStatusBindingTarget* target, const char* name, float strength,
        uint64_t generation, uint32_t definition) -> uint64_t {
        if (target->reserved != 0 || target->size != sizeof *target || generation != 23 ||
            (name && *name ? strength != 10 || definition != 11 : definition != 0)) return 0;
        writes++;
        writtenKind = target->kind;
        writtenSlot = target->slot;
        writtenSource = target->source;
        writtenName = name ? name : "(reset)";
        return 17;
    };
    api.finish_status_binding = [](HfMod*, uint64_t receipt, int prepared) -> uint32_t {
        if (receipt != 17) return HF_STATUS_SAVE_INVALID;
        return prepared ? HF_STATUS_SAVE_COMMITTED : HF_STATUS_SAVE_CANCELLED;
    };
    // Weapon delivery routes use the typed one-choice receipt. The native area fallback above is intentionally not
    // updated to the weapon ABI: it still represents a named status on its own admitted area slot.
    static HfStatusSlotChoice writtenChoice;
    static int slotWrites;
    api.get_status_slot = [](HfMod*, const HfStatusBindingTarget* target, HfStatusSlotValue* out) {
        if (target->size != sizeof *target || out->size != sizeof *out || target->slot > 3) return 0;
        if (target->source != 19 || target->slot == 2) return 1;
        if (target->kind != HF_STATUS_BIND_HIT && target->kind != HF_STATUS_BIND_SPLASH) return 0;
        out->flags = HF_STATUS_BIND_READY | HF_STATUS_BIND_OVERRIDDEN;
        out->source_generation = 23;
        out->base = {sizeof(HfStatusSlotChoice), HF_STATUS_SLOT_STOCK, 8, 0, 4, {}};
        out->current = {sizeof(HfStatusSlotChoice), HF_STATUS_SLOT_CUSTOM, 0, 0, 10, {}};
        if (target->kind == HF_STATUS_BIND_HIT)
            std::strcpy(out->current.name, "mod.alpha:guard");
        else
        {
            out->flags |= HF_STATUS_BIND_UNAVAILABLE;
            std::strcpy(out->current.name, "mod.missing:guard");
        }
        if (shortReply) out->size--;
        return 1;
    };
    api.prepare_status_slot = [](HfMod*, const HfStatusBindingTarget* target, const HfStatusSlotChoice* choice,
        uint64_t generation, uint32_t definition, uint32_t options) -> uint64_t {
        if (target->reserved || target->size != sizeof *target || choice->reserved || choice->size != sizeof *choice ||
            generation != 23 || (target->kind != HF_STATUS_BIND_HIT && target->kind != HF_STATUS_BIND_SPLASH) ||
            options || definition != (choice->kind == HF_STATUS_SLOT_CUSTOM ? 11u : 0u)) return 0;
        slotWrites++;
        writtenKind = target->kind;
        writtenSlot = target->slot;
        writtenSource = target->source;
        writtenChoice = *choice;
        return 17;
    };
    auto* mod = reinterpret_cast<HfMod*>(&api);
    const uint32_t full = api.size;
    api.size = offsetof(HfApi, get_status_binding);
    bool ok = Check(!ReadBinding(&api, mod, Delivery::Hit, 19, 0), "Old SDK prefix does not enter appended ABI");
    api.size = full;
    ok &= Check(!ReadBinding(&api, mod, Delivery::Hit, 19, 2) && !ReadBinding(&api, mod, Delivery::Hit, 20, 0),
        "A read without READY never becomes an editable route");
    auto hit = ReadBinding(&api, mod, Delivery::Hit, 19, 0);
    auto blast = ReadBinding(&api, mod, Delivery::Splash, 19, 0);
    auto nativeArea = ReadBinding(&api, mod, Delivery::NativeArea, 19, 0);
    ok &= Check(!ReadBinding(&api, mod, Delivery::Area, 19, 0), "A reserved area choice cannot become editable");
    ok &= Check(hit && hit->currentSlot && hit->currentSlot->choice == SlotChoice::Custom &&
        hit->current == "mod.alpha:guard" && hit->currentStrength == 10 &&
        hit->baseSlot && hit->baseSlot->choice == SlotChoice::Stock && hit->baseSlot->stock == 8,
        "The direct route exposes one named current effect and its strength, separate from the stock default");
    ok &= Check(blast && blast->currentSlot && blast->currentSlot->choice == SlotChoice::Custom &&
        blast->currentSlot->stock == 0 && blast->current.empty() && blast->unavailable == "mod.missing:guard",
        "A missing splash choice is not an active status or a numeric alias");
    ok &= Check(nativeArea && nativeArea->current.empty() && nativeArea->overridden && nativeArea->base == "mod.beta:guard",
        "The area keeps its own author default and explicit override state");
    auto valid = Override{"mod.beta:guard", 10};
    auto custom = Override{"mod.beta:guard", 10, SlotChoice::Custom};
    auto stock = Override{{}, 6, SlotChoice::Stock, 9};
    auto empty = Override{{}, 0, SlotChoice::Empty};
    const EditStamp stamp{19, 23, 11};
    const EditStamp clear{19, 23, 0};
    api.size = offsetof(HfApi, finish_status_binding);
    ok &= Check(!PrepareBinding(&api, mod, Delivery::NativeArea, 0, stamp, &valid) && writes == 0,
        "A partial pending receipt ABI cannot prepare a real change");
    api.size = full;
    ok &= Check(FinishBinding(&api, mod, 17, true) == FinishResult::Committed &&
        FinishBinding(&api, mod, 17, false) == FinishResult::Cancelled &&
        FinishBinding(&api, mod, 19, true) == FinishResult::Invalid,
        "Receipt finish codes distinguish committed, cancelled and invalid");
    ok &= Check(!PrepareBinding(&api, mod, Delivery::NativeArea, 2, stamp, &valid) && writes == 0,
        "Never send updates for an unavailable slot");
    ok &= Check(PrepareBinding(&api, mod, Delivery::Splash, 1, stamp, &custom) &&
        writes == 0 && slotWrites == 1 && writtenKind == HF_STATUS_BIND_SPLASH && writtenSlot == 1 &&
        writtenSource == 19 && writtenChoice.kind == HF_STATUS_SLOT_CUSTOM && writtenChoice.stock_id == 0 &&
        writtenChoice.strength == 10 && std::strcmp(writtenChoice.name, "mod.beta:guard") == 0,
        "Apply passes the resolved explosion, ordered slot and qualified effect to the typed SDK, not the named fallback ABI");
    ok &= Check(PrepareBinding(&api, mod, Delivery::Hit, 0, clear, &stock) &&
        writtenChoice.kind == HF_STATUS_SLOT_STOCK && writtenChoice.stock_id == 9 &&
        writtenChoice.strength == 6 && !writtenChoice.name[0], "Stock sends one numeric choice and no custom name");
    ok &= Check(PrepareBinding(&api, mod, Delivery::Hit, 0, clear, &empty) &&
        writtenChoice.kind == HF_STATUS_SLOT_EMPTY && !writtenChoice.stock_id && !writtenChoice.name[0],
        "Empty sends an explicit no-effect choice");
    ok &= Check(PrepareBinding(&api, mod, Delivery::Hit, 0, clear, nullptr) &&
        writtenChoice.kind == HF_STATUS_SLOT_INHERIT && !writtenChoice.stock_id && !writtenChoice.name[0],
        "Restore is distinct from Empty");
    shortReply = true;
    ok &= Check(!ReadBinding(&api, mod, Delivery::NativeArea, 19, 0) &&
        !PrepareBinding(&api, mod, Delivery::NativeArea, 0, stamp, &valid) && writes == 0,
        "An incomplete named receipt cannot authorize an area write");
    ok &= Check(!ReadBinding(&api, mod, Delivery::Splash, 19, 0) &&
        !PrepareBinding(&api, mod, Delivery::Splash, 0, stamp, &custom) && slotWrites == 4,
        "An incomplete typed receipt cannot authorize a weapon slot write");
    shortReply = false;
    auto disable = Override{"", 0};
    ok &= Check(PrepareBinding(&api, mod, Delivery::NativeArea, 0, clear, &disable) &&
        writes == 1 && writtenKind == HF_STATUS_BIND_NATIVE_AREA && writtenName.empty(), "Declining custom does not reset to author");
    ok &= Check(PrepareBinding(&api, mod, Delivery::NativeArea, 0, clear, nullptr) && writes == 2 &&
        writtenName == "(reset)", "Restore asks the SDK to remove the user area layer");
    return ok ? 0 : 1;
}

int main() { return Fixture(); }
