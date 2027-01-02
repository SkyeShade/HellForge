// SPDX-License-Identifier: GPL-3.0-or-later
/* Production field receipt, borrowed API, pulse selection, clock and emitter.
 * Only the game-owned receiver/health records and callable routines are fixtures. */
#undef NDEBUG
#define HF_NATIVE_FIELD_SOURCE_TEST_ENTRY PriorNativeFieldFixture
#define SafeRead FixtureFieldRead
#define EvpPtr FixtureFieldPointer
#define ActHealth FixtureFieldHealth
#include "native_status_volume_source_test.c"
#undef ActHealth
#undef EvpPtr
#undef SafeRead
#undef HF_NATIVE_FIELD_SOURCE_TEST_ENTRY

#define HFNS_RECEIVERS 0x03326620u
#define EVT_MAX_PLAYERS 4
#define DMG_VANILLA 650u
#define HFBS_PRODUCE 0x129DD30u
#define LC_DAMAGE 3

static HfMod unrelated={"fixture.unrelated",0,0,0};
static const HfsTarget pulseTarget={11,100};
static const uint32_t launcher=639, originalOwner=596, pulseUnit=51;
static const uint64_t targetResource=UINT64_C(0x1122334455667788);
static uint8_t receiverOutput[0xdd8u], receiverOwner[32], receiverManager[0x12e0u];
static uintptr_t receiverList[1], fakeQueues=(uintptr_t)0x22000u;
static unsigned targetOwned=1, callbackHits, initialized, produced, sourceStillPresent=1;
static double fixtureNow=2.0;

typedef struct ActHealth { uint64_t resource; uint32_t unit,owned,life; int32_t health; } ActHealth;
typedef struct Damage { uint32_t id; HfMod* mod; HfDamageInfo* row; } Damage;
static HfDamageInfo pulseDamage={.id=DMG_VANILLA,.standard_damage=1000,.durable_damage=1000};
static Damage g_damages[]={{DMG_VANILLA,&mod,&pulseDamage}};
static const uint32_t g_damageCount=1;
static int LiveTomb(uint32_t kind,uint32_t index) { assert(kind==LC_DAMAGE && !index); return 0; }
static uintptr_t ApiDamageRow(uint32_t id) { return id==DMG_VANILLA ? (uintptr_t)&pulseDamage : 0; }

static int ActHealthOf(uintptr_t game,uint32_t e,ActHealth* h)
{
    if (game!=g_eventsGame || e!=pulseTarget.entity) return 0;
    *h=(ActHealth){targetResource,pulseUnit,targetOwned,0,100};
    return 1;
}
static uint64_t EvpEntityResource(uintptr_t game,uint32_t e,uint32_t* unit)
{
    if (game!=g_eventsGame || e!=pulseTarget.entity) return 0;
    if (unit) *unit=pulseUnit;
    return targetResource;
}
typedef struct EvpPlayer { uint64_t peer; uint32_t player,avatar; } EvpPlayer;
static int EvpPlayers(uintptr_t game,EvpPlayer* players)
{
    assert(game==g_eventsGame);
    players[0]=(EvpPlayer){9,31,originalOwner};
    return 1;
}
static uint32_t CsNsProjectileSoloPlayer(uint32_t s,uint32_t o,uint32_t p)
{ (void)s;(void)o;(void)p;return 0; } /* this fixture's ordinary shot is already credited */
static int CsNsIndirectCaller(const HfmadExplosion* r,uint64_t w,HfnqIndirect* p)
{ (void)r;(void)w;(void)p;return 0; }
static uint64_t CsTrackedNativeActor(uint64_t w,uint32_t entity)
{
    if (w!=world) return 0;
    return entity==launcher ? 301u : (entity==originalOwner ? 302u : 0u);
}

