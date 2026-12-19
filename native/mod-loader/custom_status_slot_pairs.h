#pragma once

typedef struct CsNativePair { uint32_t id; float strength; } CsNativePair;
_Static_assert(sizeof(CsNativePair) == 8, "native status pair");
typedef struct CsSlotSnapshot
{
    HfsLayer named[4];
    CsNativePair stock[4];
    uint32_t replaceMask;
} CsSlotSnapshot;

static int CsSlotsHaveNamed(const CsSlotSnapshot* snap)
{
    return snap->named[0].id || snap->named[1].id || snap->named[2].id || snap->named[3].id;
}

static void CsApplyStockPairs(const CsSlotSnapshot* snap,CsNativePair pairs[4],float scale)
{
    const int valid = isfinite(scale) && scale >= 0;
    for (uint32_t i = 0; i < 4; ++i)
        if (snap->replaceMask & (1u << i))
            pairs[i] = valid ? (CsNativePair){snap->stock[i].id,snap->stock[i].strength * scale} : (CsNativePair){0};
}
