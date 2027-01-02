/* The native explosion observer and actor identities shared by the status routes. */
#include "native_explosion_request.h"

static int CsManagedAreaRead(void* user, uintptr_t address, void* out, size_t bytes)
{
    (void)user;
    return !SafeRead(address, out, bytes);
}

#define CSA_PROCESS_RVA 0x013C0D10u
#define CSA_PROCESS_CALL 0x013C61F8u
#define CSA_ACTOR_BUCKETS 4096u
#define CSA_ACTOR_INDEX_MASK 0x3FFFFFu
static const uint8_t kCsAreaProcessPin[] = {0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55,
    0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0xA8, 0xE8, 0xFC, 0xFF, 0xFF, 0x48, 0x81, 0xEC, 0xE0, 0x03, 0, 0};
static const uint8_t kCsAreaCallPin[] = {0xE8, 0x13, 0xAB, 0xFF, 0xFF};
static HfmadOriginal g_csAreaOriginal;
static volatile LONG g_csAreaNativeSpawns;
static volatile LONG g_csBlastEnabled;

typedef struct CsAreaActor
{
    uint32_t entity;
    uint64_t incarnation;
} CsAreaActor;

static CsAreaActor g_csAreaActors[CSA_ACTOR_BUCKETS];
static uint64_t g_csAreaActorWorld, g_csAreaActorSerial;
/* An unobserved incarnation invalidates only its own native index, not every status route. */
static volatile LONG g_csUncertainActor[(CSA_ACTOR_INDEX_MASK + 1u) / 32u];

static int CsStatusSpawnUncertain(uint32_t entity)
{
    const uint32_t index = entity & CSA_ACTOR_INDEX_MASK;
    return (uint32_t)InterlockedCompareExchange(&g_csUncertainActor[index / 32],0,0) &
        (UINT32_C(1) << (index % 32)) ? 1 : 0;
}

/* Only the verified native spawn hook may assign a new incarnation, even if the same numeric handle repeats. */
static int CsStatusNeedsSpawns(void)
{
    return InterlockedCompareExchange(&g_csBlastEnabled, 0, 0);
}

static void CsManagedStatusSpawnReady(void) { InterlockedExchange(&g_csAreaNativeSpawns, 1); }

static CsAreaActor* CsManagedActor(uint32_t entity)
{
    const uint32_t index = entity & CSA_ACTOR_INDEX_MASK;
    uint32_t at = (index * 2654435761u) & (CSA_ACTOR_BUCKETS - 1);
    for (uint32_t i = 0; i < CSA_ACTOR_BUCKETS; i++, at = (at + 1) & (CSA_ACTOR_BUCKETS - 1))
    {
        CsAreaActor* actor = &g_csAreaActors[at];
        if (!actor->incarnation || (actor->entity & CSA_ACTOR_INDEX_MASK) == index) return actor;
    }
    return NULL;
}

static void CsManagedStatusSpawned(uint32_t entity)
{
    if (!CsStatusNeedsSpawns() || !entity || entity == UINT32_MAX) return;
    const uint32_t index = entity & CSA_ACTOR_INDEX_MASK;
    volatile LONG* flag = &g_csUncertainActor[index / 32];
    const LONG bit = (LONG)(UINT32_C(1) << (index % 32));
    if (!CsOnGameThread())
    {
        InterlockedOr(flag,bit);
        return;
    }
    HfcTime now;
    if (CsNativeMissionTime(&now) != HFC_ACTIVE || g_csAreaActorSerial == UINT64_MAX) return;
    if (g_csAreaActorWorld != now.world)
    {
        memset(g_csAreaActors, 0, sizeof g_csAreaActors);
        g_csAreaActorWorld = now.world;
    }
    CsAreaActor* actor = CsManagedActor(entity);
    if (actor)
    {
        InterlockedAnd(flag,~bit);
        *actor = (CsAreaActor){entity, ++g_csAreaActorSerial};
    }
}

static uint64_t CsTrackedNativeActor(uint64_t world, uint32_t entity)
{
    if (!CsOnGameThread() || world != g_csAreaActorWorld || !entity || entity == UINT32_MAX ||
        CsStatusSpawnUncertain(entity)) return 0;
    const CsAreaActor* actor = CsManagedActor(entity);
    return actor && actor->entity == entity ? actor->incarnation : 0;
}

static int CsManagedSolo(void)
{
    HfSession session;
    ApiSession(NULL, &session);
    return session.role == HF_SESSION_SOLO;
}

