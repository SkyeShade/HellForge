// SPDX-License-Identifier: GPL-3.0-or-later
/* Include after the shared stock-status witness and the direct receipt helpers. */
#include "custom_status_direct.h"

#define HFBEAM_EVALUATE 0x013BB240u
#define HFBEAM_UPDATE 0x00AB5FD0u
#define HFBEAM_BATCH_UPDATE 0x013F76B1u
#define HFBEAM_TYPE 0x013BB3A0u
#define HFBEAM_TABLE_READ 0x013BB3B2u
#define HFBEAM_IMMEDIATE 0x013BBDEFu
#define HFBEAM_PREVIOUS 0x013BC331u
#define HFBEAM_PERIODIC 0x013BD05Fu
#define HFBEAM_TYPES (BEAM_VANILLA + BA_MAX_NEW)
#define HFBEAM_LIMIT (64u * 3u)

typedef struct CsBeamReceipt
{
    HfhdSource source;
    uint64_t world;
    HfsTarget target;
    uint32_t type;
    CsSlotSnapshot slots;
} CsBeamReceipt;

typedef struct CsBeamPin
{
    uint32_t end;
    uint8_t length, code[32];
} CsBeamPin;

typedef void (*CsBeamEvaluateFn)(void*);
static CsBeamEvaluateFn g_csBeamOriginal;
static CsBlastStatusProduceFn g_csBeamProduceOriginal;
static CsBlastStatusRecipientFn g_csBeamRecipient;
static HfhdSource g_csBeamSources[HFBEAM_TYPES];
static CsBeamReceipt g_csBeamBatch[HFBEAM_LIMIT];
static uint64_t g_csBeamSerial;
static uintptr_t g_csBeamGame;
static uint32_t g_csBeamCount;
static volatile LONG g_csBeamLive;
static bool g_csBeamBusy, g_csBeamAttempted, g_csBeamOverflow;
static _Thread_local uint64_t g_csBeamWorld;

static const uint8_t kCsBeamSetup[] = {0x45,0x8b,0x8c,0x36,0x88,0x01,0,0}; /* the same beam type in R9D */

static uintptr_t CsBeamStatusRow(uint32_t type, const void** owner)
{
    *owner = NULL;
    if (!type || type >= HFBEAM_TYPES || !BeamTypeUsable(type)) return 0;
    const uintptr_t table = g_beams.list ? (uintptr_t)g_beams.list : g_csBeamGame + BEAM_TABLE;
    uintptr_t row;
    uint32_t name;
    if (SafeRead(table + (uintptr_t)type * sizeof row, &row, sizeof row) || !row ||
        SafeRead(row, &name, sizeof name) || name != type) return 0;
    if (type < BEAM_VANILLA) return row;
    const HfMod* mod = g_beams.added[type - BEAM_VANILLA].mod;
    if (!mod || ModGone(mod) || row != ApiBeamRow(type)) return 0;
    *owner = mod;
    return row;
}

static void CsBeamStatusRefresh(void)
{
    AcquireSRWLockExclusive(&g_csLock);
    for (uint32_t type = 1; type < HFBEAM_TYPES && type < BEAM_VANILLA + g_beams.count; ++type)
    {
        const void* owner;
        const uintptr_t row = CsBeamStatusRow(type,&owner);
        g_csBeamSources[type] = HfhdRefresh(g_csBeamSources[type],row,owner,&g_csBeamSerial);
    }
    ReleaseSRWLockExclusive(&g_csLock);
}

static HfhdSource CsBeamStatusSourceLocked(uint32_t type)
{
    if (!type || type >= HFBEAM_TYPES) return (HfhdSource){0};
    const HfhdSource source = g_csBeamSources[type];
    const void* owner;
    return source.generation && CsBeamStatusRow(type,&owner) == source.row && source.owner == owner
        ? source : (HfhdSource){0};
}

static HfhdSource CsBeamStatusSource(uint32_t type)
{
    AcquireSRWLockShared(&g_csLock);
    const HfhdSource source = CsBeamStatusSourceLocked(type);
    ReleaseSRWLockShared(&g_csLock);
    return source;
}

