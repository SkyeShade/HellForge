// SPDX-License-Identifier: GPL-3.0-or-later
/* The native projectile builder feeds the same explosion queue on each machine.
 * Retain proof of its normal append only until that queue gathers the exact row. */
#include "native_status_projectile_queue.h"
#include "native_status_indirect_owner.c"

#define HFNS_PROJECTILE_REQUEST_CALL 0x013B0A00u

static volatile LONG g_csProjectileFieldWanted, g_csProjectileGatherLive, g_csProjectileInFlight;
static volatile LONG64 g_csProjectileEpoch;
static uint64_t g_csProjectileQueueEpoch;
static int g_csProjectileGatherAttempted;
static HfnqState g_csProjectileQueue;
static CoverGatherFn g_csProjectileGatherNext;

static void CsNsRequestProjectileReceipts(void) { InterlockedExchange(&g_csProjectileFieldWanted,1); }

static int CsNsProjectileWantsExplosion(void)
{
    return InterlockedCompareExchange(&g_csProjectileFieldWanted,0,0)!=0;
}

static int CsNsProjectileIdleEpoch(uint64_t* epoch)
{
    const uint64_t first=(uint64_t)InterlockedCompareExchange64(&g_csProjectileEpoch,0,0);
    const uint32_t inFlight=(uint32_t)InterlockedCompareExchange(&g_csProjectileInFlight,0,0);
    const uint64_t last=(uint64_t)InterlockedCompareExchange64(&g_csProjectileEpoch,0,0);
    if (!HfnqIdle(first,inFlight,last)) return 0;
    *epoch=first;
    return 1;
}

static int CsNsProjectileSameEpoch(uint64_t before)
{
    uint64_t after;
    return CsNsProjectileIdleEpoch(&after) && before==after;
}

static int CsNsProjectileQueueProbe(uint8_t* queue,HfnqProbe* out)
{
    HfcTime now;
    uintptr_t actual=0;
    return queue && CsNsProjectileIdleEpoch(&out->epoch) && EvpPtr(g_eventsGame+COVER_EXPLOSIONS,&actual) && actual==(uintptr_t)queue &&
        actual<=UINTPTR_MAX-(HFMAD_REQUEST_BASE+HFMAD_REQUEST_LIMIT*HFMAD_REQUEST_STRIDE) &&
        CsNativeMissionTime(&now)==HFC_ACTIVE &&
        !SafeRead(actual+HFNQ_PENDING_COUNT,&out->pending,sizeof out->pending) &&
        out->pending<=HFMAD_REQUEST_LIMIT && CsNsProjectileSameEpoch(out->epoch) && (out->world=now.world)!=0 && (out->queue=actual)!=0;
}

static void CsNsProjectileQueueSync(const HfnqProbe* p)
{
    if (g_csProjectileQueueEpoch!=p->epoch) HfnqForget(&g_csProjectileQueue);
    g_csProjectileQueueEpoch=p->epoch;
    HfnqSync(&g_csProjectileQueue,p->world,p->queue,p->pending);
}

/* A producer that has not returned can still write its slot after a game-thread sample. */
static void CsNsProjectileForeignBegin(void* queue,HfnqProbe* before)
{
    uintptr_t actual=0;
    if (!queue || !EvpPtr(g_eventsGame+COVER_EXPLOSIONS,&actual) || actual!=(uintptr_t)queue) return;
    InterlockedIncrement(&g_csProjectileInFlight);
    InterlockedIncrement64(&g_csProjectileEpoch);
    before->foreign=1;
}

static void CsNsProjectileForeignEnd(void)
{
    InterlockedIncrement64(&g_csProjectileEpoch);
    InterlockedDecrement(&g_csProjectileInFlight);
}

static void CsNsProjectileEnqueueBegin(void* queue,HfnqProbe* p)
{
    /* The request hook can see an overlapping append before the gather hook is installed. */
    if (!CsOnGameThread()) { CsNsProjectileForeignBegin(queue,p); return; }
    if (!InterlockedCompareExchange(&g_csProjectileGatherLive,0,0)) return;
    if (CsNsProjectileQueueProbe(queue,p)) CsNsProjectileQueueSync(p);
    else p->queue=0;
}

#include "native_status_projectile_owner.inc"

static int CsNsProjectileAuthor(const HfmadExplosion* request,uint64_t world,HfnqIndirect* indirect)
{
    if (!request->type || request->type>=EXP_VANILLA+EXP_MAX_NEW) return 0;
    const HfMod* owner=NULL;
    const uintptr_t row=CsInstalledExplosionRow(g_eventsGame,request->type,&owner);
    uint32_t nativeId;
    /* Solo zero retains the real roster owner on an authored projectile.
     * Only a positive-credit request can also prove an indirect link. */
    const HfnrTemplate* authored=row ? CsNsAuthoredTemplate(request->type,owner) : NULL;
    return row && (authored || (request->creditor && CsNsSourceBound(request->type))) &&
        CsNsTemplateFor(request->type,row,owner,&nativeId) &&
        (CsNsProjectileOwner(request) || (request->creditor && CsNsIndirectCaller(request,world,indirect)));
}

