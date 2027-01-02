// SPDX-License-Identifier: GPL-3.0-or-later
/* Arc links and the first contact share this exact native producer call. The row is
 * the active loop's installed ArcSettings, not its damage row or a weapon donor. */
#define HFAC_EVALUATE 0x013B5510u
#define HFAC_UPDATE_RETURN 0x00AB5FDCu
#define HFAC_FLUSH_RETURN 0x013F76BDu
#define HFAC_PRODUCE_RETURN 0x013B69A4u
#define HFAC_TYPES (ARC_VANILLA + BA_MAX_NEW)
#define HFAC_BATCH_LIMIT 4096u

static const uint8_t kCsArcUpdate[] = {0xe8,0x34,0xf5,0x8f,0x00};
static const uint8_t kCsArcFlush[] = {0xe8,0x53,0xde,0xfb,0xff};
static const uint8_t kCsArcEval[] = {0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x48,0x89,0x70,0x18,0x48,0x89,0x78,0x20};
static const uint8_t kCsArcTableRead[] = {0x48,0x8b,0x8c,0xc1};
static const uint8_t kCsArcSourceStore[] = {0x48,0x6b,0x5d,0xb8,0x38,0x48,0x89,0x4c,0x24,0x70};
static const uint8_t kCsArcCall[] = {0xe8,0x8c,0x73,0xee,0xff};
/* The caller's stack is now eight bytes below its saved row. R9 was zero;
 * the wrapper restores zero when it forwards to the real native producer. */
static const uint8_t kCsArcSetup[] = {0x4c,0x8b,0x4c,0x24,0x78};
static const uint8_t kCsArcArgs[] = {
    0x4c,0x8d,0x85,0xc0,0x02,0x00,0x00,0x45,0x33,0xc9,0x48,0x8d,0x95,0xa0,0x04,0x00,0x00};

typedef void (*CsArcEvaluateFn)(void*);
typedef struct CsArcReceipt
{
    HfhdSource definition;
    uint64_t world;
    HfsTarget target;
    uint32_t type;
    CsSlotSnapshot slots;
} CsArcReceipt;

static CsArcEvaluateFn g_csArcEvaluateNext;
static CsBlastStatusProduceFn g_csArcProduceNext;
static CsBlastStatusRecipientFn g_csArcRecipientOf;
static uintptr_t g_csArcGame;
static HfhdSource g_csArcTypes[HFAC_TYPES];
static uint64_t g_csArcGeneration;
static volatile LONG g_csArcLive;
static bool g_csArcAttempted, g_csArcBusy, g_csArcOverflow;
static _Thread_local uint64_t g_csArcWorld;
static CsArcReceipt g_csArcBatch[HFAC_BATCH_LIMIT];
static uint32_t g_csArcCount;

static uintptr_t CsArcInstalled(uint32_t type, const void** owner)
{
    *owner = NULL;
    if (!type || type >= HFAC_TYPES || g_arcs.state != 1 || !ArcTypeUsable(type)) return 0;
    const uintptr_t table = g_arcs.list ? (uintptr_t)g_arcs.list : g_csArcGame + ARC_TABLE;
    uintptr_t row;
    uint32_t id;
    if (SafeRead(table + (uintptr_t)type * sizeof row,&row,sizeof row) || !row ||
        SafeRead(row,&id,sizeof id) || id != type) return 0;
    if (type >= ARC_VANILLA)
    {
        const HfMod* mod = g_arcs.added[type - ARC_VANILLA].mod;
        if (!mod || ModGone(mod) || ApiArcRow(type) != row) return 0;
        *owner = mod;
    }
    return row;
}

static void CsArcRefresh(void)
{
    AcquireSRWLockExclusive(&g_csLock);
    for (uint32_t type = 1; type < HFAC_TYPES && type < ARC_VANILLA + g_arcs.count; ++type)
    {
        const void* owner;
        const uintptr_t row = CsArcInstalled(type,&owner);
        g_csArcTypes[type] = HfhdRefresh(g_csArcTypes[type],row,owner,&g_csArcGeneration);
    }
    ReleaseSRWLockExclusive(&g_csLock);
}