static int EvpPtr(uintptr_t address,uintptr_t* out)
{
    if (address==g_eventsGame+0x347cf38u) *out=fakeQueues;
    else if (address==g_eventsGame+0x03326620u) *out=(uintptr_t)receiverManager;
    else if (address==(uintptr_t)receiverManager+0x12d8u) *out=(uintptr_t)receiverList;
    else if (address==(uintptr_t)receiverList) *out=receiverList[0];
    else return FixtureFieldPointer(address,out);
    return *out!=0;
}
static int SafeRead(uintptr_t address,void* out,size_t n)
{
    if (address==fakeQueues+0x201120u || address==g_eventsGame+0x213e830u)
    {
        const uint32_t value=address==fakeQueues+0x201120u ? 0u : 7u;
        assert(n==sizeof value);
        memcpy(out,&value,n);
        return 0;
    }
    return FixtureFieldRead(address,out,n);
}

static uint32_t fixtureZone[0x8400u/sizeof(uint32_t)];
static uintptr_t HealthSettings(uintptr_t record)
{
    assert(record==(uintptr_t)receiverOwner && g_csInRule);
    return (uintptr_t)fixtureZone;
}
static int ApiCodeMatches(uintptr_t p,const char* match)
{ assert(match);return p==(uintptr_t)HealthSettings; }
static int ActBytes(uintptr_t p,const char* match,uint32_t rva)
{ (void)p;(void)match;(void)rva;return 0; }
static uintptr_t ApiFunction(HfMod* m,const char* name) { (void)m;(void)name;return 0; }

static uint8_t fixtureSourceDesc[16],fixtureOwnerDesc[16];
static const uint8_t* Descriptor(uint32_t e)
{
    if (e==launcher) return sourceStillPresent ? fixtureSourceDesc : NULL;
    return e==originalOwner ? fixtureOwnerDesc : NULL;
}
typedef struct GameFunction { uintptr_t rva; uint8_t pin[5]; } GameFunction;
enum { F_DESCRIPTOR };
static GameFunction kBhvFunctions[1];
static int PinMatches(uintptr_t p,const uint8_t* pin,size_t size)
{ return p==(uintptr_t)Descriptor && pin==kBhvFunctions[0].pin && size==5; }
typedef struct MEMORY_BASIC_INFORMATION { void* AllocationBase;unsigned State,Type,Protect; } MEMORY_BASIC_INFORMATION;
enum { MEM_COMMIT=0x1000,MEM_IMAGE=0x1000000,PAGE_EXECUTE=16,PAGE_EXECUTE_READ=32,
    PAGE_EXECUTE_READWRITE=64,PAGE_EXECUTE_WRITECOPY=128,PAGE_GUARD=256,PAGE_NOACCESS=1 };
static size_t VirtualQuery(const void* p,MEMORY_BASIC_INFORMATION* m,size_t n) { (void)p;(void)m;(void)n;return 0; }
static void* GetModuleHandleW(const wchar_t* module) { (void)module;return NULL; }

#define CsNsReadReceiverGroups CsNsRawReceiverGroups
#include "../native_status_receiver_profile.c"
#undef CsNsReadReceiverGroups
/* The native settings getter is not called in the fixture. Its bound receiver
 * identity and the byte decoder are production code, using the stock layout. */
static unsigned char fixtureGroup[HFNP_GROUP_STRIDE];
static int CsNsReadReceiverGroups(const CsNsLiveReceiver* live,HfStatusReceiverProfile* out)
{
    assert(live->record==(uintptr_t)receiverOwner && live->unit==pulseUnit && live->groups==1);
    return HfnpDecode(fixtureGroup,sizeof fixtureGroup,live->groups,out);
}
static int FixtureProfile(const void* borrowed,HfStatusReceiverProfile* out)
{
    CsNsLiveReceiver live;
    return CsNsLiveReceiverOf(borrowed,&live) && CsNsReadReceiverGroups(&live,out);
}
#include "../native_status_indirect_owner.h"
#include "../native_status_pulse_runtime.c"

