// SPDX-License-Identifier: GPL-3.0-or-later
/* Include after custom_status.c and the explosion catalogue. The loader owns installation and recipient identity. */
#include "custom_status_blast_status.h"

#define HFBS_EVALUATE 0x013C29E0u
#define HFBS_EVAL_CALLER 0x013C6239u
#define HFBS_PRODUCE 0x0129DD30u
#define HFBS_PRODUCE_CALLER 0x013C49B0u
#define HFBS_ADMITTED 0x0129EE4Du

static const uint8_t kCsBlastStatusEval[] =
    {0x4c, 0x8b, 0xdc, 0x55, 0x53, 0x56, 0x41, 0x56, 0x49, 0x8d, 0xab, 0xd8, 0xfb, 0xff, 0xff};
static const uint8_t kCsBlastStatusEvalCall[] = {0xe8, 0xa7, 0xc7, 0xff, 0xff};
static const uint8_t kCsBlastStatusProduce[] =
    {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x20};
static const uint8_t kCsBlastStatusProduceCall[] = {0xe8, 0x80, 0x93, 0xed, 0xff};
static const uint8_t kCsBlastStatusAdmission[] = {
    0xf3, 0x0f, 0x10, 0x47, 0x04, 0x41, 0x0f, 0x2e, 0xc1, 0x7a, 0x02, 0x74, 0x79,
    0x44, 0x38, 0x64, 0x24, 0x24, 0x75, 0x72, 0x49, 0x8d, 0x97, 0xc0, 0x00, 0x00, 0x00};

typedef void (*CsBlastStatusEvaluateFn)(uint8_t*, const uint8_t*);
typedef void (*CsBlastStatusProduceFn)(uint64_t, float*, uint8_t*, uint32_t);
typedef int (*CsBlastStatusRecipientFn)(uint64_t world, uint32_t entity, HfsTarget* target);

typedef struct CsBlastStatusContext
{
    uint64_t world;
    uintptr_t row;
    uint32_t source;
    const HfMod* copyOwner;
    CsSlotSnapshot slots;
    uint64_t generation;
} CsBlastStatusContext;

static CsBlastStatusEvaluateFn g_csBlastStatusEvaluateOriginal;
static CsBlastStatusProduceFn g_csBlastStatusProduceOriginal;
static CsBlastStatusRecipientFn g_csBlastStatusRecipient;
static uintptr_t g_csBlastStatusGame;
static volatile LONG g_csBlastStatusLive;
static bool g_csBlastStatusAttempted;
static _Thread_local CsBlastStatusContext* g_csBlastStatusContext;
#include "custom_status_slot_witness.h"
static _Thread_local CsStatusWitness* g_csStatusWitness;
static uintptr_t g_csStatusAdmissionGame;
static uint64_t CsBlastSourceIdentity(uint32_t,uintptr_t,const HfMod*);
static HfbsBatch g_csBlastStatusBatch;
static bool g_csBlastStatusDelivering;

static uintptr_t CsInstalledExplosionRow(uintptr_t game, uint32_t type, const HfMod** owner)
{
    *owner = NULL;
    if (!type || g_explosionState != 1 || !ExplosionUsable(type)) return 0;
    const uintptr_t table = g_explosionTable ? (uintptr_t)g_explosionTable : game + EXP_TABLE;
    uintptr_t row = 0;
    uint32_t named = 0;
    if (SafeRead(table + (uintptr_t)type * sizeof row, &row, sizeof row) || !row ||
        SafeRead(row, &named, sizeof named) || named != type) return 0;
    if (type >= EXP_VANILLA)
    {
        *owner = g_explosions[type - EXP_VANILLA].mod;
        if (ApiExplosionRow(type) != row || !*owner || ModGone(*owner)) return 0;
    }
    return row;
}

static uintptr_t CsBlastStatusRow(uint32_t type, const HfMod** owner)
{
    return CsInstalledExplosionRow(g_csBlastStatusGame, type, owner);
}

static int CsBlastStatusCurrent(void* user)
{
    const CsBlastStatusContext* c = user;
    uint64_t world = 0;
    double now;
    const HfMod* owner;
    return CsReadStatusClock(&world, &now) && world == c->world &&
        CsBlastStatusRow(c->source, &owner) == c->row && owner == c->copyOwner &&
        (!c->generation || c->generation == CsBlastSourceIdentity(c->source,c->row,owner));
}