static int CsManagedOwnMission(void)
{
    int authority = 0;
    return CsManagedSolo() && ActPlayerCount(g_eventsGame) == 1 && ActMission(g_eventsGame, &authority, NULL) && authority == 1;
}

#include "custom_status_arc.c"
#include "native_status_volume_source.c"
#include "native_status_volume_workers.c"
#include "native_status_receiver_profile.c"

static int CsBlastStatusRecipientOf(uint64_t world, uint32_t entity, HfsTarget* target);
static int CsBlastStatusRecipientCurrent(uint64_t world, HfsTarget target);

#include "native_status_projectile_runtime.c"
#include "native_status_authoring.c"
#include "native_status_pulse_runtime.c"

static void CsManagedProcessDetour(void* explosions, uint64_t work, uint64_t request)
{
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    const uintptr_t rva = caller >= g_eventsGame ? caller - g_eventsGame : 0;
    CsNsOrigin origin = {0};
    uint64_t projectileEpoch=0;
    HfnqIndirect indirect={0};
    const uint64_t projectileWorld = CsNsProjectileProcessed(rva,explosions,request,&projectileEpoch,&indirect);
    CsNsOrigin* parent=g_csNsOrigin;
    g_csNsOrigin = InterlockedCompareExchange(&g_csNsWorkerLive,0,0) == 1 &&
        CsNsBegin(rva,explosions,request,&origin) ? &origin : NULL;
    const int admitted=CsNsGatheredProjectile(&origin,g_csNsOrigin==&origin && projectileWorld==origin.world,&indirect);
    if (admitted)
    {
        origin.ownerBirth=CsTrackedNativeActor(origin.world,origin.request.owner);
        origin.sourceBirth=CsTrackedNativeActor(origin.world,origin.request.source);
        if (indirect.player) CsNsPulseRememberIndirect(&origin,&indirect);
        else CsNsPulseRememberOrigin(&origin);
    }
    if (g_csAreaOriginal) g_csAreaOriginal(explosions, work, request);
    if (g_csNsOrigin == &origin)
    {
        /* The original processor can run nested work. Keep the same indirect
         * link and epoch through that work before allowing an authored field. */
        origin.projectile=CsNsGatheredProjectile(&origin,admitted,&indirect) && CsNsProjectileSameEpoch(projectileEpoch);
        CsNsPublishStockProjectile(&origin);
        CsNsSpawnRecordedAuthored(&origin,indirect.player!=0);
    }
    g_csNsOrigin = parent;
}

/* Observe the existing ProcessExplosion call before forwarding it unchanged. */
static int CsAreaInstallProcess(void)
{
    if (g_csNsProcessInstalled) return g_csNsProcessInstalled == 1;
    if (!g_eventsGame || !PinMatches(g_eventsGame + CSA_PROCESS_RVA,kCsAreaProcessPin,sizeof kCsAreaProcessPin) ||
        !PinMatches(g_eventsGame + CSA_PROCESS_CALL,kCsAreaCallPin,sizeof kCsAreaCallPin)) return 0;
    g_csNsProcessInstalled = LoaderHook("status field: process explosion",g_eventsGame + CSA_PROCESS_RVA,
        (void*)CsManagedProcessDetour,(void**)&g_csAreaOriginal) ? -1 : 1;
    return g_csNsProcessInstalled == 1;
}

static int CsNsCanBind(const HfMod* mod, uint32_t source)
{
    if (!source || !InterlockedCompareExchange(&g_csBlastEnabled,0,0)) return 0;
    return source < EXP_VANILLA ||
        (source - EXP_VANILLA < g_explosionCount && g_explosions[source - EXP_VANILLA].mod == mod);
}

static uint64_t CsNsReadyGeneration(const HfMod* mod, HfsKey key)
{
    if (!mod || key.kind != HF_STATUS_BIND_NATIVE_AREA || key.source >= EXP_VANILLA + EXP_MAX_NEW ||
        InterlockedCompareExchange(&g_csNsWorkerLive,0,0) != 1) return 0;
    return CsNsPublishedGeneration((uint32_t)key.source,mod);
}

static volatile LONG g_csNsRefreshPending;
static void CsNsRequestSourceRefresh(void) { InterlockedExchange(&g_csNsRefreshPending,1); }

static void CsNsPublishSources(void)
{
    AcquireSRWLockExclusive(&g_csLock);
    for (uint32_t source = 1; source < EXP_VANILLA + EXP_MAX_NEW; ++source)
        if (source < EXP_VANILLA + g_explosionsIn || g_csNsCatalogue[source].generation) CsNsRefreshSource(source);
    g_csEffectsReady = 1;
    ReleaseSRWLockExclusive(&g_csLock);
}

