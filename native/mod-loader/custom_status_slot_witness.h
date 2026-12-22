#pragma once

typedef struct CsStatusWitness
{
    const uint8_t* hit;
    bool seen;
    const CsSlotSnapshot* slots;
    float scale;
    CsNativePair original[4];
    bool changed;
    HfsTarget recipientAtAdmission;
    uint64_t world;
    int (*recipient)(uint64_t,uint32_t,HfsTarget*);
} CsStatusWitness;

static int CsWitnessLocal(CsStatusWitness* witness)
{
    uint32_t entity = 0;
    HfsTarget* target = &witness->recipientAtAdmission;
    return witness->recipient && witness->world && !SafeRead((uintptr_t)witness->hit+0x20,&entity,sizeof entity) &&
        entity && entity != UINT32_MAX && witness->recipient(witness->world,entity,target) == 1 &&
        target->entity == entity && target->incarnation;
}

static void CsApplyWitness(CsStatusWitness* witness)
{
    if (!witness->slots || !witness->slots->replaceMask ||
        !CsWitnessLocal(witness)) return;
    uint8_t* pairs = (uint8_t*)witness->hit + 0xc0;
    memcpy(witness->original,pairs,sizeof witness->original);
    CsNativePair effective[4];
    memcpy(effective,witness->original,sizeof effective);
    CsApplyStockPairs(witness->slots,effective,witness->scale);
    memcpy(pairs,effective,sizeof effective);
    witness->changed = true;
}

static int CsWitnessReceivable(const CsStatusWitness* witness)
{
    return witness->seen && (!witness->slots || !witness->slots->replaceMask || witness->changed);
}

static int CsWitnessMatches(const CsStatusWitness* witness,HfsTarget target)
{
    return CsWitnessReceivable(witness) && (!witness->changed ||
        (witness->recipientAtAdmission.entity == target.entity && witness->recipientAtAdmission.incarnation == target.incarnation));
}

static void CsRestoreWitness(const CsStatusWitness* witness)
{
    if (witness->changed) memcpy((uint8_t*)witness->hit + 0xc0,witness->original,sizeof witness->original);
}