static uint32_t* RosterAvatar(uint64_t unused,uint32_t* out,uint64_t peer)
{ assert(!unused && peer==9);*out=originalOwner;return out; }
static HfnPulseCredit* OriginalCredit(uint64_t unused,HfnPulseCredit* out,uint32_t source,uint32_t owner,uint64_t peer)
{
    assert(!unused && source==launcher && owner==originalOwner && peer==9);
    *out=(HfnPulseCredit){source,owner,peer};
    return out;
}
static uint32_t Actor(uint32_t unit,uint32_t name,uint32_t* ignored)
{ assert(unit==pulseUnit && name==33 && !ignored);return 6; }
static void Position(uint32_t actor,float* out)
{ assert(actor==6);out[0]=1;out[1]=2;out[2]=3;out[3]=0; }
static void Rotation(uint32_t actor,float* out)
{ assert(actor==6);out[0]=0;out[1]=0;out[2]=0;out[3]=1; }

static void InitHit(uint64_t queues,void* hit,uint32_t kind,uint32_t flags,uint64_t attribution,void* input,uint64_t pose)
{
    const HfnPulseCredit* credit=(const HfnPulseCredit*)(uintptr_t)attribution;
    const HfnPulseActor* actor=input;
    assert(!g_csInRule && queues==fakeQueues && kind==2 && !flags && pose);
    assert(credit->source==(sourceStillPresent ? launcher : UINT32_MAX) && credit->owner==originalOwner && credit->peer==9);
    assert(actor->actor==6 && actor->damage==DMG_VANILLA && actor->unit==pulseUnit && actor->material==7);
    HfnPulseSetU32(hit,0,kind);
    HfnPulseSetU32(hit,0x20,pulseTarget.entity);
    HfnPulseSetU32(hit,0x80,credit->source);
    if (!sourceStillPresent) HfnPulseSetU32(hit,0x84,0x7fff);
    HfnPulseSetU32(hit,0x100,credit->owner);
    memcpy((char*)hit+0x110,&credit->peer,sizeof credit->peer);
    HfnPulseSetF32(hit,0x98,(float)pulseDamage.standard_damage);
    ++initialized;
}
static float* Values(uint64_t unused,float* out,void* hit)
{
    assert(!unused && HfnPulseF32(hit,0x98)==500.f && HfnPulseF32(hit,0xf8)==.25f && ((unsigned char*)hit)[0x14]==1);
    out[0]=HfnPulseF32(hit,0x98)*HfnPulseF32(hit,0xf8);
    out[1]=out[0];
    return out;
}
static void Produce(uint64_t queues,float* values,void* hit,uint32_t flags)
{
    assert(!g_csLock && !g_csInRule && queues==fakeQueues && !flags && values[0]==125.f &&
        HfnPulseU32(hit,0x20)==pulseTarget.entity && HfnPulseU32(hit,0x100)==originalOwner);
    ++produced;
    CsEffectsAtNativeUpdate(); /* the taken lease/cadence must prevent a second emit */
}
static int PulseClock(uint64_t* w,double* t) { *w=world;*t=fixtureNow;return 1; }
static int PulseRecipient(uint64_t w,HfsTarget who)
{ return w==world && HfsSame(who,pulseTarget); }

static const HfStatusNativePulse selection={sizeof selection,DMG_VANILLA,0,0,HF_STATUS_NATIVE_PULSE_FIRST};
static int BorrowedEligible(HfMod* author,const HfStatusContact* contact,void* unused)
{
    (void)unused;
    ++callbackHits;
    assert(author==&mod && g_csInRule && !CsLifecycleAllowed() && !g_csLock && contact->recipient==pulseTarget.entity);
    assert(!CsNsCurrentReceipt(g_csBorrowedProfile.profile.scope ? ((const CsNativeProfileScope*)g_csBorrowedProfile.profile.scope)->field : NULL));
    assert(!CsNativeVolumeBorn(&g_csNsState,world,424,101,200).incarnation);
    HfStatusReceiverProfile profile={.size=sizeof profile};
    const HfStatusContact copy=*contact;
    assert(!ApiStatusReceiverProfile(author,&copy,&profile) &&
        !ApiSelectNativeStatusPulse(author,&copy,&selection) && !ApiSelectNativeStatusPulse(&unrelated,contact,&selection));
    assert(ApiStatusReceiverProfile(author,contact,&profile) && profile.groups[0].tag==14 &&
        profile.groups[0].descriptors[0].category==7 && profile.groups[0].descriptors[0].damage_multiplier==.5f);
    return ApiSelectNativeStatusPulse(author,contact,&selection);
}

