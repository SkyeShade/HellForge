// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_status_pulse.h"

typedef struct CsNsPulseEngine
{
    HfnPulseWork work;
    uint32_t* (*avatar)(uint64_t,uint32_t*,uint64_t);
    HfnPulseCredit* (*credit)(uint64_t,HfnPulseCredit*,uint32_t,uint32_t,uint64_t);
    uint32_t (*actorByName)(uint32_t,uint32_t,uint32_t*);
    void (*position)(uint32_t,float*);
    void (*rotation)(uint32_t,float*);
    uint32_t noEntity;
} CsNsPulseEngine;

typedef struct CsNsPulseContext
{
    const CsEffect* effect;
    uintptr_t queues;
    double now;
    HfnPulseCredit native;
    uint32_t detached;
} CsNsPulseContext;
static CsNsPulseEngine g_csNsPulseEngine;

static int CsNsPulseDamage(const HfMod* mod,uint32_t id)
{
    if (id<DMG_VANILLA || id-DMG_VANILLA>=g_damageCount || ModGone(mod)) return 0;
    const Damage* d=&g_damages[id-DMG_VANILLA];
    HfDamageInfo row;
    return d->id==id && d->mod==mod && !LiveTomb(LC_DAMAGE,id-DMG_VANILLA) && d->row &&
        ApiDamageRow(id)==(uintptr_t)d->row && !SafeRead((uintptr_t)d->row,&row,sizeof row) && row.id==id &&
        row.standard_damage>0 && row.durable_damage>=0 &&
        !row.status_1_type && !row.status_2_type && !row.status_3_type && !row.status_4_type;
}

static int CsNsPulseTarget(uint64_t world,HfsTarget target,const CsPulse* proof)
{
    ActHealth h;
    uint32_t unit=0;
    return CsRecipientCurrentFor(HFNV_RECEIVER_KIND,world,target) &&
        ActHealthOf(g_eventsGame,target.entity,&h) && h.unit==proof->unit && h.resource==proof->resource &&
        h.owned && h.life==0 && h.health>0 && EvpEntityResource(g_eventsGame,target.entity,&unit)==h.resource &&
        unit==h.unit;
}

static uint32_t CsNsPulsePlayer(const HfnPulseCredit* credit,uint32_t retained)
{
    EvpPlayer players[EVT_MAX_PLAYERS];
    const int count=EvpPlayers(g_eventsGame,players);
    uint32_t player=0;
    for (int i=0;i<count;++i)
    {
        const HfnPulsePlayer p={players[i].peer,players[i].player,players[i].avatar};
        if (p.peer!=credit->peer) continue;
        if (player || !HfnPulsePlayerMatches(credit,retained,&p)) return 0;
        player=p.player;
    }
    return player;
}

static HfnPulseCredit CsNsPulseOriginalCredit(const CsPulse* p)
{
    return (HfnPulseCredit){p->source,p->shooter.entity,p->peer};
}

static int CsNsPulseSource(const CsPulse* p,const HfMod* mod,uint32_t type)
{
    if (!p->creditedPlayer || !p->sourceBirth || !p->shooter.incarnation ||
        !type || type>=EXP_VANILLA+EXP_MAX_NEW ||
        CsTrackedNativeActor(p->field.world,p->source)!=p->sourceBirth ||
        CsTrackedNativeActor(p->field.world,p->shooter.entity)!=p->shooter.incarnation ||
        CsNsPublishedGeneration(type,mod)!=p->generation) return 0;
    const HfnPulseCredit credit=CsNsPulseOriginalCredit(p);
    return credit.peer ? CsNsPulsePlayer(&credit,p->creditedPlayer)==p->creditedPlayer :
        CsNsProjectileSoloPlayer(credit.source,credit.owner,p->creditedPlayer)==p->creditedPlayer;
}

/* Only after the original births and peer have been rechecked: a vanished
 * entity becomes the engine's no-entity tag, not the peer's newest avatar. */
static int CsNsPulseEntity(uint32_t original,unsigned flag,uint32_t* entity,uint32_t* detached)
{
    const GameFunction* d=&kBhvFunctions[F_DESCRIPTOR];
    const uintptr_t fn=g_eventsGame+d->rva;
    if (!PinMatches(fn,d->pin,sizeof d->pin)) return 0;
    const uint8_t* descriptor=((const uint8_t* (*)(uint32_t))fn)(original);
    if (!descriptor)
    {
        *entity=g_csNsPulseEngine.noEntity;
        *detached|=flag;
        return 1;
    }
    uint32_t named=0;
    if (SafeRead((uintptr_t)descriptor+8u,&named,sizeof named) || named!=original) return 0;
    *entity=original;
    return 1;
}

