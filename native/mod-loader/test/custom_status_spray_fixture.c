// SPDX-License-Identifier: GPL-3.0-or-later
#define main PriorStatusLoaderFixture
#include "custom_status_loader_fixture.c"
#undef main
#include <stdbool.h>
#include <stdint.h>

typedef int LONG;
#define REG_TABLES 0u
#define REG_SPRAY_WEAPON 315u
#define REG_SPRAY_WEAPON_STRIDE 224u
#define REG_SPRAY_DAMAGE_AT 200u
#define HFBS_PRODUCE 0x129dd30u
#define F_DESCRIPTOR 0
typedef struct GameFunction { unsigned rva; uint8_t pin[4]; } GameFunction;
typedef struct Weapon { uint64_t entity; HfMod* mod; int state, tomb; } Weapon;
typedef struct OwnedTable { unsigned stride, next, end; } OwnedTable;
typedef void (*CsBlastStatusProduceFn)(uint64_t,float*,uint8_t*,uint32_t);
static const GameFunction kBhvFunctions[]={{0,{0}}};
static Weapon g_weapons[4];
static int g_weaponCount;
static const uint64_t donor = UINT64_C(0x81234567deadbeef), copy = UINT64_C(0x91234567deadbeef);
static const struct Content { uint32_t kind; const char* name; uint64_t id; } kSdkContent[] =
    {{HF_KIND_ENTITY,"stock",UINT64_C(0x81234567deadbeef)}};
static uint8_t tables[32+46*16+24*224];
static char* g_build = "25480438";
static int g_fired[32], g_csBlastEnabled=1, g_csAreaNativeSpawns=1;
static uintptr_t g_eventsGame = 1;
static unsigned starts, ends, forwarded, admitted = 1;
static uint64_t liveKey;
static double timeValue = 1;
static HfMod author = {"fixture.spray",0,0,0}, other={"fixture.other",0,0,0}, editor={"fixture.editor",1,0,0};
static LONG InterlockedCompareExchange(volatile LONG* p,LONG a,LONG b) { LONG v=*p; if(v==b)*p=a; return v; }
static LONG InterlockedExchange(volatile LONG* p,LONG a) { LONG v=*p; *p=a; return v; }
static uint8_t* EntityState(void) { return tables; }
static int SafeRead(uintptr_t p,void* dest,size_t n) { if(!p)return 1; memcpy(dest,(const void*)p,n); return 0; }
#include "../custom_status_slot_witness.h"
static CsStatusWitness* g_csStatusWitness;
static uint8_t* StatePointer(uint8_t* s,uint32_t off) { assert(s==tables && off==8*315); return tables+32; }
static uint32_t SlotsOf(uint32_t c) { assert(c==315); return 46; }
static OwnedTable* OwnedTableOf(uint32_t c, uint8_t* t) { assert(c==315 && t==tables+32); return NULL; }
static int RecordsFit(unsigned n,unsigned stride,uint64_t bytes) { return bytes==(uint64_t)n*stride; }
static int DamageUsable(uint32_t type) { return type==14; }
static int EvpAlive(uint32_t entity) { return entity==23; }
static uint64_t EvpEntityResource(uintptr_t game,uint32_t entity,uint32_t* unit) { assert(game && entity==23 && !unit); return liveKey; }
static int CsBlastStatusRecipientOf(uint64_t world,uint32_t id,HfsTarget* target)
{ *target=(HfsTarget){id,100};return FixtureRecipient(world,*target); }
static int Clock(uint64_t* world,double* now) { *world=42; *now=timeValue; return 1; }
static int CsStatusAdmissionInstall(uintptr_t game) { return !!game; }
static int CsStatusAttachCall(uintptr_t game,uintptr_t site,const uint8_t* bytes,uintptr_t wrapper,const uint8_t* setup,size_t size)
{ return game && site && bytes && wrapper && !setup && !size; }
static int PinMatches(uintptr_t site,const uint8_t* bytes,size_t size) { return site && bytes && size; }
static void Deliver(HfEvent evt) { assert(evt==HF_EVENT_MODS_CHANGED); }
#include "../custom_status_spray.c"