static int CsNsCreationPins(uintptr_t exe)
{
    const GameFunction* descriptor = &kBhvFunctions[F_DESCRIPTOR];
    return exe && CsNsWorkerPins(g_eventsGame,exe) &&
        PinMatches(g_eventsGame + descriptor->rva,descriptor->pin,sizeof descriptor->pin) &&
        PinMatches(g_eventsGame + 0x13C28E8u,kCsNsTemplateLookup,sizeof kCsNsTemplateLookup) &&
        PinMatches(g_eventsGame + 0x13C2927u,kCsNsTemplateCopy,sizeof kCsNsTemplateCopy) &&
        PinMatches(g_eventsGame + 0x11F119Bu,kCsNsTemplateClear,sizeof kCsNsTemplateClear) &&
        PinMatches(g_eventsGame + 0x11F10D0u,kCsNsTemplateLoad,sizeof kCsNsTemplateLoad) &&
        PinMatches(g_eventsGame + HFNS_CREATE,kCsNsCreate,sizeof kCsNsCreate) &&
        PinMatches(g_eventsGame + HFNS_CREATE_RETURN - 5,kCsNsCreateCall,sizeof kCsNsCreateCall) &&
        PinMatches(g_eventsGame + 0x13CD3EBu,kCsNsSerial,sizeof kCsNsSerial) &&
        PinMatches(g_eventsGame + 0x13CD80Fu,kCsNsReturn,sizeof kCsNsReturn);
}

static int CsNsInstallCreation(void)
{
    const uintptr_t exe = (uintptr_t)GetModuleHandleW(NULL);
    if (!CsNsCreationPins(exe) || !CsAreaInstallProcess()) return 0;
    const uintptr_t constructor = g_eventsGame + HFNS_CREATE;
    g_csNsCreateInstalled = LoaderHook("status field: native volume creation",constructor,
        (void*)CsNsCreate,(void**)&g_csNsCreateOriginal) ? -1 : 1;
    if (g_csNsCreateInstalled != 1) return 0;
    if (!CsNsInstallWorkers(g_eventsGame,exe,CsBlastStatusRecipientOf))
    {
        HookRemove(NULL,constructor,(void*)CsNsCreate);
        g_csNsCreateInstalled = -1;
        return 0;
    }
    CsNsRequestSourceRefresh();
    g_csNsCatalogueChanged = 1;
    return 1;
}

static void CsNsSourceTick(void)
{
    if (!g_eventsGame || !CsOnGameThread() || strcmp(g_build,"25480438") ||
        !g_fired[HF_EVENT_PROJECTILES_READY] || !CsLifecycleAllowed() ||
        InterlockedCompareExchange(&g_csAreaNativeSpawns,0,0) != 1) return;
    if (!g_csNsCreateInstalled && !CsNsInstallCreation()) return;
    if (g_csNsCreateInstalled == 1)
    {
        if (InterlockedExchange(&g_csNsRefreshPending,0)) CsNsPublishSources();
        CsNsInstallProjectileGather();
        CsNsRetireVanished();
    }
    if (g_csNsCatalogueChanged)
    {
        g_csNsCatalogueChanged = 0;
        Deliver(HF_EVENT_MODS_CHANGED);
    }
}

static void CsManagedStatusTick(void) { CsNsSourceTick(); }

/* Splash shares native spawn identity, not the managed sphere's mission or position rules. */
static int CsBlastStatusRecipientOf(uint64_t world, uint32_t entity, HfsTarget* target)
{
    const uint64_t incarnation = CsTrackedNativeActor(world,entity);
    if (!incarnation || !EvpAlive(entity) || !AblAuthorityAt(g_eventsGame, entity, NULL)) return 0;
    *target = (HfsTarget){entity, incarnation};
    return 1;
}

static int CsBlastStatusRecipientCurrent(uint64_t world, HfsTarget target)
{
    HfcTime now;
    HfsTarget observed;
    return CsNativeMissionTime(&now) == HFC_ACTIVE && now.world == world &&
        CsBlastStatusRecipientOf(world, target.entity, &observed) && observed.incarnation == target.incarnation;
}

typedef struct CsBlastSource
{
    uintptr_t row;
    const HfMod* owner;
    uint64_t generation;
} CsBlastSource;