static int CsNsPulseNativeCredit(const CsPulse* proof,HfnPulseCredit* credit,uint32_t* detached)
{
    *credit=CsNsPulseOriginalCredit(proof);
    *detached=0;
    if (!CsNsPulseEntity(proof->source,1,&credit->source,detached)) return 0;
    if (proof->source==proof->shooter.entity)
    {
        credit->owner=credit->source;
        if (*detached&1) *detached|=2;
        return credit->peer || !*detached;
    }
    return CsNsPulseEntity(proof->shooter.entity,2,&credit->owner,detached) &&
        (credit->peer || !(*detached&2u));
}

static int CsNsPulseRawOwnerCurrent(const CsPulse* p)
{
    return !p->indirectOwner.entity ||
        CsTrackedNativeActor(p->field.world,p->indirectOwner.entity)==p->indirectOwner.incarnation;
}

static int CsNsPulseCanContinue(const CsEffect* e)
{
    return CsOnGameThread() && CsLifecycleAllowed() && !ModGone(e->owner) &&
        CsNsPulseRawOwnerCurrent(&e->pulse) && CsNsPulseTarget(e->world,CsEffectTarget(e),&e->pulse) &&
        CsNsPulseSource(&e->pulse,e->owner,(uint32_t)e->contact.source) && CsNsPulseDamage(e->owner,e->pulse.damage);
}

static int CsNsPulseRoom(void* opaque)
{
    const CsNsPulseContext* c=opaque;
    uintptr_t queues=0;
    uint32_t count=0;
    return EvpPtr(g_eventsGame+0x347cf38u,&queues) && queues==c->queues &&
        !SafeRead(queues+0x201120u,&count,sizeof count) && count<4096u;
}

static int CsNsPulseCurrent(void* opaque)
{
    const CsNsPulseContext* c=opaque;
    const CsEffect* e=c->effect;
    HfnPulseCredit credit;
    uint32_t detached;
    if (!CsNsPulseCanContinue(e) || !CsNsPulseNativeCredit(&e->pulse,&credit,&detached) || detached!=c->detached ||
        credit.source!=c->native.source || credit.owner!=c->native.owner || credit.peer!=c->native.peer) return 0;
    AcquireSRWLockShared(&g_csLock);
    const int active=e->world==g_csInstanceWorld && !g_csMetadata[e->id-1].retiring &&
        HfsActive(&g_cs,CsEffectTarget(e),e->id,c->now);
    ReleaseSRWLockShared(&g_csLock);
    return active;
}

/* The stock periodic worker prefers the exact health zone matching the receiver
 * group tag. Only an explicit absence of that tag uses the same unit's root. */
static int CsNsPulseZone(uintptr_t receiver,CsPulse* pulse)
{
    const uintptr_t entry=g_eventsGame+0x507920u;
    if (!ApiCodeMatches(entry,"48 83 EC 28 4C 8B D1 48 85 C9 75 07 33 C0 48 83 C4 28 C3")) return 0;
    const uintptr_t settings=((uintptr_t (*)(uintptr_t))entry)(receiver);
    if (!settings) return 0;
    for (unsigned i=0;i<38;++i)
    {
        const uintptr_t row=settings+i*0x228u;
        uint32_t tag;
        if (SafeRead(row+0x268u,&tag,sizeof tag)) return 0;
        if (tag==pulse->group) return !SafeRead(row+0x3d0u,&pulse->actorName,sizeof pulse->actorName);
    }
    pulse->root=1;
    return 1;
}

static int CsNsPulsePose(const HfMod* mod,const CsPulse* p,HfnPulseInput* in)
{
    if (p->root)
    {
        in->actor=UINT32_MAX;
        const float* (*root)(uint32_t,int32_t)=(const float* (*)(uint32_t,int32_t))ApiFunction((HfMod*)mod,"UnitNodeWorldPosition");
        const float* point=root ? root(p->unit,0) : NULL;
        return point && !SafeRead((uintptr_t)point,in->position,sizeof in->position);
    }
    in->actor=g_csNsPulseEngine.actorByName(p->unit,p->actorName,NULL);
    if (in->actor==UINT32_MAX) return 0;
    _Alignas(16) float position[4]={NAN,NAN,NAN,NAN},rotation[4]={NAN,NAN,NAN,NAN};
    g_csNsPulseEngine.position(in->actor,position);
    g_csNsPulseEngine.rotation(in->actor,rotation);
    memcpy(in->position,position,sizeof in->position);
    memcpy(in->rotation,rotation,sizeof in->rotation);
    return 1;
}

