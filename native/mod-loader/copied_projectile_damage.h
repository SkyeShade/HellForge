/* A copied projectile inherits the selected damage record except for the scalar values the editor changes. */
#ifndef HF_COPIED_PROJECTILE_DAMAGE_H
#define HF_COPIED_PROJECTILE_DAMAGE_H
#include <stdint.h>
#include <string.h>

typedef struct CopyDamage
{
    uint32_t mask;
    uint32_t row[19];
} CopyDamage;

static int CopyDamageWord(uint32_t offset)
{
    return offset >= 4 && offset < 76 && offset != 40 && offset % 4 == 0;
}

static int CopyDamageSet(CopyDamage* copy, uint32_t offset, uint32_t bits)
{
    if (!CopyDamageWord(offset)) return 0;
    uint32_t word = offset / 4;
    copy->row[word] = bits;
    copy->mask |= 1u << word;
    return 1;
}

static void CopyDamageReset(CopyDamage* copy, uint32_t offset)
{
    if (CopyDamageWord(offset)) copy->mask &= ~(1u << (offset / 4));
}

static void CopyDamageBuild(CopyDamage* copy, const uint32_t* source, uint32_t own)
{
    for (uint32_t i = 1; i < 19; ++i) if (!(copy->mask & (1u << i))) copy->row[i] = source[i];
    copy->row[0] = own;
}

static uint32_t CopyDamageId(const CopyDamage* copy, uint32_t source, uint32_t own)
{
    return copy->mask ? own : source;
}
#endif