static HfhdSource CsArcSourceLocked(uint32_t type)
{
    if (!type || type >= HFAC_TYPES) return (HfhdSource){0};
    const HfhdSource s = g_csArcTypes[type];
    const void* owner;
    return s.generation && CsArcInstalled(type,&owner) == s.row && owner == s.owner ? s : (HfhdSource){0};
}

static HfhdSource CsArcSource(uint32_t type)
{
    AcquireSRWLockShared(&g_csLock);
    const HfhdSource s = CsArcSourceLocked(type);
    ReleaseSRWLockShared(&g_csLock);
    return s;
}

static uint64_t CsArcStatusGeneration(const HfMod* mod, HfsKey key)
{
    if (!mod || key.kind != HF_STATUS_BIND_ARC || key.source >= HFAC_TYPES ||
        !InterlockedCompareExchange(&g_csArcLive,0,0)) return 0;
    const HfhdSource s = CsArcSourceLocked((uint32_t)key.source);
    return !s.owner || s.owner == mod || ModRank(mod) == RANK_EDITOR ? s.generation : 0;
}

static int CsArcCanBind(const HfMod* mod, uint32_t type)
{
    return type && ArcTypeKnown(type) && (type < ARC_VANILLA || g_arcs.added[type - ARC_VANILLA].mod == mod);
}

static int CsArcCurrent(void* arg)
{
    const CsArcReceipt* r = arg;
    const HfhdSource current = CsArcSource(r->type);
    uint64_t world;
    double now;
    return CsReadStatusClock(&world,&now) && world == r->world && HfhdSame(current,r->definition);
}

static void CsArcRecord(uint32_t type, HfhdSource source, const uint8_t* hit, const CsStatusWitness* witness)
{
    const uint64_t world = g_csArcWorld;
    uint32_t entity;
    HfsTarget target;
    if (g_csArcOverflow || SafeRead((uintptr_t)hit + 0x20u,&entity,sizeof entity) || !entity || entity == UINT32_MAX ||
        !g_csArcRecipientOf(world,entity,&target) || target.entity != entity || !target.incarnation || !CsWitnessMatches(witness,target)) return;
    /* One witnessed call yields one receipt. The engine handles the chain's own
     * hit cadence. Separate stock calls on the same target are independent. */
    if (g_csArcCount < HFAC_BATCH_LIMIT) g_csArcBatch[g_csArcCount++] = (CsArcReceipt){source,world,target,type,*witness->slots};
    else g_csArcOverflow = true;
}

static void CsArcForward(uintptr_t caller, uint64_t combat, float* values, uint8_t* hit, uintptr_t row)
{
    uint32_t type;
    if (!g_csArcWorld || !hit || g_csStatusWitness || caller != g_csArcGame + HFAC_PRODUCE_RETURN || !row ||
        SafeRead(row,&type,sizeof type))
    {
        g_csArcProduceNext(combat,values,hit,0);
        return;
    }
    const HfhdSource source = CsArcSource(type);
    const CsSlotSnapshot slots = CsSnapshot(HF_STATUS_BIND_ARC,type,source.row == row ? source.generation : 0);
    if (!slots.replaceMask) { g_csArcProduceNext(combat,values,hit,0); return; }
    CsStatusWitness witness = {.hit=hit,.slots=&slots,.scale=1,.world=g_csArcWorld,
        .recipient=g_csArcRecipientOf};
    g_csStatusWitness = &witness;
    g_csArcProduceNext(combat,values,hit,0);
    g_csStatusWitness = NULL;
    CsRestoreWitness(&witness);
    if (CsSlotsHaveNamed(&slots) && CsWitnessReceivable(&witness)) CsArcRecord(type,source,hit,&witness);
}

static void CsArcProduce(uint64_t combat, float* values, uint8_t* hit, uintptr_t row)
{
    CsArcForward((uintptr_t)__builtin_return_address(0),combat,values,hit,row);
}

static void CsArcDeliver(void)
{
    if (g_csArcOverflow) return;
    for (uint32_t i = 0; i < g_csArcCount; ++i)
    {
        CsArcReceipt* r = &g_csArcBatch[i];
        uint64_t world;
        double now;
        if (!CsReadStatusClock(&world,&now) || world != r->world) return;
        for (uint32_t slot = 0; slot < 4; ++slot)
        {
            if (!r->slots.named[slot].id) continue;
            const CsContact contact = {{HF_STATUS_BIND_ARC,r->type,slot},r->target,{0},world,now,1.0f,&r->slots.named[slot],r->definition.generation};
            (void)CsApplyContactChecked(&contact,CsArcCurrent,r);
        }
    }
}