static void CsNsPulseEmit(const CsEffect* effect,double now,float* carry)
{
    CsNsPulseContext c={.effect=effect,.now=now};
    const CsPulse* p=&effect->pulse;
    HfnPulseInput in={.target=effect->contact.recipient,.unit=p->unit,.damage=p->damage,.scale=p->scale,
        .emptyEntity=g_csNsPulseEngine.noEntity};
    if (!g_csNsPulseEngine.work.init || !EvpPtr(g_eventsGame+0x347cf38u,&c.queues) ||
        !CsNsPulseCanContinue(effect) || !CsNsPulseNativeCredit(p,&c.native,&c.detached) ||
        SafeRead(g_eventsGame+0x213e830u,&in.material,sizeof in.material) || !CsNsPulsePose(effect->owner,p,&in)) return;
    in.credit=c.native;
    in.detached=c.detached;
    in.soloZero=!p->peer; /* CsNsPulseCanContinue reverified the admitted zero-proof. */
    (void)HfnPulseProduce(c.queues,&g_csNsPulseEngine.work,&c,&in,carry);
}

static int CsNsPulseEngineCode(uintptr_t exe,uintptr_t fn)
{
    MEMORY_BASIC_INFORMATION mbi;
    return fn>=exe && VirtualQuery((const void*)fn,&mbi,sizeof mbi)==sizeof mbi &&
        (uintptr_t)mbi.AllocationBase==exe && mbi.State==MEM_COMMIT && mbi.Type==MEM_IMAGE &&
        (mbi.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)) &&
        !(mbi.Protect&(PAGE_GUARD|PAGE_NOACCESS));
}

static int CsNsPulseBindPose(uintptr_t game,uintptr_t exe)
{
    uintptr_t units=0,actor=0,byName=0,pos=0,rot=0;
    if (!ActBytes(game+0x69485fu,"41ffd14c8b05cf1ac902",0x69485fu) ||
        !ActBytes(game+0x694875u,"41ff50504c8b05b81ac902",0x694875u) ||
        !ActBytes(game+0x69488au,"41ff5058f3440f108d0c010000",0x69488au) ||
        !EvpPtr(game+0x3326310u,&units) || units!=exe+0x27cd4c0u ||
        !EvpPtr(units+0x10u,&byName) || byName!=exe+0x799de0u ||
        !ActBytes(byName,"48896c2420564881ec80000000498bf08bea",0) ||
        !EvpPtr(game+0x3326338u,&actor) || !EvpPtr(actor+0x50u,&pos) || !EvpPtr(actor+0x58u,&rot) ||
        pos==rot || !CsNsPulseEngineCode(exe,pos) || !CsNsPulseEngineCode(exe,rot)) return 0;
    g_csNsPulseEngine.actorByName=(uint32_t (*)(uint32_t,uint32_t,uint32_t*))byName;
    g_csNsPulseEngine.position=(void (*)(uint32_t,float*))pos;
    g_csNsPulseEngine.rotation=(void (*)(uint32_t,float*))rot;
    return 1;
}

static int CsNsPulseEnable(void)
{
    if (g_csNsPulseEngine.work.init) return 1;
    const uintptr_t game=g_eventsGame,exe=(uintptr_t)GetModuleHandleW(NULL);
    if (!game || !exe || strcmp(g_build,"25480438") ||
        !ActBytes(game+0x606e80u,"4883ec084c8bd233c0488b15d8f5d102",0x606e80u) ||
        !ActBytes(game+0x12a1210u,"405357415641574883ec28443b0d66351e02",0x12a1210u) ||
        !ActBytes(game+0x12a15e0u,"448944241848894c2408535556574154415541564157",0x12a15e0u) ||
        !ActBytes(game+0x12a24fbu,"8b0587221e02413986800000007413",0x12a24fbu) ||
        !ActBytes(game+0x12a2538u,"3b054a221e0274138bc8e8a975d3ff",0x12a2538u) ||
        !ActBytes(game+0x12a258eu,"488b460849898610010000",0x12a258eu) ||
        SafeRead(game+0x3484788u,&g_csNsPulseEngine.noEntity,sizeof(uint32_t)) ||
        !ActBytes(game+0x129dc30u,"48895c2408574883ec3033c00f57c00f1102498bf8488bda",0x129dc30u) ||
        !ApiCodeMatches(game+HFBS_PRODUCE,"48 89 5c 24 08 48 89 6c 24 10 48 89 74 24 20 57 41 54 41 55 41 56 41 57") ||
        !CsNsPulseBindPose(game,exe)) return 0;
    g_csNsPulseEngine.avatar=(uint32_t* (*)(uint64_t,uint32_t*,uint64_t))(game+0x606e80u);
    g_csNsPulseEngine.credit=(HfnPulseCredit* (*)(uint64_t,HfnPulseCredit*,uint32_t,uint32_t,uint64_t))(game+0x12a1210u);
    g_csNsPulseEngine.work=(HfnPulseWork){CsNsPulseCurrent,CsNsPulseRoom,
        (void (*)(uint64_t,void*,uint32_t,uint32_t,uint64_t,void*,uint64_t))(game+0x12a15e0u),
        (float* (*)(uint64_t,float*,void*))(game+0x129dc30u),
        (void (*)(uint64_t,float*,void*,uint32_t))(game+HFBS_PRODUCE)};
    return 1;
}