static uint64_t CsBeamStatusGeneration(const HfMod* mod, HfsKey key)
{
    if (!mod || key.kind != HF_STATUS_BIND_BEAM || key.source >= HFBEAM_TYPES ||
        !InterlockedCompareExchange(&g_csBeamLive,0,0)) return 0;
    const HfhdSource source = CsBeamStatusSourceLocked((uint32_t)key.source);
    return !source.owner || source.owner == mod || ModRank(mod) == RANK_EDITOR ? source.generation : 0;
}

static int CsBeamStatusCurrent(void* context)
{
    const CsBeamReceipt* contact = context;
    uint64_t world;
    double now;
    return CsReadStatusClock(&world,&now) && world == contact->world &&
        HfhdSame(contact->source,CsBeamStatusSource(contact->type));
}

static void CsBeamStatusRecord(uint64_t world, uint32_t type, HfhdSource source, const uint8_t* hit, const CsStatusWitness* witness)
{
    uint32_t entity;
    HfsTarget target = {0};
    if (g_csBeamOverflow || SafeRead((uintptr_t)hit + 0x20u,&entity,sizeof entity) || !entity || entity == UINT32_MAX ||
        g_csBeamRecipient(world,entity,&target) != 1 || target.entity != entity || !target.incarnation || !CsWitnessMatches(witness,target)) return;
    /* A beam type is shared by many emitters. Preserve each accepted native contact. */
    if (g_csBeamCount == HFBEAM_LIMIT) { g_csBeamOverflow = true; return; }
    g_csBeamBatch[g_csBeamCount++] = (CsBeamReceipt){source,world,target,type,*witness->slots};
}

static void CsBeamStatusForward(uint64_t combat, float* values, uint8_t* hit, uint32_t type, uintptr_t caller)
{
    const uint64_t world = g_csBeamWorld;
    if (!world || !hit || g_csStatusWitness || (caller != HFBEAM_IMMEDIATE &&
        caller != HFBEAM_PREVIOUS && caller != HFBEAM_PERIODIC))
    {
        g_csBeamProduceOriginal(combat,values,hit,0);
        return;
    }
    const HfhdSource source = CsBeamStatusSource(type);
    const CsSlotSnapshot slots = CsSnapshot(HF_STATUS_BIND_BEAM,type,source.generation);
    if (!slots.replaceMask) { g_csBeamProduceOriginal(combat,values,hit,0); return; }
    CsStatusWitness witness = {.hit=hit,.slots=&slots,.scale=1,.world=world,
        .recipient=g_csBeamRecipient};
    g_csStatusWitness = &witness;
    g_csBeamProduceOriginal(combat,values,hit,0);
    g_csStatusWitness = NULL;
    CsRestoreWitness(&witness);
    if (CsSlotsHaveNamed(&slots) && CsWitnessReceivable(&witness)) CsBeamStatusRecord(world,type,source,hit,&witness);
}

static void CsBeamStatusProduce(uint64_t combat, float* values, uint8_t* hit, uint32_t type)
{
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    CsBeamStatusForward(combat,values,hit,type,caller >= g_csBeamGame ? caller - g_csBeamGame : 0);
}

static void CsBeamStatusDeliver(void)
{
    if (g_csBeamOverflow) return;
    for (uint32_t i = 0; i < g_csBeamCount; ++i)
    {
        const CsBeamReceipt* c = &g_csBeamBatch[i];
        for (uint32_t slot = 0; slot < 4; ++slot)
        {
            if (!c->slots.named[slot].id) continue;
            uint64_t world;
            double now;
            if (!CsReadStatusClock(&world,&now) || world != c->world) return;
            const CsContact contact = {{HF_STATUS_BIND_BEAM,c->type,slot},c->target,{0},world,now,1.f,&c->slots.named[slot],c->source.generation};
            CsApplyContactChecked(&contact,CsBeamStatusCurrent,(void*)c);
        }
    }
}