/* This instruction runs after stock status admission but before the four numeric slots are checked.
 * No stock ID is needed, and no mod code runs inside the native producer. */
static void CsBlastStatusAdmitted(const uint8_t* hit)
{
    CsStatusWitness* current = g_csStatusWitness;
    if (current && HfbsAccepted(current->hit,hit,&current->seen)) CsApplyWitness(current);
}

static void CsBlastStatusProduce(uint64_t combat, float* values, uint8_t* hit, uint32_t key)
{
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    CsBlastStatusContext* c = g_csBlastStatusContext;
    if (!c || !hit || g_csStatusWitness || caller != g_csBlastStatusGame + HFBS_PRODUCE_CALLER)
    {
        g_csBlastStatusProduceOriginal(combat, values, hit, key);
        return;
    }
    float scale = NAN;
    if (SafeRead((uintptr_t)hit + 0x94,&scale,sizeof scale)) scale = NAN;
    CsStatusWitness witness = {.hit=hit,.slots=&c->slots,.scale=scale,.world=c->world,.recipient=g_csBlastStatusRecipient};
    g_csStatusWitness = &witness;
    g_csBlastStatusProduceOriginal(combat, values, hit, key);
    g_csStatusWitness = NULL;
    CsRestoreWitness(&witness);
    if (!CsSlotsHaveNamed(&c->slots) || !CsWitnessReceivable(&witness) ||
        (!isfinite(scale) || scale <= 0)) return;
    uint32_t entity = 0;
    HfsTarget target = {0};
    if (!SafeRead((uintptr_t)hit + 0x20u, &entity, sizeof entity) && entity && entity != UINT32_MAX &&
        g_csBlastStatusRecipient(c->world, entity, &target) == 1 && target.entity == entity && CsWitnessMatches(&witness,target))
        HfbsAdd(&g_csBlastStatusBatch, (HfbsTarget){target.incarnation, entity, scale});
}

static void CsBlastStatusDeliver(CsBlastStatusContext* context)
{
    if (g_csBlastStatusBatch.overflow) return;
    g_csBlastStatusDelivering = true;
    for (uint32_t i = 0; i < g_csBlastStatusBatch.count; ++i)
    {
        const HfbsTarget target = g_csBlastStatusBatch.targets[i];
        for (uint32_t slot = 0; slot < 4; ++slot)
        {
            if (!context->slots.named[slot].id) continue;
            uint64_t world = 0;
            double now;
            if (!CsReadStatusClock(&world, &now) || world != context->world || !CsBlastStatusCurrent(context)) goto done;
            const CsContact contact = {{HF_STATUS_BIND_SPLASH, context->source, slot},
                {target.entity, target.incarnation}, {0}, world, now, target.weight, &context->slots.named[slot],context->generation};
            (void)CsApplyContactChecked(&contact, CsBlastStatusCurrent, context);
        }
    }
done:
    g_csBlastStatusDelivering = false;
}

static void CsBlastStatusEvaluate(uint8_t* queue, const uint8_t* request)
{
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    CsBlastStatusContext context = {0};
    double now;
    if (!InterlockedCompareExchange(&g_csBlastStatusLive, 0, 0) || !CsOnGameThread() || !CsLifecycleAllowed() ||
        g_csBlastStatusContext || g_csBlastStatusDelivering || !request || caller != g_csBlastStatusGame + HFBS_EVAL_CALLER ||
        !CsReadStatusClock(&context.world, &now) ||
        SafeRead((uintptr_t)request + 0xcu, &context.source, sizeof context.source) ||
        !(context.row = CsBlastStatusRow(context.source, &context.copyOwner)))
    {
        /* A stock-only nested blast cannot attribute its contacts to the outer explosion. */
        CsBlastStatusContext* outer = g_csBlastStatusContext;
        g_csBlastStatusContext = NULL;
        g_csBlastStatusEvaluateOriginal(queue, request);
        g_csBlastStatusContext = outer;
        return;
    }
    context.generation = CsBlastSourceIdentity(context.source,context.row,context.copyOwner);
    context.slots = CsSnapshot(HF_STATUS_BIND_SPLASH,context.source,context.generation);
    if (!context.slots.replaceMask) { g_csBlastStatusEvaluateOriginal(queue,request); return; }
    g_csBlastStatusBatch.count = 0;
    g_csBlastStatusBatch.overflow = false;
    g_csBlastStatusContext = &context;
    g_csBlastStatusEvaluateOriginal(queue, request);
    g_csBlastStatusContext = NULL;
    CsBlastStatusDeliver(&context);
}

