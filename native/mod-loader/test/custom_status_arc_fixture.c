// SPDX-License-Identifier: GPL-3.0-or-later
#define main StatusRegistryFixture
#include "custom_status_loader_fixture.c"
#undef main
#include "../custom_status_direct.h"
#include "../custom_status_blast_status.h"

typedef long LONG;
#define ARC_VANILLA 17u
#define BA_MAX_NEW 12u
#define ARC_TABLE 0x37c5f90u
#define HFBS_PRODUCE 0x129dd30u
typedef struct DamageSite { uint32_t rva; unsigned dispAt; } DamageSite;
static const DamageSite site[]={{0x13b55f5u,4}};
typedef struct AddedRowFixture { const HfMod* mod; uintptr_t row; } AddedRowFixture;
static AddedRowFixture additions[BA_MAX_NEW];
static struct { int state; uint32_t count; uint8_t* list; AddedRowFixture* added; const DamageSite* sites; size_t siteCount; }
g_arcs={.state=1,.count=1,.added=additions,.sites=site,.siteCount=1};
static int ArcTypeKnown(uint32_t t) { return t<ARC_VANILLA+g_arcs.count; }
static int ArcTypeUsable(uint32_t t) { return ArcTypeKnown(t); }
static uintptr_t ApiArcRow(uint32_t t) { return additions[t-ARC_VANILLA].row; }
static int32_t SiteDisplacement(uintptr_t t,uintptr_t g,const DamageSite* p) { (void)p; return (int32_t)(t-g); }
static int SafeRead(uintptr_t p,void* dst,size_t n) { memcpy(dst,(const void*)p,n);return 0; }
static int PinMatches(uintptr_t a,const uint8_t* p,size_t n) { (void)a;(void)p;(void)n;return 1; }
static const uint8_t kCsBlastStatusProduce[15]={0};
static int ApiReadCode(uintptr_t p,void* dst,size_t n) { (void)p;memset(dst,0,n);return 0; }
static int LoaderHook(const char* what,uintptr_t p,void* h,void** next) { (void)what;(void)p;(void)h;(void)next;return 1; }
static int HookRemove(void* mod,uintptr_t p,void* h) { (void)mod;(void)p;(void)h;return 0; }
static bool CsStatusAdmissionInstall(uintptr_t game) { return game!=0; }
static bool CsStatusAttachCall(uintptr_t game,uintptr_t at,const uint8_t* expect,uintptr_t detour,const uint8_t* patch,size_t size)
{ (void)game;(void)at;(void)expect;(void)detour;(void)patch;(void)size;return false; }
static LONG InterlockedCompareExchange(volatile LONG* p,LONG a,LONG b) { LONG old=*p;if(old==b)*p=a;return old; }
static LONG InterlockedExchange(volatile LONG* p,LONG a) { LONG old=*p;*p=a;return old; }
static const char* g_build="25480438";
typedef void (*CsBlastStatusProduceFn)(uint64_t,float*,uint8_t*,uint32_t);
typedef int (*CsBlastStatusRecipientFn)(uint64_t,uint32_t,HfsTarget*);
#include "../custom_status_slot_witness.h"
static _Thread_local CsStatusWitness* g_csStatusWitness;

#include "../custom_status_arc.c"