/* Copied explosions are boot-time content; don't reuse a receipt if a table entry or its owner changes. */
static CsBlastSource g_csBlastSources[EXP_VANILLA + EXP_MAX_NEW];
static uint64_t g_csBlastSourceGeneration;

static uint64_t CsBlastSourceIdentity(uint32_t source,uintptr_t row,const HfMod* owner)
{
    if (source >= EXP_VANILLA + EXP_MAX_NEW) return 0;
    AcquireSRWLockShared(&g_csLock);
    const CsBlastSource s = g_csBlastSources[source];
    ReleaseSRWLockShared(&g_csLock);
    return s.row == row && s.owner == owner ? s.generation : 0;
}

static uint64_t CsBlastStatusGeneration(const HfMod* mod, HfsKey key)
{
    if (!mod || key.kind != HF_STATUS_BIND_SPLASH || key.source >= EXP_VANILLA + EXP_MAX_NEW ||
        !InterlockedCompareExchange(&g_csBlastStatusLive, 0, 0)) return 0;
    const CsBlastSource* source = &g_csBlastSources[key.source];
    const HfMod* owner;
    if (!source->generation || CsBlastStatusRow((uint32_t)key.source, &owner) != source->row ||
        source->owner != owner || (owner && owner != mod && ModRank(mod) != RANK_EDITOR)) return 0;
    return source->generation;
}

#include "custom_status_spray.c"

static uint64_t CsStatusGeneration(const HfMod* mod, HfsKey key)
{
    if (key.kind == HF_STATUS_BIND_HIT)
        return CsHitStatusGeneration(mod, key);
    if (key.kind == HF_STATUS_BIND_NATIVE_AREA) return CsNsReadyGeneration(mod,key);
    if (key.kind == HF_STATUS_BIND_BEAM)
        return CsBeamStatusGeneration(mod,key);
    if (key.kind == HF_STATUS_BIND_ARC) return CsArcStatusGeneration(mod,key);
    if (key.kind == HF_STATUS_BIND_SPRAY) return CsSpGeneration(mod,key);
    return key.kind == HF_STATUS_BIND_SPLASH ? CsBlastStatusGeneration(mod, key) : 0;
}

static int CsStatusReady(const HfMod* mod, HfsKey key)
{
    AcquireSRWLockShared(&g_csLock);
    const int ready = CsStatusGeneration(mod, key) != 0;
    ReleaseSRWLockShared(&g_csLock);
    return ready;
}

static int CsBlastCanDefine(const HfMod* mod, uint32_t source)
{
    if (!InterlockedCompareExchange(&g_csBlastEnabled, 0, 0) || !source) return 0;
    if (source < EXP_VANILLA) return 1;
    return source - EXP_VANILLA < g_explosionCount && g_explosions[source - EXP_VANILLA].mod == mod;
}

static void CsBlastStatusTick(void)
{
    if (!InterlockedCompareExchange(&g_csBlastEnabled, 0, 0) || !g_eventsGame || !CsOnGameThread() || g_csBlastStatusAttempted ||
        !g_fired[HF_EVENT_PROJECTILES_READY] || !InterlockedCompareExchange(&g_csAreaNativeSpawns, 0, 0)) return;
    const GameFunction* descriptor = &kBhvFunctions[F_DESCRIPTOR];
    if (!PinMatches(g_eventsGame + descriptor->rva, descriptor->pin, sizeof descriptor->pin) ||
        !CsBlastStatusInstall(g_eventsGame, CsBlastStatusRecipientOf)) return;
    AcquireSRWLockExclusive(&g_csLock);
    for (uint32_t source = 1; source < EXP_VANILLA + g_explosionsIn; ++source)
    {
        const HfMod* owner;
        const uintptr_t row = CsBlastStatusRow(source, &owner);
        if (row) g_csBlastSources[source] = (CsBlastSource){row, owner, ++g_csBlastSourceGeneration};
    }
    g_csEffectsReady = 1;
    ReleaseSRWLockExclusive(&g_csLock);
    Deliver(HF_EVENT_MODS_CHANGED);
}

static int CsHitCanDefine(const HfMod* mod, uint32_t source)
{
    if (!InterlockedCompareExchange(&g_csBlastEnabled, 0, 0) || !source) return 0;
    if (source < PRJ_VANILLA) return 1;
    return source - PRJ_VANILLA < g_projectileCount && g_projectiles[source - PRJ_VANILLA].mod == mod;
}

