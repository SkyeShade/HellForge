// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

typedef long LONG;
typedef unsigned long DWORD;
#define MEM_RELEASE 0x8000
#define PAGE_EXECUTE_READ 0x20
#define PAGE_EXECUTE_READWRITE 0x40
#define EXP_TABLE 0x37cc920u
#define EXP_VANILLA 423u
#define HF_STATUS_BIND_SPLASH 2u
typedef struct HfMod { int gone; } HfMod;
static struct { HfMod* mod; } g_explosions[2];
static int ModGone(const HfMod* mod) { return mod->gone; }
typedef struct HfsTarget { uint32_t entity; uint64_t incarnation; } HfsTarget;
typedef struct HfsKey { uint32_t kind; uint64_t source; uint32_t slot; } HfsKey;
typedef struct HfsFieldKey { uint32_t field; uint64_t world, incarnation; } HfsFieldKey;
typedef struct HfsLayer { const void* owner; uint32_t id; float strength; } HfsLayer;
#include "../custom_status_slot_pairs.h"
typedef struct CsContact { HfsKey key; HfsTarget target; HfsFieldKey field; uint64_t world; double now; float weight; const HfsLayer* captured; uint64_t sourceGeneration; } CsContact;
static CsSlotSnapshot fixtureSnapshot;
static CsSlotSnapshot CsSnapshot(uint32_t kind,uint64_t source,uint64_t generation)
{ (void)kind; (void)source; return generation ? fixtureSnapshot : (CsSlotSnapshot){0}; }
static int g_explosionState;
static uint8_t* g_explosionTable;
static const char* g_build = "25480438";
static void* g_csWorldClock;
static void* g_csSplashRecipientValid;
static int CsReadStatusClock(uint64_t* world,double* now) { *world=5; *now=1.; return 1; }
static int CsOnGameThread(void) { return 1; }
static int CsLifecycleAllowed(void) { return 1; }
static int SafeRead(uintptr_t p,void* out,size_t n) { memcpy(out,(const void*)p,n); return 0; }
static int ExplosionUsable(uint32_t t) { return t<425; }
static uintptr_t ApiExplosionRow(uint32_t t) { uintptr_t res=0; if(t<425) memcpy(&res,g_explosionTable+t*sizeof(res),sizeof res); return res; }
static float fixtureWeight;
static unsigned fixtureApplied;
static int CsApplyContactChecked(const CsContact* c,int(*guard)(void*),void* x)
{
    if (!guard(x)) return 0;
    fixtureWeight=c->weight;
    ++fixtureApplied;
    return 1;
}
static LONG InterlockedCompareExchange(volatile LONG* p,LONG a,LONG b) { LONG old=*p; if(old==b) *p=a; return old; }
static LONG InterlockedExchange(volatile LONG* p,LONG a) { LONG old=*p; *p=a; return old; }
static uint8_t* AllocateNearGame(uintptr_t game,size_t size) { (void)game; (void)size; return NULL; }
static int VirtualFree(void* p,size_t n,DWORD mode) { (void)p; (void)n; (void)mode; return 1; }
static int VirtualProtect(void* p,size_t n,DWORD mode,DWORD* old) { (void)p; (void)n; *old=mode; return 1; }
static void* GetCurrentProcess(void) { return NULL; }
static int FlushInstructionCache(void* h,const void* p,size_t n) { (void)h; (void)p; (void)n; return 1; }
static void FarSuspend(void) {}
static void FarResume(void) {}
static int FarAnyIn(uintptr_t p,size_t n) { (void)p; (void)n; return 0; }
static void NoteRewrite(uintptr_t p,size_t n) { (void)p; (void)n; }
static int ApiReadCode(uintptr_t p,void* b,size_t n) { (void)p; (void)b; (void)n; return 1; }
static int PinMatches(uintptr_t p,const uint8_t* b,size_t n) { (void)p; (void)b; (void)n; return 0; }
static int LoaderHook(const char* note,uintptr_t p,void* h,void** orig) { (void)note; (void)p; (void)h; (void)orig; return 1; }
static int HookRemove(void* mod,uintptr_t p,void* h) { (void)mod; (void)p; (void)h; return 0; }
#define STUB_PUSH_VOLATILE 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53
#define STUB_POP_VOLATILE 0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58
#define STUB_SAVE_XMM 0xF3, 0x0F, 0x7F, 0x44, 0x24, 0x20, 0xF3, 0x0F, 0x7F, 0x4C, 0x24, 0x30, \
    0xF3, 0x0F, 0x7F, 0x54, 0x24, 0x40, 0xF3, 0x0F, 0x7F, 0x5C, 0x24, 0x50, \
    0xF3, 0x0F, 0x7F, 0x64, 0x24, 0x60, 0xF3, 0x0F, 0x7F, 0x6C, 0x24, 0x70
#define STUB_LOAD_XMM 0xF3, 0x0F, 0x6F, 0x44, 0x24, 0x20, 0xF3, 0x0F, 0x6F, 0x4C, 0x24, 0x30, \
    0xF3, 0x0F, 0x6F, 0x54, 0x24, 0x40, 0xF3, 0x0F, 0x6F, 0x5C, 0x24, 0x50, \
    0xF3, 0x0F, 0x6F, 0x64, 0x24, 0x60, 0xF3, 0x0F, 0x6F, 0x6C, 0x24, 0x70
