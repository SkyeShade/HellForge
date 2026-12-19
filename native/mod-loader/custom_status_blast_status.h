// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HF_CUSTOM_STATUS_BLAST_STATUS_H
#define HF_CUSTOM_STATUS_BLAST_STATUS_H

#include <stdbool.h>
#include <math.h>
#include <stdint.h>

#define HFBS_CAPACITY 4096u

typedef struct HfbsTarget
{
    uint64_t incarnation;
    uint32_t entity;
    float weight;
} HfbsTarget;

typedef struct HfbsBatch
{
    HfbsTarget targets[HFBS_CAPACITY];
    uint32_t count;
    bool overflow;
} HfbsBatch;

/* The exact hit pointer keeps an unrelated nested ProduceDamage call out of this blast. */
static inline bool HfbsAccepted(const void* expected, const void* hit, bool* seen)
{
    if (!expected || expected != hit || *seen) return false;
    *seen = true;
    return true;
}

/* Keep the first positive admitted hit per entity in stock order. Later colliders do not stack status. */
static inline void HfbsAdd(HfbsBatch* batch, HfbsTarget target)
{
    if (!target.entity || target.entity == UINT32_MAX || !target.incarnation || !isfinite(target.weight) || target.weight <= 0 || batch->overflow) return;
    for (uint32_t i = 0; i < batch->count; ++i)
        if (batch->targets[i].entity == target.entity)
        {
            if (batch->targets[i].incarnation != target.incarnation) batch->overflow = true;
            return;
        }
    if (batch->count >= HFBS_CAPACITY) batch->overflow = true;
    else batch->targets[batch->count++] = target;
}

#endif