static void Native(uint64_t combat,float* vals,uint8_t* hit,uint32_t stock)
{
    assert(combat==17 && vals && *vals==3.f && hit && stock==0);
    ++forwarded;
    if (admitted && g_csStatusWitness && g_csStatusWitness->hit==hit)
    { g_csStatusWitness->seen=true; CsApplyWitness(g_csStatusWitness); }
}
static void Pulse(uint32_t recipient)
{
    uint8_t hit[0x100]={0}; const unsigned weapon=23;
    memcpy(hit+0x20,&recipient,4); memcpy(hit+0x80,&weapon,4);
    float values=3.f;
    CsSpProduce(17,&values,hit,0);
}
static int Begin(HfMod* m,const HfStatusContact* c,void* user,uint64_t* token)
{
    assert(m==user && c->recipient==11 && c->kind==HF_STATUS_BIND_SPRAY && c->source==copy && c->slot==2);
    assert(c->strength==4 && c->recipient_incarnation==100); *token=101; ++starts; return 1;
}
static void End(HfMod* m,const HfStatusEffectEnd* e,void* user) { assert(m==user && e->token==101); ++ends; }
static unsigned Add(uint64_t resource,uint32_t record)
{
    unsigned slot=(unsigned)(resource%46);
    CsSpIndex row={resource,record,0}, present;
    memcpy(&present,tables+32+slot*16,16);
    while(present.resource) {slot=(slot+1)%46;memcpy(&present,tables+32+slot*16,16);}
    memcpy(tables+32+slot*16,&row,16);
    return slot;
}
int main(void)
{
    g_csExclusiveMask = 1u << HF_STATUS_BIND_SPRAY;
    unsigned component=315,size=sizeof tables-32,damage=14;
    memcpy(tables,&component,4); memcpy(tables+20,&size,4);
    Add(donor,1); Add(copy,1); /* Same row and same low 32 bits. */
    memcpy(tables+32+46*16+224+200,&damage,4);
    g_weapons[0]=(Weapon){copy,&author,1,0};g_weaponCount=1;
    g_fired[HF_EVENT_ENTITIES_READY]=1;g_csSplashRecipientValid=FixtureRecipient;g_csWorldClock=Clock;
    CsSprayStatusTick();assert(g_csSpLive && g_csEffectsReady);g_csSpOriginal=Native;
    const HfsKey k={HF_STATUS_BIND_SPRAY,copy,2};
    assert(!CsSpCanDefine(&other,copy) && CsSpCanDefine(&author,copy) && CsSpCanDefine(&other,donor));
    assert(CsSpGeneration(&author,k) && CsSpGeneration(&editor,k) && !CsSpGeneration(&other,k));
    assert(!CsSpGeneration(&author,(HfsKey){HF_STATUS_BIND_SPRAY,(uint32_t)copy,2}));
    g_csCanBindSpray=CsSpCanDefine;
    g_modsSettingUp=1;g_callingMod=&author;
    HfStatusDef d={.size=sizeof d,.name="mark",.title="Mark",.duration=3,.eligible=EnemiesOnly,.user=&author,.begin=Begin,.end=End};
    uint32_t id=ApiRegisterStatus(&author,&d); const HfMod* boot[]={&author};
    assert(id && CsCommitOwners(NULL,0,boot,1)); g_modsSettingUp=0;
    HfStatusBindingTarget t={sizeof t,HF_STATUS_BIND_SPRAY,copy,2,0};
    assert(ApiSetStatusBinding(&author,&t,"fixture.spray:mark",4,0));g_callingMod=NULL;
    liveKey=donor;Pulse(11);CsSprayStatusTick();assert(!starts && forwarded==1);
    liveKey=copy;admitted=0;Pulse(11);CsSprayStatusTick();assert(!starts && forwarded==2);
    admitted=1;Pulse(12);CsSprayStatusTick();assert(!starts && forwarded==3);
    Pulse(11);CsSprayStatusTick();assert(starts==1 && !ends && forwarded==4);
    timeValue=2;Pulse(11);CsSprayStatusTick();assert(starts==1 && !ends && forwarded==5);
    timeValue=4.5;CsEffectsTick(42,timeValue);assert(!ends);
    timeValue=6;CsEffectsTick(42,timeValue);assert(ends==1);
    Pulse(11);g_weapons[0].tomb=1;CsSprayStatusRefresh();CsSprayStatusTick();assert(starts==1 && forwarded==6);
    assert(!CsSpGeneration(&author,k) && CsSpGeneration(&other,(HfsKey){HF_STATUS_BIND_SPRAY,donor,2}));
    g_weapons[0].tomb=0;CsSprayStatusRefresh();
    Pulse(11);assert(HfsUnbind(&g_cs,k,&author,0));CsSprayStatusTick();assert(starts==1 && forwarded==7);
    damage=0;memcpy(tables+32+46*16+224+200,&damage,4);assert(!CsSpGeneration(&editor,k));
    puts("spray stock/copy, native admission and cadence, custom eligibility/start/expiry, stale owner/selection passed");
    return 0;
}
