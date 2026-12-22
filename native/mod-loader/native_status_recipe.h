// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "../mod-sdk/hellforge_status.h"
#include <math.h>
#include <stddef.h>

typedef struct HfnrSpec
{
    uint32_t type; /* The standalone constructor does not look up this tag. */
    HfNativeStatusSlot slots[4];
    uint32_t reserved;
} HfnrSpec;

typedef struct HfnrTemplate
{
    HfnrSpec spec;
    float radius, seconds;
} HfnrTemplate;

_Static_assert(sizeof(HfnrSpec) == 40, "native field constructor reads 40 bytes");

static inline int HfnrCompile(const HfNativeStatusField* field, int (*known)(uint32_t), HfnrTemplate* out)
{
    if (!field || !out || !known ||
        (field->size != offsetof(HfNativeStatusField,reserved) && field->size < sizeof *field) ||
        !isfinite(field->radius) || field->radius <= 0 || field->radius > 128.0f ||
        !isfinite(field->seconds) || field->seconds < 0.25f || field->seconds > 120.0f) return 0;
    HfnrTemplate result = {.radius=field->radius,.seconds=field->seconds};
    int ended = 0;
    for (unsigned i = 0; i < 4; i++)
    {
        const HfNativeStatusSlot slot = field->stock[i];
        if (!slot.id)
        {
            if (slot.strength) return 0;
            ended = 1;
        }
        else if (ended || slot.id >= 128u || !slot.strength || slot.strength > 1000u || !known(slot.id)) return 0;
        result.spec.slots[i] = slot;
    }
    if (field->size >= sizeof *field && (field->reserved[0] || field->reserved[1])) return 0;
    *out = result;
    return 1;
}
