// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "custom_status_core.h"

#define HF_NATIVE_VOLUME_RECEIPTS
#define HFNV_DOMAIN UINT32_C(0x40000000)
#define HFNV_RECEIVER_KIND UINT32_MAX
#define HFNV_STOCK_FIELD 1
#define HFNV_ZERO_ONLY_FIELD 2

typedef struct HfnvField
{
    HfsFieldKey key;
    uint64_t generation;
    uint32_t serial, source;
    int zeroOnly;
} HfnvField;

typedef struct HfnvFrame
{
    HfnvField fields[HFS_AREAS];
    uint64_t world, ticket;
    unsigned count;
    int joined;
    unsigned zeroCount;
    uint32_t zeroSerials[HFS_AREAS];
} HfnvFrame;

typedef struct HfnvContact
{
    uint16_t index, zeroDepth;
    float weight;
} HfnvContact;

typedef struct HfnvQuery
{
    uintptr_t output;
    uint64_t ticket;
    HfsTarget target;
    unsigned count;
    int failed;
    HfnvContact contacts[HFS_AREAS];
} HfnvQuery;

/* Both native masks and all four status IDs must be empty. Never add a stock ID. */
static inline int HfnvZeroField(const uint64_t* mask, const uint32_t* slots)
{
    return !mask[0] && !mask[1] && !slots[0] && !slots[2] && !slots[4] && !slots[6];
}

static inline int HfnvZeroKnown(const HfnvFrame* frame, uint32_t serial)
{
    unsigned lo = 0, hi = frame->zeroCount;
    while (lo < hi)
    {
        const unsigned at = lo + (hi - lo) / 2;
        const uint32_t candidate = frame->zeroSerials[at];
        if (candidate == serial) return 1;
        if (candidate < serial) lo = at + 1;
        else hi = at;
    }
    return 0;
}

static inline int HfnvOwned(HfsFieldKey key)
{
    return key.field >= HFNV_DOMAIN && key.field - HFNV_DOMAIN < HFS_AREAS;
}

static inline int HfnvSameField(HfsFieldKey a, HfsFieldKey b)
{
    return a.field == b.field && a.world == b.world && a.incarnation == b.incarnation;
}

typedef struct HfnvReceiverEntry { uint32_t entity, index; } HfnvReceiverEntry;
typedef struct HfnvReceivers
{
    uintptr_t records;
    uint32_t count, emptyKey;
    const HfnvReceiverEntry* map;
    uint32_t capacity;
    const uint32_t* byIndex;
} HfnvReceivers;

/* The receiver queues its embedded output at +0xB30 in a 0xDD8 record. Verify the
 * entity-to-index entry too: a recycled array slot is not an entity identity. */
static inline uint32_t HfnvOutputEntity(const HfnvReceivers* r, uintptr_t output)
{
    if (!r || !r->records || !r->map || !r->count || r->count > 384u ||
        !r->capacity || r->capacity > 4096 || r->capacity < r->count || output < r->records) return 0;
    uintptr_t offset = output - r->records;
    if (offset < 0xb30u || (offset - 0xb30u) % 0xdd8u) return 0;
    const uintptr_t index = (offset - 0xb30u) / 0xdd8u;
    if (index >= r->count) return 0;
    if (r->byIndex) return r->byIndex[index] == UINT32_MAX ? 0 : r->byIndex[index];
    uint32_t result = 0;
    for (unsigned i = 0; i < r->capacity; ++i)
    {
        const HfnvReceiverEntry e = r->map[i];
        if (e.index != index || e.entity == r->emptyKey) continue;
        if (!e.entity || e.entity == UINT32_MAX || result) return 0;
        result = e.entity;
    }
    return result;
}

/* The game gives every receiver query its own output object. Share the read-only field snapshot,
 * not query buffers, between parallel workers. A zero native serial is valid. */
static inline int HfnvOpen(const HfnvFrame* frame, HfnvQuery* q, uintptr_t output, const HfnvReceivers* receivers, HfsTarget target)
{
    if (!frame || frame->joined || !frame->ticket || !frame->world || frame->count > HFS_AREAS || !q || q->ticket ||
        HfnvOutputEntity(receivers, output) != target.entity || !output || !target.entity || target.entity == UINT32_MAX || !target.incarnation) return 0;
    q->count = 0;
    q->failed = 0;
    q->ticket = frame->ticket;
    q->target = target;
    q->output = output;
    return 1;
}

/* Called once the native worker accepts this field, before its four status slots are accumulated.
 * The native worker has already applied its geometry. This code never invents an occupant. */
static inline int HfnvAlreadyAccepted(HfnvQuery* q, HfnvContact contact)
{
    for (unsigned i = 0; i < q->count; ++i)
    {
        const HfnvContact* old = &q->contacts[i];
        if (old->index != contact.index) continue;
        if (old->weight != contact.weight || old->zeroDepth != contact.zeroDepth) q->failed = 1;
        return 1;
    }
    return 0;
}

static inline void HfnvAccepted(const HfnvFrame* frame, HfnvQuery* q, uintptr_t output, uint32_t serial,
    float weight, int nativeZeroBranch)
{
    if (!frame || frame->joined || !q || !q->ticket || q->ticket != frame->ticket || q->output != output || q->failed) return;
    unsigned index = 0;
    while (index < frame->count && frame->fields[index].serial != serial) ++index;
    if (index == frame->count) return;
    const int zeroDepth = nativeZeroBranch && frame->fields[index].zeroOnly;
    if (!isfinite(weight) || weight <= 0 || (weight > 1 && !zeroDepth))
    {
        q->failed = !zeroDepth;
        return;
    }
    const HfnvContact contact = {(uint16_t)index, (uint16_t)zeroDepth, weight};
    if (HfnvAlreadyAccepted(q,contact)) return;
    if (q->count == HFS_AREAS) { q->failed = 1; return; }
    q->contacts[q->count++] = contact;
}
