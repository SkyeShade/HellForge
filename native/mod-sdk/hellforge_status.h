/* Included by hellforge_mod.h. Custom definition IDs are not the game's HF_STATUS_... values. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define HF_KIND_CUSTOM_STATUS 65u
#define HF_STATUS_BIND_HIT 1u
#define HF_STATUS_BIND_SPLASH 2u
#define HF_STATUS_BIND_AREA 3u /* reserved; not a native field */
#define HF_STATUS_BIND_NATIVE_AREA 4u /* explosion's existing game field */
#define HF_STATUS_BIND_BEAM 5u
#define HF_STATUS_BIND_ARC 6u /* ArcSettings type for an actual accepted arc contact */
#define HF_STATUS_BIND_SPRAY 7u /* full weapon entity resource, not a damage type */
#define HF_STATUS_BIND_READY 1u
#define HF_STATUS_BIND_OVERRIDDEN 2u
#define HF_STATUS_BIND_UNAVAILABLE 4u

#define HF_STATUS_SAVE_INVALID 0u
#define HF_STATUS_SAVE_COMMITTED 1u
#define HF_STATUS_SAVE_CANCELLED 2u
#define HF_STATUS_SAVE_STALE 3u

struct HfMod;
typedef struct HfStatusContact
{
    uint32_t size, kind, slot, recipient;
    uint64_t source, recipient_incarnation;
    float strength;
    uint32_t reserved;
} HfStatusContact;

/* Called on the game thread after native local admission, before creating or refreshing the custom status.
 * Return 1 to accept; any other value refuses. Borrowed contact, synchronous read-only predicate. */
typedef int (*HfStatusEligible)(struct HfMod* mod, const HfStatusContact* contact, void* user);

#define HF_STATUS_RECEIVER_GROUPS 8u
#define HF_STATUS_RECEIVER_DESCRIPTORS 33u

typedef struct HfStatusReceiverDescriptor
{
    uint32_t category; /* the native receiver category, not an HF_STATUS_... ID */
    float damage_multiplier;
} HfStatusReceiverDescriptor;

typedef struct HfStatusReceiverGroup
{
    uint32_t tag, descriptor_count;
    HfStatusReceiverDescriptor descriptors[HF_STATUS_RECEIVER_DESCRIPTORS];
} HfStatusReceiverGroup;

typedef struct HfStatusReceiverProfile
{
    uint32_t size, group_count;
    HfStatusReceiverGroup groups[HF_STATUS_RECEIVER_GROUPS];
} HfStatusReceiverProfile;

/* Request the generic native quarter-second damage recipe from the exact borrowed
 * native receiver contact. First source owns a named instance until it ends. */
#define HF_STATUS_NATIVE_PULSE_FIRST 1u
typedef struct HfStatusNativePulse
{
    uint32_t size, damage_type, group_index, descriptor_index, overlap;
} HfStatusNativePulse;

#define HF_STATUS_AUTHORED_EFFECTS
#define HF_STATUS_END_EXPIRED 1u
#define HF_STATUS_END_TARGET_LOST 2u
#define HF_STATUS_END_OWNER_RETIRED 3u
#define HF_STATUS_END_CANCELLED 4u
#define HF_STATUS_END_WORLD_ENDED 5u

typedef struct HfStatusEffectEnd
{
    uint32_t size, reason, recipient_valid, reserved;
    HfStatusContact contact;
    uint64_t token;
} HfStatusEffectEnd;

/* Optional pair. Pass the base size without callbacks or the full struct with both callbacks or neither.
 * Begin returns 1 with a private token, or refuses without side effects. End cleans up that token.
 * A false recipient_valid allows bookkeeping cleanup only. Never act on a recycled or absent entity. */
typedef int (*HfStatusEffectBegin)(struct HfMod*, const HfStatusContact*, void* user, uint64_t* token);
typedef void (*HfStatusEffectFinish)(struct HfMod*, const HfStatusEffectEnd*, void* user);

typedef struct HfStatusDef
{
    uint32_t size;
    const char* name;       /* short, mod-owned identity; never a native status ID */
    const char* title;
    float duration;
    HfStatusEligible eligible; /* required; never falls back to a built-in status or immunity rule */
    void* user;
    HfStatusEffectBegin begin;
    HfStatusEffectFinish end;
} HfStatusDef;
#define HF_STATUS_DEF_BASE_SIZE offsetof(HfStatusDef, begin)

#define HF_NATIVE_FIELD_AUTHORING 1

/* A sphere authored for a copied explosion. Use zero for both members of an empty stock slot. */
typedef struct HfNativeStatusSlot
{
    uint32_t id, strength;
} HfNativeStatusSlot;

typedef struct HfNativeStatusField
{
    uint32_t size;
    float radius, seconds;
    HfNativeStatusSlot stock[4];
    uint32_t reserved[2]; /* Always zero. */
} HfNativeStatusField;


typedef struct HfStatusBindingTarget
{
    uint32_t size, kind;
    uint64_t source;        /* installed delivery type, or full weapon entity resource for spray */
    uint32_t slot, reserved;
} HfStatusBindingTarget;

typedef struct HfStatusBindingValue
{
    uint32_t size, flags;
    float current_strength, base_strength;
    char current[192], base[192]; /* effective and author-qualified names; empty means none */
    char unavailable[192]; /* missing retained user choice; not an effective status */
    uint64_t source_generation; /* runtime only; zero when exact stage/apply identity is not available */
} HfStatusBindingValue;
#define HF_STATUS_BIND_BASE_SIZE offsetof(HfStatusBindingValue, source_generation)

typedef struct HfCustomStatusValue
{
    uint32_t size;
    float remaining, strength;
} HfCustomStatusValue;

/* One effective choice per pinned mixed-contact slot, including native lingering areas. */
#define HF_STATUS_SLOT_INHERIT 0u
#define HF_STATUS_SLOT_EMPTY 1u
#define HF_STATUS_SLOT_STOCK 2u
#define HF_STATUS_SLOT_CUSTOM 3u
#define HF_STATUS_SLOT_REPLAY 1u

typedef struct HfStatusSlotChoice
{
    uint32_t size, kind, stock_id, reserved;
    float strength;
    char name[192];
} HfStatusSlotChoice;

typedef struct HfStatusSlotValue
{
    uint32_t size, flags;
    uint64_t source_generation;
    HfStatusSlotChoice current, base;
} HfStatusSlotValue;
