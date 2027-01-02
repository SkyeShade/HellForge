// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define HFMAD_GATHER_RETURN 0x013C61FDu
#define HFMAD_KICKED_COUNT 0x24u
#define HFMAD_REQUEST_BASE 0x28u
#define HFMAD_REQUEST_STRIDE 0x98u
#define HFMAD_REQUEST_LIMIT 256u

typedef struct HfmadFrame { uint64_t world, clockUs; uintptr_t explosionQueue; } HfmadFrame;
typedef struct HfmadExplosion
{
    float centre[3];
    uint32_t type, source, owner;
    uint64_t creditor;
} HfmadExplosion;
typedef void (*HfmadOriginal)(void* explosions, uint64_t work, uint64_t request);

_Static_assert(sizeof(HfmadExplosion) == 0x20, "explosion request prefix");
_Static_assert(offsetof(HfmadExplosion, type) == 0x0C, "explosion type");
_Static_assert(offsetof(HfmadExplosion, source) == 0x10, "explosion source");
_Static_assert(offsetof(HfmadExplosion, owner) == 0x14, "explosion owner");
_Static_assert(offsetof(HfmadExplosion, creditor) == 0x18, "explosion creditor");

static inline int HfmadRequestRead(int (*read)(void*, uintptr_t, void*, size_t), void* context, HfmadFrame frame,
    void* explosions, uint64_t request, HfmadExplosion* hit)
{
    uintptr_t queue = frame.explosionQueue;
    uintptr_t address = (uintptr_t)request;
    if (!queue || queue != (uintptr_t)explosions || (uint64_t)address != request ||
        queue > UINTPTR_MAX - (HFMAD_REQUEST_BASE + HFMAD_REQUEST_LIMIT * HFMAD_REQUEST_STRIDE) ||
        address < queue + HFMAD_REQUEST_BASE) return 0;

    uintptr_t relative = address - queue - HFMAD_REQUEST_BASE;
    if (relative % HFMAD_REQUEST_STRIDE || relative / HFMAD_REQUEST_STRIDE >= HFMAD_REQUEST_LIMIT) return 0;
    uint32_t kicked = 0;
    if (read(context, queue + HFMAD_KICKED_COUNT, &kicked, sizeof kicked) != 1 ||
        !kicked || kicked > HFMAD_REQUEST_LIMIT || relative / HFMAD_REQUEST_STRIDE >= kicked ||
        read(context, address, hit, sizeof *hit) != 1) return 0;

    /* Source ownership is decided against live descriptors, not the credited peer. */
    return hit->type && hit->type != UINT32_MAX && isfinite(hit->centre[0]) && isfinite(hit->centre[1]) &&
        isfinite(hit->centre[2]);
}