#define STUB_CALL_IMM64 0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xD0
#include "../custom_status_blast_status.c"
static uint64_t CsBlastSourceIdentity(uint32_t source,uintptr_t row,const HfMod* owner)
{ (void)source; (void)row; (void)owner; return 1; }

static int LocalContact(uint64_t world,uint32_t entity,HfsTarget* target)
{
    if (world != 5 || entity != 17) return 0;
    *target = (HfsTarget){entity,33};
    return 1;
}

static void CheckSplashWeight(uintptr_t row)
{
    CsBlastStatusContext context = {.world=5,.row=row,.source=19,.generation=1,
        .slots={.named={{.id=1,.strength=6}},.replaceMask=1}};
    g_csBlastStatusBatch = (HfbsBatch){0};
    HfbsAdd(&g_csBlastStatusBatch,(HfbsTarget){33,17,.25f});
    HfbsAdd(&g_csBlastStatusBatch,(HfbsTarget){33,17,.75f});
    CsBlastStatusDeliver(&context);
    assert(fixtureApplied == 1 && fixtureWeight == .25f);

    fixtureApplied=0;
    g_csBlastStatusBatch = (HfbsBatch){0};
    HfbsAdd(&g_csBlastStatusBatch,(HfbsTarget){33,17,NAN});
    HfbsAdd(&g_csBlastStatusBatch,(HfbsTarget){33,17,0});
    CsBlastStatusDeliver(&context);
    assert(!fixtureApplied);
    g_csBlastStatusBatch = (HfbsBatch){0};
}

static void CheckExclusiveWitness(void)
{
    uint8_t hit[256] = {0}, other[256] = {0};
    const uint32_t entity = 17;
    const CsNativePair original[4] = {{2,4},{7,5},{0,0},{8,9}};
    memcpy(hit+0x20,&entity,sizeof entity);
    memcpy(hit+0xc0,original,sizeof original);
    const CsSlotSnapshot slots = {.stock={{0,0},{0,0},{13,6},{0,0}},.replaceMask=5};
    CsStatusWitness witness = {.hit=hit,.slots=&slots,.scale=.25f,.world=5,.recipient=LocalContact};
    g_csStatusWitness = &witness;
    CsBlastStatusAdmitted(other);
    assert(!witness.seen && !witness.changed && !memcmp(hit+0xc0,original,sizeof original));
    CsBlastStatusAdmitted(hit);
    CsNativePair actual[4];
    memcpy(actual,hit+0xc0,sizeof actual);
    assert(witness.seen && witness.changed && !actual[0].id && !actual[0].strength);
    assert(CsWitnessMatches(&witness,(HfsTarget){17,33}));
    assert(!CsWitnessMatches(&witness,(HfsTarget){17,34}));
    assert(actual[1].id==7 && actual[1].strength==5 && actual[2].id==13 && actual[2].strength==1.5f);
    assert(actual[3].id==8 && actual[3].strength==9);
    CsBlastStatusAdmitted(hit);
    CsRestoreWitness(&witness);
    assert(!memcmp(hit+0xc0,original,sizeof original));
    witness = (CsStatusWitness){.hit=hit,.slots=&slots,.scale=.25f,.world=4,.recipient=LocalContact};
    CsBlastStatusAdmitted(hit);
    assert(witness.seen && !witness.changed && !memcmp(hit+0xc0,original,sizeof original));
    witness.world = 5; /* Now eligible, but the admitted copy was not captured. */
    CsBlastStatusAdmitted(hit);
    assert(!CsWitnessMatches(&witness,(HfsTarget){17,33}) && !memcmp(hit+0xc0,original,sizeof original));
    g_csStatusWitness = NULL;
}

int main(void)
{
    CheckExclusiveWitness();
    int32_t disp = 0;
    assert(CsBlastStatusRel(20,30,&disp) && disp==10);
    assert(CsBlastStatusRel((uintptr_t)INT32_MAX+1,0,&disp) && disp==INT32_MIN);
    assert(!CsBlastStatusRel((uintptr_t)INT32_MAX+2,0,&disp));
    assert(!CsBlastStatusRel(0,(uintptr_t)INT32_MAX+1,&disp));
    assert(!CsBlastStatusInstall(0,NULL));
    assert(kCsBlastStatusStub[HFBS_STUB_OBSERVER-2]==0x48);
    assert(kCsBlastStatusStub[HFBS_STUB_REPLAY-1]==0x9d);
    assert(kCsBlastStatusStub[HFBS_STUB_FINISH-1]==0xe9);
    static uint32_t rows[2]={19,424};
    static uintptr_t table[425];
    table[19]=(uintptr_t)&rows[0];
    table[424]=(uintptr_t)&rows[1];
    g_explosionTable=(uint8_t*)table;
    g_explosionState=1;
    HfMod copied={0};
    const HfMod* owner;
    g_explosions[1].mod=&copied;
    assert(CsBlastStatusRow(19,&owner)==table[19] && !owner);
    CheckSplashWeight(table[19]);
    assert(CsBlastStatusRow(424,&owner)==table[424] && owner==&copied);
    copied.gone=1;
    assert(!CsBlastStatusRow(424,&owner));
    copied.gone=0;
    assert(!CsBlastStatusRow(425,&owner));
    rows[1]=19;
    assert(!CsBlastStatusRow(424,&owner));
    return 0;
}
