/* A copied projectile inherits the selected damage record except for the scalar values the editor changes. */
#ifndef HF_COPIED_PROJECTILE_DAMAGE_H
#define HF_COPIED_PROJECTILE_DAMAGE_H
#include <stdint.h>
#include <string.h>

typedef struct CopyDamage
{
    uint32_t mask;
    uint32_t row[19];
    uint32_t status[4]; /* Authored types can outlive the inherited slot before them. */
} CopyDamage;

static int CopyDamageWord(uint32_t offset)
{
    return offset >= 4 && offset < 76 && offset != 40 && offset % 4 == 0;
}

static int CopyDamageSet(CopyDamage* copy, uint32_t offset, uint32_t bits)
{
    if (!CopyDamageWord(offset)) return 0;
    uint32_t word = offset / 4;
    if (word >= 11 && word % 2) copy->status[(word - 11) / 2] = bits;
    copy->row[word] = bits;
    copy->mask |= 1u << word;
    return 1;
}

static void CopyDamageReset(CopyDamage* copy, uint32_t offset)
{
    if (CopyDamageWord(offset)) copy->mask &= ~(1u << (offset / 4));
}

/* An external donor can lose a required earlier status. Publish only the contiguous prefix, but
 * keep the overrides so restoring that donor reactivates them. Return the hidden slot mask. */
static uint32_t CopyDamageBuild(CopyDamage* copy, const uint32_t* source, uint32_t own)
{
    for (uint32_t i = 1; i < 19; ++i) if (!(copy->mask & (1u << i))) copy->row[i] = source[i];
    copy->row[0] = own;
    uint32_t hidden = 0;
    for (uint32_t slot = 0; slot < 4; ++slot)
    {
        uint32_t word = 11 + 2 * slot;
        if (copy->mask & (1u << word)) copy->row[word] = copy->status[slot];
        if (slot && !copy->row[word - 2] && copy->row[word])
        {
            hidden |= 1u << slot;
            copy->row[word] = 0;
        }
    }
    return hidden;
}

static uint32_t CopyDamageId(const CopyDamage* copy, uint32_t source, uint32_t own)
{
    return copy->mask ? own : source;
}
#endif
