// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HF_CUSTOM_STATUS_DIRECT_H
#define HF_CUSTOM_STATUS_DIRECT_H
#include <stdbool.h>
#include <stdint.h>

typedef struct HfhdSource
{
    uintptr_t row;
    const void* owner;
    uint64_t generation;
} HfhdSource;

static inline bool HfhdSame(HfhdSource a, HfhdSource b)
{
    return a.row && a.generation && a.row == b.row && a.owner == b.owner && a.generation == b.generation;
}

static inline HfhdSource HfhdRefresh(HfhdSource old, uintptr_t row, const void* owner, uint64_t* serial)
{
    if (!row) return (HfhdSource){0};
    if (old.row == row && old.owner == owner && old.generation) return old;
    if (*serial == UINT64_MAX) return (HfhdSource){0};
    return (HfhdSource){row, owner, ++*serial};
}

typedef struct HfhdReceipt
{
    HfhdSource source;
    uint64_t world, incarnation;
    uint32_t projectile, target;
} HfhdReceipt;

static inline bool HfhdReceivable(const HfhdReceipt* receipt, uint64_t world, HfhdSource source)
{
    return receipt && receipt->world && receipt->world == world && receipt->incarnation &&
        receipt->projectile && receipt->target && receipt->target != UINT32_MAX && HfhdSame(receipt->source, source);
}

#endif