/* The same volatile-register/call frame used by the level stubs.
 * The last LEA is replayed unchanged. */
static const uint8_t kCsBlastStatusStub[] = {
    0x9c, STUB_PUSH_VOLATILE,
    0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, STUB_SAVE_XMM,
    0x4c, 0x89, 0xf9, /* mov rcx, r15: the native hit record */
    STUB_CALL_IMM64, STUB_LOAD_XMM,
    0x48, 0x81, 0xc4, 0x80, 0x00, 0x00, 0x00, STUB_POP_VOLATILE, 0x9d,
    0, 0, 0, 0, 0, 0, 0, 0xe9, 0, 0, 0, 0};

#define HFBS_STUB_OBSERVER 60u
#define HFBS_STUB_REPLAY 125u
#define HFBS_STUB_FINISH 133u
#define HFBS_SITE_BYTES 7u

_Static_assert(sizeof kCsBlastStatusStub == HFBS_STUB_FINISH + 4, "blast status stub shape");
_Static_assert(sizeof kCsBlastStatusAdmission == 20 + HFBS_SITE_BYTES, "blast status pin shape");

static bool CsBlastStatusRel(uintptr_t next, uintptr_t target, int32_t* out)
{
    if (target >= next && target - next <= INT32_MAX) *out = (int32_t)(target - next);
    else if (next > target && next - target <= (uintptr_t)INT32_MAX + 1u) *out = (int32_t)(-(int64_t)(next - target));
    else return false;
    return true;
}

static uint8_t* CsBlastStatusStub(uintptr_t game, const uint8_t replay[HFBS_SITE_BYTES], int32_t* entry)
{
    uint8_t* stub = AllocateNearGame(game, 0x1000);
    if (!stub) return NULL;
    const uintptr_t site = game + HFBS_ADMITTED;
    int32_t resume;
    const uintptr_t observe = (uintptr_t)CsBlastStatusAdmitted;
    if (!CsBlastStatusRel(site + 5, (uintptr_t)stub, entry) ||
        !CsBlastStatusRel((uintptr_t)stub + sizeof kCsBlastStatusStub, site + HFBS_SITE_BYTES, &resume))
    {
        VirtualFree(stub, 0, MEM_RELEASE);
        return NULL;
    }
    memcpy(stub, kCsBlastStatusStub, sizeof kCsBlastStatusStub);
    memcpy(stub + HFBS_STUB_OBSERVER, &observe, sizeof observe);
    memcpy(stub + HFBS_STUB_REPLAY, replay, HFBS_SITE_BYTES);
    memcpy(stub + HFBS_STUB_FINISH, &resume, sizeof resume);
    DWORD protect;
    if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &protect))
    {
        VirtualFree(stub, 0, MEM_RELEASE);
        return NULL;
    }
    FlushInstructionCache(GetCurrentProcess(), stub, 0x1000);
    return stub;
}

static bool CsStatusPatchSite(uintptr_t site, const uint8_t* expected, const uint8_t* replacement, size_t size)
{
    uint8_t read[HFBS_SITE_BYTES];
    if (!size || size > sizeof read) return false;
    FarSuspend();
    bool done = !FarAnyIn(site, size) && !SafeRead(site, read, size) && !memcmp(read, expected, size);
    DWORD protect;
    if (done) done = !!VirtualProtect((void*)site, size, PAGE_EXECUTE_READWRITE, &protect);
    if (done)
    {
        memcpy((void*)site, replacement, size);
        VirtualProtect((void*)site, size, protect, &protect);
        FlushInstructionCache(GetCurrentProcess(), (const void*)site, size);
    }
    FarResume();
    if (done) NoteRewrite(site, size);
    return done;
}

