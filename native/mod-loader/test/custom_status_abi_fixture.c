#include <stddef.h>
#include "../../mod-sdk/hellforge_mod.h"

#ifndef HF_KIND_CUSTOM_STATUS
#error "RED: no versioned custom status API declarations"
#endif

_Static_assert(HF_KIND_CUSTOM_STATUS == 65u, "shared catalogue kind");
_Static_assert(HF_STATUS_BIND_HIT == 1u && HF_STATUS_BIND_SPLASH == 2u && HF_STATUS_BIND_AREA == 3u, "shared binding kinds");
_Static_assert(offsetof(HfApi, register_status) == offsetof(HfApi, set_item_pick) + sizeof(((HfApi*)0)->set_item_pick), "legacy table unchanged");
_Static_assert(offsetof(HfApi, prepare_status_binding) == offsetof(HfApi, custom_status_active) + sizeof(void*),
    "reversible named choice follows active readback");
_Static_assert(offsetof(HfApi, finish_status_binding) == offsetof(HfApi, prepare_status_binding) + sizeof(void*), "settlement layout");
_Static_assert(sizeof(HfCustomStatusValue) == 12, "active readback layout");
_Static_assert(offsetof(HfStatusBindingTarget, source) == 8 && sizeof(HfStatusBindingTarget) == 24, "target layout");
_Static_assert(offsetof(HfStatusBindingValue, current) == 16 && offsetof(HfStatusBindingValue, base) == 208, "readback layout");
_Static_assert(offsetof(HfStatusBindingValue, unavailable) == 400 && HF_STATUS_BIND_BASE_SIZE == 592 && sizeof(HfStatusBindingValue) == 600, "bounded names in readback");

_Static_assert(offsetof(HfStatusContact, source) == 16 && sizeof(HfStatusContact) == 40, "contact layout");
_Static_assert(offsetof(HfStatusDef, eligible) == 32 && HF_STATUS_DEF_BASE_SIZE == 48, "authored eligibility prefix");
_Static_assert(offsetof(HfStatusDef, end) == 56 && sizeof(HfStatusDef) == 64, "optional author effects ABI tail");
_Static_assert(offsetof(HfStatusEffectEnd, contact) == 16 && offsetof(HfStatusEffectEnd, token) == 56 && sizeof(HfStatusEffectEnd) == 64,
    "author effect end event layout");

_Static_assert(offsetof(HfApi, add_native_field_explosion) == offsetof(HfApi, prepare_status_slot) + sizeof(void*), "native field follows the editable slot API");
_Static_assert(offsetof(HfNativeStatusField, stock) == 12 &&
    offsetof(HfNativeStatusField, reserved) == 44, "legacy native recipe prefix unchanged");
_Static_assert(sizeof(HfNativeStatusField) == 52, "native recipe layout preserved");
_Static_assert(offsetof(HfApi, status_receiver_profile) == offsetof(HfApi, add_native_field_explosion) + sizeof(void*),
    "the borrowed snapshot follows the native field API");
_Static_assert(sizeof(HfStatusReceiverDescriptor) == 8 && sizeof(HfStatusReceiverProfile) == 2184,
    "typed receiver profile snapshot ABI");
_Static_assert(offsetof(HfApi,select_native_status_pulse)==offsetof(HfApi,status_receiver_profile)+sizeof(void*) &&
    sizeof(HfStatusNativePulse)==20,"additive native pulse recipe ABI");

#ifndef HF_STATUS_SLOT_CUSTOM
#error "RED: missing mutually exclusive status slot ABI"
#endif
_Static_assert(sizeof(HfStatusSlotChoice) == 212, "versioned, bounded choice ABI");
_Static_assert(sizeof(HfStatusSlotValue) == 440, "versioned slot readback ABI");
_Static_assert(offsetof(HfApi, get_status_slot) == offsetof(HfApi, finish_status_binding) + sizeof(void*), "append-only loader ABI");
_Static_assert(offsetof(HfProjectileSettings, projectile_unit)==128 && offsetof(HfProjectileSettings, flight_flags)==240,
    "ordinary carrier authoring fields preserve the projectile layout");
_Static_assert(offsetof(HfExplosionSettings, shrapnel_projectile)==84,
    "child projectile authoring preserves the explosion layout");