static void CsBeamStatusEvaluate(void* system)
{
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    uint64_t world;
    double now;
    if (!InterlockedCompareExchange(&g_csBeamLive,0,0) || !CsOnGameThread() || !CsLifecycleAllowed() ||
        g_csBeamBusy || (caller != g_csBeamGame + HFBEAM_UPDATE && caller != g_csBeamGame + HFBEAM_BATCH_UPDATE) ||
        !CsReadStatusClock(&world,&now))
    {
        /* This evaluator can visit the same native producers while an outer scope is still live. */
        const uint64_t outerWorld = g_csBeamWorld;
        g_csBeamWorld = 0;
        g_csBeamOriginal(system);
        g_csBeamWorld = outerWorld;
        return;
    }
    g_csBeamBusy = true;
    g_csBeamCount = 0;
    g_csBeamOverflow = false;
    g_csBeamWorld = world;
    g_csBeamOriginal(system);
    g_csBeamWorld = 0;
    CsBeamStatusDeliver();
    g_csBeamBusy = false;
}

static const uint8_t kCsBeamWorldCall[] = {0xe8,0x70,0x52,0x90,0x00};
static const uint8_t kCsBeamBatchWorldCall[] = {0x48,0x8d,0x8b,0x28,0xfa,0x53,0x01,0xe8,0x8f,0x3b,0xfc,0xff};
static const uint8_t kCsBeamEvaluator[] = {0x40,0x55,0x56,0x48,0x8d,0xac,0x24,0xa8,0xc3,0xff,0xff,0xb8,0x58,0x3d,0x00,0x00,0xe8,0x6b,0x93,0xd4,0x00,0x48,0x2b,0xe0,0x44,0x0f,0x29};
static const uint8_t kCsBeamType[] = {0x41,0x8b,0x84,0x36,0x88,0x01,0x00,0x00};
static const uint8_t kCsBeamLookup[] = {0x48,0x8b,0x84,0xc2};
static const uint8_t kCsBeamStockFourth[] = {0x45,0x33,0xc9};
static const CsBeamPin kCsBeamCalls[] = {
    {0x013bbdefu,32,{0x0f,0x11,0x85,0x78,0x03,0x00,0x00,0x0f,0x10,0x48,0x10,0x0f,0x11,0x8d,0x88,0x03,0x00,0x00,0x8b,0x40,0x20,0x89,0x85,0x98,0x03,0x00,0x00,0xe8,0x41,0x1f,0xee,0xff}},
    {0x013bc331u,25,{0xf3,0x48,0x0f,0x2a,0xc1,0x48,0x8b,0x0d,0x14,0x0c,0x0c,0x02,0xf3,0x0f,0x11,0x85,0xd8,0x03,0x00,0x00,0xe8,0xff,0x19,0xee,0xff}},
    {0x013bd05fu,29,{0x48,0x8b,0x0d,0xef,0xfe,0x0b,0x02,0x4c,0x8d,0x85,0x90,0x08,0x00,0x00,0x45,0x33,0xc9,0x48,0x8d,0x95,0x00,0x04,0x00,0x00,0xe8,0xd1,0x0c,0xee,0xff}},
};