static int PulseContact(void)
{
    const HfnvReceiverEntry entry[]={{pulseTarget.entity,0}};
    const HfnvReceivers rs={(uintptr_t)receiverOutput,1,UINT32_MAX,entry,1,NULL};
    const uintptr_t output=(uintptr_t)receiverOutput+0xb30u;
    HfnvFrame frame={0};
    HfnvQuery query={0};
    assert(CsNativeVolumeFrame(&g_csNsState,world,&frame) && HfnvOpen(&frame,&query,output,&rs,pulseTarget));
    HfnvAccepted(&frame,&query,output,45,1.f,1);
    assert(CsNativeVolumeJoin(&g_csNsState,&frame));
    const unsigned count=CsNativeVolumeDrain(&g_csNsState,&frame,&query,output,&rs,pulseTarget,CsNsCurrentReceipt);
    CsNativeVolumeEnd(&g_csNsState,&frame);
    return count;
}

static void SetupReceiver(void)
{
    const float scale=.5f;
    W32(receiverOwner+8,pulseTarget.entity);
    W32(receiverOwner+12,pulseUnit);
    W32(receiverOutput+4,1);
    receiverList[0]=(uintptr_t)receiverOwner;
    W32(fixtureGroup,14);
    W32(fixtureGroup+offsetof(HfStatusEffectReceiver,entry_0_type),7);
    memcpy(fixtureGroup+offsetof(HfStatusEffectReceiver,entry_0_damage_multiplier),&scale,sizeof scale);
    fixtureZone[0x268u/4]=14;
    fixtureZone[0x3d0u/4]=33;
}
static uint32_t SetupField(void)
{
    const HfMod* modset[]={&mod};
    g_eventsGame=(uintptr_t)HealthSettings-0x507920u;
    kBhvFunctions[0].rva=(uintptr_t)Descriptor-g_eventsGame;
    W32(fixtureSourceDesc+8,launcher);
    W32(fixtureOwnerDesc+8,originalOwner);
    g_csNsPulseEngine=(CsNsPulseEngine){
        .work={CsNsPulseCurrent,CsNsPulseRoom,InitHit,Values,Produce},
        .avatar=RosterAvatar,.credit=OriginalCredit,.actorByName=Actor,
        .position=Position,.rotation=Rotation,.noEntity=UINT32_MAX
    };
    g_csWorldClock=PulseClock;
    g_csNativeAreaRecipientValid=PulseRecipient;
    g_csNativeProfileRead=FixtureProfile;
    g_csNativePulseStage=CsNsPulseStage;
    g_csNativePulseEmit=CsNsPulseEmit;
    SetupReceiver();
    g_callingMod=&mod;
    g_modsSettingUp=1;
    HfStatusDef definition={.size=sizeof definition,.name="fixture-pulse",.title="fixture",.duration=.5f,.eligible=BorrowedEligible};
    const uint32_t id=ApiRegisterStatus(&mod,&definition);
    const HfExplosion explosion={.size=sizeof explosion,.base=28};
    const HfNativeStatusField field={.size=sizeof field,.radius=40,.seconds=11.5f};
    assert(ApiAddNativeFieldExplosion(&mod,&explosion,&field)==424);
    g_modsSettingUp=0;
    g_callingMod=NULL;
    assert(id && CsCommitOwners(NULL,0,modset,1));
    assert(HfsBind(&g_cs,(HfsKey){HF_STATUS_BIND_NATIVE_AREA,424,0},&mod,id,1000.f,0));
    g_csExclusiveMask=1u<<HF_STATUS_BIND_NATIVE_AREA;
    authored=g_explosions[1].nativeField;
    assert(CsNsSourceBound(424));
    manager=(uintptr_t)arena;
    rowPtr=(uintptr_t)row;
    W32(arena+0x48008,1);
    W32(arena+0x12003c,45);
    W32(queueMem+HFMAD_KICKED_COUNT,1);
    const HfmadExplosion req={{1,2,3},424,launcher,originalOwner,9};
    memcpy(queueMem+HFMAD_REQUEST_BASE,&req,sizeof req);
    CsNsOrigin origin={0};
    assert(CsNsBegin(HFMAD_GATHER_RETURN,queueMem,(uintptr_t)queueMem+HFMAD_REQUEST_BASE,&origin));
    HfnqState admitted={0};
    HfnqSync(&admitted,world,(uintptr_t)queueMem,0);
    HfnqAppend(&admitted,0,1,&req,&req,NULL);
    assert(HfnqOpen(&admitted,1));
    origin.projectile=HfnqTake(&admitted,0,&origin.request,NULL);
    HfnqClose(&admitted,0);
    assert(origin.projectile);
    origin.ownerBirth=CsTrackedNativeActor(world,originalOwner);
    origin.sourceBirth=CsTrackedNativeActor(world,launcher);
    CsNsPulseRememberOrigin(&origin);
    assert(origin.creditedPlayer==31);
    g_csNsCreateOriginal=CreateAuthored;
    expectedAuthoredCredit=req.creditor;
    expectedAuthoredSource=req.source;
    CsNsFieldPlan planned;
    assert(CsNsPlanField(&origin,&authored.spec,&planned) && CsSlotsHaveNamed(&planned.choices));
    CsNsSpawnAuthored(&origin);
    assert(calls==1 && g_cs.areaCount==1 && g_csNsState.fields[0].zeroOnly);
    return id;
}