static void CsHitStatusTick(void)
{
    if (!InterlockedCompareExchange(&g_csBlastEnabled, 0, 0) || !g_eventsGame || !CsOnGameThread() ||
        g_csHitAttempted || !g_fired[HF_EVENT_PROJECTILES_READY] ||
        !InterlockedCompareExchange(&g_csAreaNativeSpawns, 0, 0)) return;
    const GameFunction* descriptor = &kBhvFunctions[F_DESCRIPTOR];
    if (!PinMatches(g_eventsGame + descriptor->rva, descriptor->pin, sizeof descriptor->pin) ||
        !CsHitStatusInstall(g_eventsGame, CsBlastStatusRecipientOf)) return;
    AcquireSRWLockExclusive(&g_csLock);
    g_csEffectsReady = 1;
    ReleaseSRWLockExclusive(&g_csLock);
    Deliver(HF_EVENT_MODS_CHANGED);
}

static int CsBeamCanBind(const HfMod* mod, uint32_t type)
{
    if (!type || !BeamTypeKnown(type) || !InterlockedCompareExchange(&g_csBlastEnabled,0,0)) return 0;
    return type < BEAM_VANILLA || g_beams.added[type - BEAM_VANILLA].mod == mod;
}

static void CsBeamStatusTick(void)
{
    if (!InterlockedCompareExchange(&g_csBlastEnabled,0,0) || !g_eventsGame || !CsOnGameThread() ||
        g_csBeamAttempted || !g_fired[HF_EVENT_PROJECTILES_READY] ||
        InterlockedCompareExchange(&g_csAreaNativeSpawns,0,0) != 1) return;
    const GameFunction* descriptor = &kBhvFunctions[F_DESCRIPTOR];
    if (!PinMatches(g_eventsGame + descriptor->rva,descriptor->pin,sizeof descriptor->pin) ||
        !CsBeamStatusInstall(g_eventsGame,CsBlastStatusRecipientOf)) return;
    AcquireSRWLockExclusive(&g_csLock);
    g_csEffectsReady = 1;
    ReleaseSRWLockExclusive(&g_csLock);
    Deliver(HF_EVENT_MODS_CHANGED);
}

static void CsArcStatusTick(void)
{
    if (!InterlockedCompareExchange(&g_csBlastEnabled,0,0) || !g_eventsGame || !CsOnGameThread() ||
        g_csArcAttempted || !g_fired[HF_EVENT_PROJECTILES_READY] ||
        !InterlockedCompareExchange(&g_csAreaNativeSpawns,0,0)) return;
    const GameFunction* d = &kBhvFunctions[F_DESCRIPTOR];
    if (!PinMatches(g_eventsGame + d->rva,d->pin,sizeof d->pin) ||
        !CsArcInstall(g_eventsGame,CsBlastStatusRecipientOf)) return;
    AcquireSRWLockExclusive(&g_csLock);
    g_csEffectsReady = 1;
    ReleaseSRWLockExclusive(&g_csLock);
    Deliver(HF_EVENT_MODS_CHANGED);
}

static void CsManagedStatusInit(void)
{
    if (strcmp(g_build, "25480438")) return;
    InterlockedExchange(&g_csBlastEnabled, 1);
    g_csCanBindSplash = CsBlastCanDefine;
    g_csCanBindHit = CsHitCanDefine;
    g_csCanBindBeam = CsBeamCanBind;
    g_csCanBindSpray = CsSpCanDefine;
    g_csSplashRecipientValid = CsBlastStatusRecipientCurrent;
    g_csNativeAreaRecipientValid = CsBlastStatusRecipientCurrent;
    g_csNativeProfileRead = CsNsNativeReceiverProfile;
    g_csNativePulseStage = CsNsPulseStage;
    g_csNativePulseEmit = CsNsPulseEmit;
    g_csCanBindNativeArea = CsNsCanBind;
    g_csCanBindArc = CsArcCanBind;
    g_csReady = CsStatusReady;
    g_csReadyGeneration = CsStatusGeneration;
    g_csStockIdOk = RefStatusKnown;
    g_csNativeStockChoice = CsNsNativeStockChoice;
    g_csWantNativeCredit = CsNsRequestProjectileReceipts;
    g_csExclusiveMask = (1u << HF_STATUS_BIND_HIT) | (1u << HF_STATUS_BIND_SPLASH) |
        (1u << HF_STATUS_BIND_BEAM) | (1u << HF_STATUS_BIND_ARC) | (1u << HF_STATUS_BIND_SPRAY) | (1u << HF_STATUS_BIND_NATIVE_AREA);
    g_csWorldClock = CsNativeWorldClock;

}
