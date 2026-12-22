// SPDX-License-Identifier: GPL-3.0-or-later
/* Include after the blast adapter's shared stock-status witness. */
#include "custom_status_direct.h"

#define HFHD_EVALUATE 0x013AC1F0u
#define HFHD_UPDATE_RETURN 0x00AB5FF4u
#define HFHD_HIT_RETURN 0x013AD890u
#define HFHD_TYPE_READ 0x013AD834u
#define HFHD_BATCH_LIMIT 4096u
#define HFHD_TYPES (PRJ_VANILLA + PRJ_MAX_NEW)

static const uint8_t kCsHitUpdate[] = {0xe8, 0xfc, 0x61, 0x8f, 0x00};
static const uint8_t kCsHitEvaluate[] =
    {0x40, 0x55, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, 0x78, 0xda, 0xff, 0xff, 0xb8, 0x88, 0x26, 0, 0};
static const uint8_t kCsHitTypeRead[] = {0x41, 0x8b, 0x84, 0xbf, 0x40, 0x50, 0x0e, 0x00};
static const uint8_t kCsHitProduce[] =
    {0x45, 0x33, 0xc9, 0x48, 0x8d, 0x95, 0xe0, 0x03, 0, 0, 0xe8, 0xa0, 0x04, 0xef, 0xff};
/* The exact same indexed ProjectileSettings type load from the stock evaluator, into the wrapper's fourth argument. */
static const uint8_t kCsHitSetup[] = {0x45, 0x8b, 0x8c, 0xbf, 0x40, 0x50, 0x0e, 0};

typedef void (*CsHitEvaluateFn)(void*);
static CsHitEvaluateFn g_csHitOriginal;
static CsBlastStatusProduceFn g_csHitProduceOriginal;
static CsBlastStatusRecipientFn g_csHitRecipient;
static uintptr_t g_csHitGame;
static volatile LONG g_csHitLive;
static bool g_csHitAttempted;
static uint64_t g_csHitSourceSerial;
static HfhdSource g_csHitSources[HFHD_TYPES];
static HfhdReceipt g_csHitBatch[HFHD_BATCH_LIMIT];
static CsSlotSnapshot g_csHitChoices[HFHD_BATCH_LIMIT];
static uint32_t g_csHitCount;
static bool g_csHitBusy, g_csHitOverflow;
static _Thread_local uint64_t g_csHitWorld;

static uintptr_t CsHitStatusRow(uint32_t type, const void** owner)
{
    *owner = NULL;
    if (!ProjectileReadable(type) || type >= HFHD_TYPES) return 0;
    uintptr_t row;
    uint32_t named;
    if (SafeRead(ProjectileTable(g_csHitGame) + (uintptr_t)type * sizeof row, &row, sizeof row) || !row ||
        SafeRead(row, &named, sizeof named) || named != type) return 0;
    if (type >= PRJ_VANILLA)
    {
        const HfMod* mod = g_projectiles[type - PRJ_VANILLA].mod;
        if (!mod || ModGone(mod) || ApiProjectileRow(type) != row) return 0;
        *owner = mod;
    }
    return row;
}

/* After a live publication, reissue only the identities whose native row or copy owner changed. */
static void CsHitStatusRefresh(void)
{
    if (!InterlockedCompareExchange(&g_csHitLive, 0, 0)) return;
    AcquireSRWLockExclusive(&g_csLock);
    uint32_t count = PRJ_VANILLA + g_projectilesIn;
    for (uint32_t source = 1; source < count && source < HFHD_TYPES; ++source)
    {
        const void* owner;
        uintptr_t row = CsHitStatusRow(source, &owner);
        g_csHitSources[source] = HfhdRefresh(g_csHitSources[source], row, owner, &g_csHitSourceSerial);
    }
    ReleaseSRWLockExclusive(&g_csLock);
}

static HfhdSource CsHitStatusSourceLocked(uint32_t type)
{
    if (!type || type >= HFHD_TYPES) return (HfhdSource){0};
    HfhdSource source = g_csHitSources[type];
    const void* owner;
    return source.generation && CsHitStatusRow(type, &owner) == source.row && owner == source.owner
        ? source : (HfhdSource){0};
}

static HfhdSource CsHitStatusSource(uint32_t type)
{
    AcquireSRWLockShared(&g_csLock);
    HfhdSource source = CsHitStatusSourceLocked(type);
    ReleaseSRWLockShared(&g_csLock);
    return source;
}

static uint64_t CsHitStatusGeneration(const HfMod* mod, HfsKey key)
{
    if (!mod || key.kind != HF_STATUS_BIND_HIT || key.source >= HFHD_TYPES ||
        !InterlockedCompareExchange(&g_csHitLive, 0, 0)) return 0;
    HfhdSource source = CsHitStatusSourceLocked((uint32_t)key.source);
    return !source.owner || source.owner == mod || ModRank(mod) == RANK_EDITOR ? source.generation : 0;
}

static int CsHitStatusCurrent(void* context)
{
    const HfhdReceipt* hit = context;
    uint64_t world = 0;
    double now;
    return CsReadStatusClock(&world, &now) && HfhdReceivable(hit, world, CsHitStatusSource(hit->projectile));
}