static void CsNsProjectileEnqueueEnd(const HfnqProbe* before,uintptr_t caller,const float* position,
    HfmadExplosion* expected)
{
    if (before->foreign) { CsNsProjectileForeignEnd(); return; }
    HfnqProbe after={0};
    if (!CsNsProjectileQueueProbe((uint8_t*)before->queue,&after) || after.world!=before->world ||
        after.epoch!=before->epoch)
    {
        HfnqForget(&g_csProjectileQueue);
        return;
    }
    HfmadExplosion observed={0};
    HfnqIndirect indirect={0};
    if (caller==g_eventsGame+HFNS_PROJECTILE_REQUEST_CALL+5 && before->pending<HFMAD_REQUEST_LIMIT &&
        after.pending==before->pending+1 && position && CsLifecycleAllowed() && CsNsProjectileAuthor(expected,before->world,&indirect) &&
        !SafeRead((uintptr_t)position,expected->centre,sizeof expected->centre))
    {
        const uintptr_t row=before->queue+HFMAD_REQUEST_BASE+before->pending*HFMAD_REQUEST_STRIDE;
        if (SafeRead(row,&observed,sizeof observed)) observed=(HfmadExplosion){0};
    }
    if (CsNsProjectileSameEpoch(before->epoch))
        HfnqAppend(&g_csProjectileQueue,before->pending,after.pending,expected,&observed,&indirect);
    else HfnqForget(&g_csProjectileQueue);
}

static uint64_t CsNsProjectileProcessed(uintptr_t caller,void* queue,uint64_t request,uint64_t* epoch,HfnqIndirect* indirect)
{
    HfnqState* s=&g_csProjectileQueue;
    if (caller!=HFMAD_GATHER_RETURN || !CsOnGameThread() || !s->wave || s->queue!=(uintptr_t)queue) return 0;
    *epoch=g_csProjectileQueueEpoch;
    if (!CsNsProjectileSameEpoch(*epoch)) { HfnqForget(s); return 0; }
    HfmadExplosion hit={0};
    const HfmadFrame frame={s->world,0,s->queue};
    if (!HfmadRequestRead(CsManagedAreaRead,NULL,frame,queue,request,&hit) || !CsNsProjectileSameEpoch(*epoch))
    {
        HfnqForget(s);
        return 0;
    }
    const uint32_t index=(uint32_t)((request-s->queue-HFMAD_REQUEST_BASE)/HFMAD_REQUEST_STRIDE);
    return HfnqTake(s,index,&hit,indirect) ? s->world : 0;
}

static int CsNsGatheredProjectile(const CsNsOrigin* origin,int observed,const HfnqIndirect* receipt)
{
    if (!observed) return 0;
    HfnqIndirect live={0};
    const int linked=receipt->player && CsNsIndirectCaller(&origin->request,origin->world,&live);
    return HfnqAdmit(observed,receipt,linked ? &live : NULL);
}

static int CsNsProjectileGatherBegin(uint8_t* queue,HfnqProbe* before)
{
    uint32_t kicked=0;
    if (!CsOnGameThread()) { CsNsProjectileForeignBegin(queue,before); return 0; }
    if (!CsNsProjectileQueueProbe(queue,before) ||
        SafeRead(before->queue+HFMAD_KICKED_COUNT,&kicked,sizeof kicked)) return 0;
    CsNsProjectileQueueSync(before);
    return HfnqOpen(&g_csProjectileQueue,kicked);
}

static void CsNsProjectileGather(uint8_t* queue)
{
    HfnqProbe before={0},after={0};
    const int opened=CsNsProjectileGatherBegin(queue,&before);
    g_csProjectileGatherNext(queue);
    if (before.foreign) { CsNsProjectileForeignEnd(); return; }
    if (!opened) return;
    if (CsNsProjectileQueueProbe(queue,&after) && before.world==after.world && before.epoch==after.epoch)
        HfnqClose(&g_csProjectileQueue,after.pending);
    else HfnqForget(&g_csProjectileQueue);
}

static void CsNsInstallProjectileGather(void)
{
    static const uint8_t call[]={0xe8,0x7b,0x00,0x01,0x00};
    /* Tail receipts move only after the native queue moves those same entries. */
    static const uint8_t compact[]={0x4c,0x69,0xc0,0x98,0,0,0,0x8b,0x46,0x24,0x48,0x69,0xc8,0x98,0,0,0,
        0x48,0x03,0xd1,0x48,0x8d,0x4e,0x28,0xe8,0x02,0x21,0xcd,0x00};
    if (g_csProjectileGatherAttempted || !CsNsProjectileWantsExplosion() || !g_explosion) return;
    g_csProjectileGatherAttempted=1;
    if (!PinMatches(g_eventsGame+HFNS_PROJECTILE_REQUEST_CALL,call,sizeof call) ||
        !PinMatches(g_eventsGame+0x13C67D1u,compact,sizeof compact) ||
        !ApiCodeMatches(g_eventsGame+0x13C67F4u,"89 5E 20") ||
        !ApiCodeMatches(g_eventsGame+COVER_GATHER,"4C 8B DC 55 53 56 41 54 49 8D AB F8 F6 FF FF"))
    {
        Note("native status fields: co-op projectile queue was not the reviewed one");
        return;
    }
    if (!LoaderHook("native status projectile queue",g_eventsGame+COVER_GATHER,
        (void*)CsNsProjectileGather,(void**)&g_csProjectileGatherNext))
        InterlockedExchange(&g_csProjectileGatherLive,1);
}