static void CsArcRun(uintptr_t caller, void* system)
{
    uint64_t world;
    double now;
    if (!InterlockedCompareExchange(&g_csArcLive,0,0) || !CsOnGameThread() || !CsLifecycleAllowed() ||
        g_csArcBusy || (caller != g_csArcGame + HFAC_UPDATE_RETURN && caller != g_csArcGame + HFAC_FLUSH_RETURN) ||
        !CsReadStatusClock(&world,&now))
    {
        const uint64_t parent = g_csArcWorld;
        g_csArcWorld = 0;
        g_csArcEvaluateNext(system);
        g_csArcWorld = parent;
        return;
    }
    g_csArcBusy = true;
    g_csArcCount = 0;
    g_csArcOverflow = false;
    g_csArcWorld = world;
    g_csArcEvaluateNext(system);
    g_csArcWorld = 0;
    CsArcDeliver();
    g_csArcBusy = false;
}

static void CsArcEvaluate(void* system)
{
    CsArcRun((uintptr_t)__builtin_return_address(0),system);
}

static bool CsArcPins(uintptr_t game)
{
    uint8_t code[sizeof kCsBlastStatusProduce];
    int32_t actual;
    const DamageSite* tableSite = NULL;
    for (size_t i = 0; i < g_arcs.siteCount; i++)
        if (g_arcs.sites[i].rva == 0x13B55F5u) { tableSite = &g_arcs.sites[i]; break; }
    const uintptr_t table = g_arcs.list ? (uintptr_t)g_arcs.list : game + ARC_TABLE;
    return tableSite && !SafeRead(game + tableSite->rva + tableSite->dispAt,&actual,sizeof actual) &&
        actual == SiteDisplacement(table,game,tableSite) &&
        PinMatches(game + 0x13B55F5u,kCsArcTableRead,sizeof kCsArcTableRead) &&
        PinMatches(game + 0x13B55FDu,kCsArcSourceStore,sizeof kCsArcSourceStore) &&
        !ApiReadCode(game + HFBS_PRODUCE,code,sizeof code) && !memcmp(code,kCsBlastStatusProduce,sizeof code) &&
        PinMatches(game + HFAC_EVALUATE,kCsArcEval,sizeof kCsArcEval) &&
        PinMatches(game + HFAC_UPDATE_RETURN - 5,kCsArcUpdate,sizeof kCsArcUpdate) &&
        PinMatches(game + HFAC_FLUSH_RETURN - 5,kCsArcFlush,sizeof kCsArcFlush) &&
        PinMatches(game + HFAC_PRODUCE_RETURN - 5 - sizeof kCsArcArgs,kCsArcArgs,sizeof kCsArcArgs) &&
        PinMatches(game + HFAC_PRODUCE_RETURN - 5,kCsArcCall,sizeof kCsArcCall);
}

static bool CsArcInstall(uintptr_t game, CsBlastStatusRecipientFn identify)
{
    if (!game || !identify || !CsOnGameThread() || !g_csWorldClock || !g_csSplashRecipientValid ||
        g_csArcAttempted || strcmp(g_build,"25480438") || !CsArcPins(game)) return false;
    g_csArcAttempted = true;
    if (!CsStatusAdmissionInstall(game)) return false;
    g_csArcGame = game;
    g_csArcRecipientOf = identify;
    g_csArcProduceNext = (CsBlastStatusProduceFn)(game + HFBS_PRODUCE);
    if (LoaderHook("custom status arc evaluator",game + HFAC_EVALUATE,(void*)CsArcEvaluate,(void**)&g_csArcEvaluateNext)) return false;
    if (!CsStatusAttachCall(game,game + HFAC_PRODUCE_RETURN - 5,kCsArcCall,
        (uintptr_t)CsArcProduce,kCsArcSetup,sizeof kCsArcSetup))
    {
        (void)HookRemove(NULL,game + HFAC_EVALUATE,(void*)CsArcEvaluate);
        return false;
    }
    CsArcRefresh();
    InterlockedExchange(&g_csArcLive,1);
    return true;
}