static HfMod mod={"fixture.arc",0,0,0}, other={"fixture.wrong",0,0,0};
static uint32_t rows[]={3,ARC_VANILLA,ARC_VANILLA}, forged=3;
static uintptr_t arcTable[HFAC_TYPES];
static uint8_t normal[256], rejected[256];
static uint64_t world=42;
static double now=10.0;
static unsigned nativeCalls, starts, ends, nextEditorVisit, forwardMode, firstCalls;
static int Clock(uint64_t* w,double* t) { *w=world;*t=now;return 1; }
static int Recipient(uint64_t w,uint32_t e,HfsTarget* t)
{
    if (w!=42 || e<11 || e>13) return 0;
    *t=(HfsTarget){e,100+e};
    return 1;
}
static int StillCurrent(uint64_t w,HfsTarget t)
{
    HfsTarget v;
    return Recipient(w,t.entity,&v) && v.incarnation==t.incarnation;
}
static int Eligibility(HfMod* m,const HfStatusContact* c,void* p)
{ assert(m==p);return c->recipient!=13; }
static int Start(HfMod* m,const HfStatusContact* c,void* p,uint64_t* token)
{
    assert(m==p && !g_csArcWorld && c->kind==HF_STATUS_BIND_ARC && c->source==ARC_VANILLA);
    assert(c->recipient==11 || c->recipient==12);
    ++starts;*token=starts;return 1;
}
static void End(HfMod* m,const HfStatusEffectEnd* e,void* p)
{
    assert(m==p && e->reason==HF_STATUS_END_EXPIRED && e->token);++ends;
}
static void Produce(uint64_t native,float* values,uint8_t* hit,uint32_t key)
{
    assert(native==4 && !values && !key);++nativeCalls;
    if (hit!=rejected && g_csStatusWitness)
    {
        (void)HfbsAccepted(g_csStatusWitness->hit,hit+1,&g_csStatusWitness->seen);
        if (HfbsAccepted(g_csStatusWitness->hit,hit,&g_csStatusWitness->seen)) CsApplyWitness(g_csStatusWitness);
        (void)HfbsAccepted(g_csStatusWitness->hit,hit,&g_csStatusWitness->seen);
    }
}
static void Contact(uint32_t entity, uint32_t* row, uint8_t* hit)
{
    memcpy(hit+0x20,&entity,sizeof entity);
    CsArcForward(g_csArcGame+HFAC_PRODUCE_RETURN,4,NULL,hit,(uintptr_t)row);
}
static void Evaluate(void* arg)
{
    (void)arg;
    if (nextEditorVisit++) { Contact(12,&rows[1],normal);return; }
    Contact(11,&rows[1],normal);
    Contact(12,&rows[1],normal);
    Contact(13,&rows[1],normal);
    Contact(11,&rows[1],rejected);
    Contact(11,&forged,normal);
    Contact(12,&rows[0],normal);
    if (forwardMode==1) CsArcRun(g_csArcGame+HFAC_UPDATE_RETURN,arg);
    if (forwardMode==2) additions[0].row=arcTable[ARC_VANILLA]=(uintptr_t)&rows[2];
    firstCalls=nativeCalls;
}
int main(void)
{
    g_csExclusiveMask = 1u << HF_STATUS_BIND_ARC;
    assert(!CsArcInstall(0,Recipient));
    g_csArcGame=0x1000;g_csArcEvaluateNext=Evaluate;g_csArcProduceNext=Produce;g_csArcRecipientOf=Recipient;
    g_arcs.list=(uint8_t*)arcTable;
    arcTable[3]=(uintptr_t)&rows[0];additions[0].row=arcTable[ARC_VANILLA]=(uintptr_t)&rows[1];additions[0].mod=&mod;
    assert(CsArcCanBind(&other,3) && CsArcCanBind(&mod,ARC_VANILLA) && !CsArcCanBind(&other,ARC_VANILLA));
    g_csWorldClock=Clock;g_csSplashRecipientValid=StillCurrent;g_csEffectsReady=1;
    HfStatusDef d={.size=sizeof d,.name="arc-marker",.duration=2,.eligible=Eligibility,.user=&mod,.begin=Start,.end=End};
    g_callingMod=&mod;g_modsSettingUp=1;uint32_t id=ApiRegisterStatus(&mod,&d);g_modsSettingUp=0;
    const HfMod* owners[]={&mod};assert(id && CsCommitOwners(NULL,0,owners,1));
    const HfsKey binding={HF_STATUS_BIND_ARC,ARC_VANILLA,0};
    HfStatusBindingTarget requested={sizeof requested,HF_STATUS_BIND_ARC,ARC_VANILLA,0,0};
    g_csCanBindArc=CsArcCanBind;
    g_callingMod=&other;assert(!ApiSetStatusBinding(&other,&requested,"fixture.arc:arc-marker",1,0));
    g_callingMod=&mod;assert(ApiSetStatusBinding(&mod,&requested,"fixture.arc:arc-marker",1,0));
    CsArcRefresh();
    g_csArcLive=1;
    assert(CsArcStatusGeneration(&mod,binding) && !CsArcStatusGeneration(&other,binding));
    forwardMode=1;
    CsArcRun(g_csArcGame+HFAC_UPDATE_RETURN,NULL);
    assert(firstCalls==7 && nativeCalls==7 && g_csArcCount==3 && starts==2);
    assert(g_csArcBatch[0].target.entity==11 && g_csArcBatch[1].target.entity==12);
    assert(g_csArcBatch[2].target.entity==13 && g_csArcBatch[2].type==ARC_VANILLA);
    now=13.0;CsEffectsTick(world,now);assert(ends==2);
    forwardMode=2;nextEditorVisit=0;
    CsArcRun(g_csArcGame+HFAC_FLUSH_RETURN,NULL);
    assert(starts==2 && nativeCalls==13 && !CsArcStatusGeneration(&mod,binding));
    CsArcRefresh();assert(CsArcStatusGeneration(&mod,binding));
    g_csArcLive=0;nextEditorVisit=0;
    CsArcRun(5,NULL);assert(starts==2);
    puts("PASS: Arc primary/chain identity, exact stock witness, stock forwarding, hook re-entry, authored filter, reload and expiry");
}