static void CsHitStatusRecord(uint64_t world, uint32_t type, HfhdSource source, const uint8_t* hit, const CsStatusWitness* witness)
{
    if (g_csHitOverflow) return;
    uint32_t entity = 0;
    HfsTarget target = {0};
    if (SafeRead((uintptr_t)hit + 0x20u, &entity, sizeof entity) || !entity || entity == UINT32_MAX ||
        g_csHitRecipient(world, entity, &target) != 1 || target.entity != entity || !target.incarnation || !CsWitnessMatches(witness,target)) return;
    if (g_csHitCount < HFHD_BATCH_LIMIT)
    {
        g_csHitChoices[g_csHitCount] = *witness->slots;
        g_csHitBatch[g_csHitCount++] = (HfhdReceipt){source, world, target.incarnation, type, entity};
    }
    else g_csHitOverflow = true;
}

static void CsHitStatusProduce(uint64_t combat, float* values, uint8_t* hit, uint32_t type)
{
    const uint64_t world = g_csHitWorld;
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    if (!world || !hit || g_csStatusWitness || caller != g_csHitGame + HFHD_HIT_RETURN)
    {
        g_csHitProduceOriginal(combat, values, hit, 0);
        return;
    }
    const HfhdSource source = CsHitStatusSource(type);
    const CsSlotSnapshot slots = CsSnapshot(HF_STATUS_BIND_HIT,type,source.generation);
    if (!slots.replaceMask) { g_csHitProduceOriginal(combat,values,hit,0); return; }
    CsStatusWitness witness = {.hit=hit,.slots=&slots,.scale=1,.world=world,
        .recipient=g_csHitRecipient};
    g_csStatusWitness = &witness;
    /* The real native fourth argument at this call is zero, regardless of the projectile's type. */
    g_csHitProduceOriginal(combat, values, hit, 0);
    g_csStatusWitness = NULL;
    CsRestoreWitness(&witness);
    if (CsSlotsHaveNamed(&slots) && CsWitnessReceivable(&witness)) CsHitStatusRecord(world,type,source,hit,&witness);
}

static void CsHitStatusDeliver(void)
{
    if (g_csHitOverflow) return;
    for (uint32_t i = 0; i < g_csHitCount; ++i)
    {
        const HfhdReceipt* hit = &g_csHitBatch[i];
        for (uint32_t slot = 0; slot < 4; ++slot)
        {
            if (!g_csHitChoices[i].named[slot].id) continue;
            uint64_t world = 0;
            double now;
            if (!CsReadStatusClock(&world, &now) || world != hit->world) return;
            const CsContact contact = {{HF_STATUS_BIND_HIT, hit->projectile, slot},
                {hit->target, hit->incarnation}, {0}, world, now, 1.0f, &g_csHitChoices[i].named[slot],hit->source.generation};
            (void)CsApplyContactChecked(&contact, CsHitStatusCurrent, (void*)hit);
        }
    }
}

static void CsHitStatusEvaluate(void* system)
{
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    uint64_t world = 0;
    double now;
    if (!InterlockedCompareExchange(&g_csHitLive, 0, 0) || !CsOnGameThread() || !CsLifecycleAllowed() ||
        g_csHitBusy || caller != g_csHitGame + HFHD_UPDATE_RETURN || !CsReadStatusClock(&world, &now))
    {
        /* A stock-only nested update must not use the outer update's producer scope. */
        const uint64_t outerWorld = g_csHitWorld;
        g_csHitWorld = 0;
        g_csHitOriginal(system);
        g_csHitWorld = outerWorld;
        return;
    }
    g_csHitBusy = true;
    g_csHitCount = 0;
    g_csHitOverflow = false;
    g_csHitWorld = world;
    g_csHitOriginal(system);
    g_csHitWorld = 0;
    CsHitStatusDeliver();
    g_csHitBusy = false;
}

static bool CsHitStatusPins(uintptr_t game)
{
    uint8_t code[sizeof kCsBlastStatusProduce];
    return !ApiReadCode(game + HFBS_PRODUCE, code, sizeof code) && !memcmp(code, kCsBlastStatusProduce, sizeof code) &&
        PinMatches(game + HFHD_TYPE_READ, kCsHitTypeRead, sizeof kCsHitTypeRead) &&
        PinMatches(game + HFHD_UPDATE_RETURN - sizeof kCsHitUpdate, kCsHitUpdate, sizeof kCsHitUpdate) &&
        PinMatches(game + HFHD_HIT_RETURN - sizeof kCsHitProduce, kCsHitProduce, sizeof kCsHitProduce) &&
        PinMatches(game + HFHD_EVALUATE, kCsHitEvaluate, sizeof kCsHitEvaluate);
}

static bool CsHitStatusInstall(uintptr_t game, CsBlastStatusRecipientFn recipient)
{
    if (!game || !recipient || !CsOnGameThread() || !g_csWorldClock || !g_csSplashRecipientValid ||
        g_csHitAttempted || strcmp(g_build, "25480438") || !CsHitStatusPins(game)) return false;
    g_csHitAttempted = true;
    if (!CsStatusAdmissionInstall(game)) return false;
    g_csHitGame = game;
    g_csHitRecipient = recipient;
    g_csHitProduceOriginal = (CsBlastStatusProduceFn)(game + HFBS_PRODUCE);
    if (LoaderHook("custom status projectile evaluator", game + HFHD_EVALUATE, (void*)CsHitStatusEvaluate,
        (void**)&g_csHitOriginal)) return false;
    const uint8_t* call = kCsHitProduce + sizeof kCsHitProduce - 5;
    if (!CsStatusAttachCall(game, game + HFHD_HIT_RETURN - 5, call, (uintptr_t)CsHitStatusProduce,
        kCsHitSetup, sizeof kCsHitSetup))
    {
        (void)HookRemove(NULL, game + HFHD_EVALUATE, (void*)CsHitStatusEvaluate);
        return false;
    }
    InterlockedExchange(&g_csHitLive, 1);
    CsHitStatusRefresh();
    return true;
}