int main(void)
{
    g_csNsCreateInstalled=1;
    const uint32_t effect=SetupField();
    const HfStatusContact outside={.size=sizeof outside,.kind=HF_STATUS_BIND_NATIVE_AREA};
    assert(!ApiSelectNativeStatusPulse(&mod,&outside,&selection));
    const CsNsOrigin valid=g_csNsReceipts[0];
    ++g_csNsReceipts[0].generation; /* Wrong receipt generation cannot enter the author rule. */
    assert(!PulseContact() && !callbackHits && !g_csEffectCount);
    g_csNsReceipts[0]=valid;
    g_csNsReceipts[0].projectile=0; /* An authored field may live with no proven damage origin. */
    assert(!PulseContact() && callbackHits==1 && !g_csEffectCount);
    g_csNsReceipts[0]=valid;
    targetOwned=0;
    assert(!PulseContact() && callbackHits==2 && !g_csEffectCount);
    targetOwned=1;
    if (!PulseContact())
    {
        fputs("RED: actual Stage refused a current borrowed native field during the eligibility callback\n",stderr);
        return 1;
    }
    assert(callbackHits==3 && g_csEffectCount==1 && !initialized && !produced);
    assert(HfsActive(&g_cs,pulseTarget,effect,fixtureNow));
    fixtureNow=2.125;
    CsEffectsAtNativeUpdate();
    assert(!produced);
    fixtureNow=2.25;
    CsEffectsAtNativeUpdate();
    assert(initialized==1 && produced==1);
    assert(PulseContact());
    W32(arena+HFNS_COUNT,0);
    CsNsRetireVanished();
    assert(!g_cs.areaCount && !g_csNsState.fields[0].key.incarnation);
    sourceStillPresent=0;
    fixtureNow=2.5;
    CsEffectsAtNativeUpdate();
    assert(initialized==2 && produced==2); /* accepted tail survives field and launcher removal */
    fixtureNow=2.75;
    CsEffectsAtNativeUpdate();
    assert(produced==2 && !g_csEffectCount);
    puts("Production borrowed Stage/Emit: correct scoped receipt, rejection, native pulse, no reentry, exact expiry");
    return 0;
}