static void CsNsPulseRememberOrigin(CsNsOrigin* origin)
{
    if (!origin->ownerBirth || !origin->sourceBirth || !CsNsSourceBound(origin->source) || !CsNsPulseEnable()) return;
    const HfnPulseCredit expected={origin->request.source,origin->request.owner,origin->request.creditor};
    if (!expected.peer)
    {
        origin->creditedPlayer=CsNsProjectileSoloPlayer(expected.source,expected.owner,0);
        return;
    }
    const uint32_t player=CsNsPulsePlayer(&expected,0);
    uint32_t avatar=0;
    HfnPulseCredit credit={0};
    if (player && g_csNsPulseEngine.avatar(0,&avatar,expected.peer)==&avatar && avatar==expected.owner &&
        g_csNsPulseEngine.credit(0,&credit,expected.source,avatar,expected.peer)==&credit &&
        credit.source==expected.source && credit.owner==expected.owner && credit.peer==expected.peer)
        origin->creditedPlayer=player;
}

static void CsNsPulseRememberIndirect(CsNsOrigin* origin,const HfnqIndirect* accepted)
{
    if (origin->ownerBirth!=accepted->ownerBirth || origin->sourceBirth!=accepted->sourceBirth ||
        !CsNsSourceBound(origin->source) || !CsNsPulseEnable()) return;
    const HfniCredit raw={origin->request.source,origin->request.owner,origin->request.creditor};
    HfniCredit native={0};
    if (HfniResolve(&raw,accepted->avatar,g_csNsPulseEngine.credit,&native))
    {
        origin->creditedPlayer=accepted->player;
        origin->nativeCaller=(HfsTarget){native.owner,accepted->avatarBirth};
    }
}

static int CsNsPulseProof(const CsNativeProfileScope* scope,HfMod* mod,CsPulse* out)
{
    const HfnvField* field=scope->field;
    const CsNsOrigin* origin=CsNsReceiptOf(field);
    /* The checked native drain attests this borrowed world and receipt on either side
     * of eligibility. Read the facts here without entering lifecycle or observing time again. */
    if (!origin || !CsOnGameThread() || !CsNsOriginFactsCurrent(origin,field->serial,scope->world) ||
        !origin->projectile || (origin->owner && origin->owner!=mod)) return 0;
    *out=(CsPulse){.field=field->key,.generation=field->generation,.peer=origin->request.creditor,
        .source=origin->request.source,.sourceBirth=origin->sourceBirth,.creditedPlayer=origin->creditedPlayer,
        .shooter={origin->request.owner,origin->ownerBirth}};
    if (origin->nativeCaller.entity)
    {
        out->indirectOwner=out->shooter;
        out->shooter=origin->nativeCaller;
    }
    return CsNsPulseRawOwnerCurrent(out) && CsNsPulseSource(out,mod,field->source);
}

static int CsNsPulseStage(const void* borrowed,HfMod* mod,const HfStatusNativePulse* requested,CsPulse* out)
{
    const CsNativeProfileScope* scope=borrowed;
    CsPulse pulse;
    CsNsLiveReceiver receiver;
    HfStatusReceiverProfile profile;
    ActHealth health;
    if (!CsNsPulseProof(scope,mod,&pulse) || !CsNsPulseDamage(mod,requested->damage_type) ||
        !CsNsLiveReceiverOf(scope,&receiver) || !CsNsReadReceiverGroups(&receiver,&profile) ||
        requested->group_index>=profile.group_count || !ActHealthOf(g_eventsGame,scope->target.entity,&health) ||
        !health.resource || health.unit!=receiver.unit) return 0;
    const HfStatusReceiverGroup* group=profile.groups+requested->group_index;
    if (!group->tag || requested->descriptor_index>=group->descriptor_count) return 0;
    pulse.damage=requested->damage_type;
    pulse.group=group->tag;
    pulse.scale=group->descriptors[requested->descriptor_index].damage_multiplier;
    pulse.unit=health.unit;
    pulse.resource=health.resource;
    if (!isfinite(pulse.scale) || pulse.scale<=0.f || !CsNsPulseTarget(scope->world,scope->target,&pulse) ||
        !CsNsPulseZone(receiver.record,&pulse)) return 0;
    *out=pulse;
    return 1;
}