static bool CsBeamStatusPins(uintptr_t game)
{
    uint8_t code[sizeof kCsBlastStatusProduce];
    if (ApiReadCode(game + HFBS_PRODUCE,code,sizeof code) || memcmp(code,kCsBlastStatusProduce,sizeof code) ||
        !PinMatches(game + HFBEAM_EVALUATE,kCsBeamEvaluator,sizeof kCsBeamEvaluator) ||
        !PinMatches(game + HFBEAM_UPDATE - sizeof kCsBeamWorldCall,kCsBeamWorldCall,sizeof kCsBeamWorldCall) ||
        !PinMatches(game + HFBEAM_BATCH_UPDATE - sizeof kCsBeamBatchWorldCall,kCsBeamBatchWorldCall,sizeof kCsBeamBatchWorldCall) ||
        !PinMatches(game + HFBEAM_TYPE,kCsBeamType,sizeof kCsBeamType) ||
        !PinMatches(game + HFBEAM_TABLE_READ,kCsBeamLookup,sizeof kCsBeamLookup) ||
        !PinMatches(game + 0x13BBDC2u,kCsBeamStockFourth,sizeof kCsBeamStockFourth) ||
        !PinMatches(game + 0x13BC2D2u,kCsBeamStockFourth,sizeof kCsBeamStockFourth) ||
        !PinMatches(game + 0x13BD050u,kCsBeamStockFourth,sizeof kCsBeamStockFourth)) return false;
    int32_t disp;
    const uintptr_t table = g_beams.list ? (uintptr_t)g_beams.list : game + BEAM_TABLE;
    if (SafeRead(game + HFBEAM_TABLE_READ + sizeof kCsBeamLookup,&disp,sizeof disp) ||
        game + (intptr_t)disp != table) return false;
    for (size_t i = 0; i < sizeof kCsBeamCalls / sizeof *kCsBeamCalls; ++i)
    {
        const CsBeamPin* pin = &kCsBeamCalls[i];
        if (!PinMatches(game + pin->end - pin->length,pin->code,pin->length)) return false;
    }
    return true;
}

static bool CsBeamPatchCall(uintptr_t game, uintptr_t thunk, size_t index, bool install)
{
    const CsBeamPin* pin = &kCsBeamCalls[index];
    const uintptr_t end = game + pin->end;
    const uint8_t* stock = pin->code + pin->length - 5;
    int32_t rel;
    if (!CsBlastStatusRel(end,thunk,&rel)) return false;
    uint8_t call[5] = {0xe8};
    memcpy(call + 1,&rel,sizeof rel);
    return CsStatusPatchSite(end - 5,install ? stock : call,install ? call : stock,sizeof call);
}

static bool CsBeamInstallCallers(uintptr_t game)
{
    uint8_t* page = AllocateNearGame(game,0x1000);
    if (!page) return false;
    memcpy(page,kCsBeamSetup,sizeof kCsBeamSetup);
    FarJump(page + sizeof kCsBeamSetup,(uintptr_t)CsBeamStatusProduce);
    DWORD old;
    if (!VirtualProtect(page,0x1000,PAGE_EXECUTE_READ,&old)) { VirtualFree(page,0,MEM_RELEASE); return false; }
    FlushInstructionCache(GetCurrentProcess(),page,0x1000);
    const size_t total = sizeof kCsBeamCalls / sizeof *kCsBeamCalls;
    size_t i = 0;
    while (i < total && CsBeamPatchCall(game,(uintptr_t)page,i,true)) ++i;
    if (i == total) return true;
    /* A thread already in the thunk can finish stock forwarding even after rollback. */
    if (!i) VirtualFree(page,0,MEM_RELEASE);
    while (i > 0) { --i; CsBeamPatchCall(game,(uintptr_t)page,i,false); }
    return false;
}

static bool CsBeamStatusInstall(uintptr_t game, CsBlastStatusRecipientFn recipient)
{
    if (!game || !recipient || !CsOnGameThread() || !g_csWorldClock || !g_csSplashRecipientValid ||
        g_csBeamAttempted || strcmp(g_build,"25480438") || !CsBeamStatusPins(game)) return false;
    g_csBeamAttempted = true;
    if (!CsStatusAdmissionInstall(game)) return false;
    g_csBeamGame = game;
    g_csBeamRecipient = recipient;
    g_csBeamProduceOriginal = (CsBlastStatusProduceFn)(game + HFBS_PRODUCE);
    if (LoaderHook("custom status beam evaluator",game + HFBEAM_EVALUATE,(void*)CsBeamStatusEvaluate,
        (void**)&g_csBeamOriginal)) return false;
    if (!CsBeamInstallCallers(game))
    {
        HookRemove(NULL,game + HFBEAM_EVALUATE,(void*)CsBeamStatusEvaluate);
        return false;
    }
    CsBeamStatusRefresh();
    InterlockedExchange(&g_csBeamLive,1);
    return true;
}