/* Both routes observe the same pre-slot decision; a failure to arm one route cannot tear down the other. */
static bool CsStatusAdmissionInstall(uintptr_t game)
{
    if (g_csStatusAdmissionGame) return g_csStatusAdmissionGame == game;
    const uintptr_t site = game + HFBS_ADMITTED;
    if (!PinMatches(game + HFBS_ADMITTED - 20, kCsBlastStatusAdmission, sizeof kCsBlastStatusAdmission)) return false;
    int32_t rel;
    const uint8_t* replay = kCsBlastStatusAdmission + 20;
    uint8_t* stub = CsBlastStatusStub(game, replay, &rel);
    if (!stub) return false;
    uint8_t jump[HFBS_SITE_BYTES] = {0xe9, 0, 0, 0, 0, 0x90, 0x90};
    memcpy(jump + 1, &rel, sizeof rel);
    if (!CsStatusPatchSite(site, replay, jump, sizeof jump))
    {
        VirtualFree(stub, 0, MEM_RELEASE);
        return false;
    }
    g_csStatusAdmissionGame = game;
    return true;
}

/* The loader's near call thunk preserves the original return site and the stock ProduceDamage hook chain. */
static bool CsStatusAttachCall(uintptr_t game, uintptr_t site, const uint8_t expected[5], uintptr_t bridge,
    const uint8_t* setup, size_t size)
{
    uint8_t* stub = AllocateNearGame(game, 0x1000);
    if (!stub) return false;
    const uint8_t jump[] = {0xff, 0x25, 0, 0, 0, 0};
    int32_t rel;
    if (size > 32 || !CsBlastStatusRel(site + 5, (uintptr_t)stub, &rel)) goto refused;
    if (size) memcpy(stub, setup, size);
    memcpy(stub + size, jump, sizeof jump);
    memcpy(stub + size + sizeof jump, &bridge, sizeof bridge);
    DWORD protect;
    if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &protect)) goto refused;
    FlushInstructionCache(GetCurrentProcess(), stub, size + sizeof jump + sizeof bridge);
    uint8_t call[5] = {0xe8};
    memcpy(call + 1, &rel, sizeof rel);
    if (CsStatusPatchSite(site, expected, call, sizeof call)) return true;
refused:
    VirtualFree(stub, 0, MEM_RELEASE);
    return false;
}

/* Do not put this lane in the cover owner. A build without the spawn-incarnation provider stays unarmed. */
static inline bool CsBlastStatusInstall(uintptr_t game, CsBlastStatusRecipientFn recipient)
{
    if (!game || !recipient || !CsOnGameThread() || !g_csWorldClock || !g_csSplashRecipientValid ||
        g_csBlastStatusAttempted || strcmp(g_build, "25480438")) return false;
    uint8_t produceCode[sizeof kCsBlastStatusProduce];
    if (ApiReadCode(game + HFBS_PRODUCE, produceCode, sizeof produceCode) ||
        memcmp(produceCode, kCsBlastStatusProduce, sizeof produceCode) ||
        !PinMatches(game + HFBS_EVALUATE, kCsBlastStatusEval, sizeof kCsBlastStatusEval) ||
        !PinMatches(game + HFBS_EVAL_CALLER - 5, kCsBlastStatusEvalCall, sizeof kCsBlastStatusEvalCall) ||
        !PinMatches(game + HFBS_PRODUCE_CALLER - 5, kCsBlastStatusProduceCall, sizeof kCsBlastStatusProduceCall)) return false;
    g_csBlastStatusAttempted = true;
    if (!CsStatusAdmissionInstall(game)) return false;
    g_csBlastStatusGame = game;
    g_csBlastStatusRecipient = recipient;
    g_csBlastStatusProduceOriginal = (CsBlastStatusProduceFn)(game + HFBS_PRODUCE);
    bool eval = !LoaderHook("custom status blast evaluator", game + HFBS_EVALUATE, (void*)CsBlastStatusEvaluate,
        (void**)&g_csBlastStatusEvaluateOriginal);
    if (eval && CsStatusAttachCall(game, game + HFBS_PRODUCE_CALLER - 5, kCsBlastStatusProduceCall,
        (uintptr_t)CsBlastStatusProduce, NULL, 0))
    {
        InterlockedExchange(&g_csBlastStatusLive, 1);
        return true;
    }
    if (eval) (void)HookRemove(NULL, game + HFBS_EVALUATE, (void*)CsBlastStatusEvaluate);
    return false;
}
