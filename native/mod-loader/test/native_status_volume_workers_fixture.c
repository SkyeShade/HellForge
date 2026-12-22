// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef _WIN32
#define _GNU_SOURCE
#include <sys/mman.h>
#endif
#define main ParentFixture
#include "custom_status_loader_fixture.c"
#undef main
#include <stddef.h>
#include <stdatomic.h>

typedef int LONG;
typedef unsigned DWORD;
#define MEM_RELEASE 0x8000
#define PAGE_EXECUTE_READ 0x20
#define HFNS_FIELDS 0xc8020u
#define HFNS_POOL_LIMIT 4505u
#define HFNS_MANAGER 0x347cf20u
#define AQ_RUN_JOB 0xA40F0u
#define AQ_JOIN 0xFDB1F0u
typedef uint32_t (*AqRunJobFn)(void*, uint32_t**, const char*, uint32_t, int32_t, uint32_t, void*);
typedef void (*AqJoinFn)(void*);
static const struct { uint32_t rva; uint8_t size, bytes[4]; } kAqGamePins[] = {{AQ_JOIN,1,{0x48}}}, kAqExePins[] = {{AQ_RUN_JOB,1,{0x48}}};
#define AQ_GAME_PINS (sizeof kAqGamePins / sizeof *kAqGamePins)
static HfcState CsNativeMissionTime(HfcTime* time) { *time=(HfcTime){42,10};return HFC_ACTIVE; }
static CsNativeVolumeState g_csNsState;
static uintptr_t g_eventsGame;
static unsigned char vol[0x134d02], ctx[0x12e8], native[0xdd8], gbl[4];
static unsigned starts, extraWrites, nativeJobs, repeated, stockAdmitted, g_csNsCatalogueChanged, replaced, disabledNotes;
static int failRead, customPath, shapeHit, mixed;
static float zeroWeight=.5f;
static const HfnvReceiverEntry map[] = {{11,0},{UINT32_MAX,0}};
static int SafeRead(uintptr_t p, void* b, size_t n) { if (failRead) return 1; memcpy(b,(const void*)p,n); return 0; }
static int EvpPtr(uintptr_t p, uintptr_t* v)
{
    if (p == g_eventsGame + HFNS_MANAGER) { *v=(uintptr_t)vol + replaced;return 1; }
    if (p == g_eventsGame + 0x03326620u) { *v=(uintptr_t)ctx;return 1; }
    return !SafeRead(p,v,sizeof *v) && *v;
}
static int CsNsCurrentReceipt(const HfnvField* field) { return field->serial == 9 || field->serial == 10; }
static LONG InterlockedCompareExchange(volatile LONG* p,LONG a,LONG b)
{ __atomic_compare_exchange_n(p,&b,a,0,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);return b; }
static LONG InterlockedExchange(volatile LONG* p,LONG a) { return __atomic_exchange_n(p,a,__ATOMIC_SEQ_CST); }
static void Note(const char* note) { assert(note); ++disabledNotes; }
static int PinMatches(uintptr_t p,const uint8_t* x,size_t n) { (void)p;(void)x;(void)n;return 0; }
static int LoaderHook(const char* n,uintptr_t p,void* f,void** g) { (void)n;(void)p;(void)f;(void)g;return 1; }
static int HookRemove(void* m,uintptr_t p,void* f) { (void)m;(void)p;(void)f;return 0; }
static uint8_t sitePage[4096];
static unsigned patchCalls,patchFail,siteFrees;
static uintptr_t patchAddresses[7];
static uint8_t* AllocateNearGame(uintptr_t p,size_t n) { (void)p;assert(n==sizeof sitePage);return sitePage; }
static int VirtualFree(void* p,size_t n,DWORD m)
{ assert(p==sitePage && !n && m==MEM_RELEASE);++siteFrees;return 1; }
static int VirtualProtect(void* p,size_t n,DWORD m,DWORD* old) { (void)p;(void)n;*old=m;return 1; }
static void* GetCurrentProcess(void) { return NULL; }
static void FlushInstructionCache(void* h,void* p,size_t n) { (void)h;(void)p;(void)n; }
static int CsStatusPatchSite(uintptr_t p,const uint8_t* e,const uint8_t* r,size_t n)
{
    assert(e && r && (n==5 || n==6 || n==7) && patchCalls < 7);
    patchAddresses[patchCalls++]=p;
    return patchCalls!=patchFail;
}
static int CsBlastStatusRel(uintptr_t a,uintptr_t b,int32_t* rel) { *rel=(int32_t)(b-a);return 1; }
static size_t FarJump(uint8_t* b,uint64_t target)
{
    const uint8_t cpu[] = {0xff,0x25,0,0,0,0};
    memcpy(b,cpu,sizeof cpu);memcpy(b+sizeof cpu,&target,sizeof target);return 14;
}
#define STUB_PUSH_VOLATILE 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53
#define STUB_POP_VOLATILE 0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58
#define STUB_SAVE_XMM 0xf3,0x0f,0x7f,0x44,0x24,0x20,0xf3,0x0f,0x7f,0x4c,0x24,0x30, \
    0xf3,0x0f,0x7f,0x54,0x24,0x40,0xf3,0x0f,0x7f,0x5c,0x24,0x50, \
    0xf3,0x0f,0x7f,0x64,0x24,0x60,0xf3,0x0f,0x7f,0x6c,0x24,0x70
#define STUB_LOAD_XMM 0xf3,0x0f,0x6f,0x44,0x24,0x20,0xf3,0x0f,0x6f,0x4c,0x24,0x30, \
    0xf3,0x0f,0x6f,0x54,0x24,0x40,0xf3,0x0f,0x6f,0x5c,0x24,0x50, \
    0xf3,0x0f,0x6f,0x64,0x24,0x60,0xf3,0x0f,0x6f,0x6c,0x24,0x70
static int CsNsZeroField(uintptr_t row,const uint64_t* mask)
{
    uint32_t slots[8];
    return !SafeRead(row+0x28u,slots,sizeof slots) && HfnvZeroField(mask,slots);
}
#ifdef _WIN32
typedef void* thrd_t;
enum { thrd_success=0, thrd_error=2 };
__declspec(dllimport) void* __stdcall CreateThread(void*, size_t, unsigned long (__stdcall*)(void*), void*, unsigned long, unsigned long*);
__declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void*,unsigned long);
__declspec(dllimport) int __stdcall GetExitCodeThread(void*,unsigned long*);
__declspec(dllimport) int __stdcall CloseHandle(void*);
#endif
#include "../native_status_volume_workers.c"

static void Put32(uint8_t* p,uint32_t x) { memcpy(p,&x,sizeof x); }
static void PutPtr(uint8_t* p,uintptr_t x) { memcpy(p,&x,sizeof x); }
static double seconds=10;
static int Clock(uint64_t* world,double* now) { *world=42;*now=seconds;return 1; }
static int Target(uint64_t world,uint32_t entity,HfsTarget* target)
{
    if (entity != 11 || world != 42) return 0;
    *target=(HfsTarget){11,100};return 1;
}
static int Start(HfMod* owner,const HfStatusContact* c,void* user,uint64_t* token)
{
    const float strength = customPath && !mixed && isfinite(zeroWeight) && zeroWeight > 0 ? 8 * zeroWeight : 4;
    assert(owner==user && c->kind==HF_STATUS_BIND_NATIVE_AREA && c->recipient==11 && c->strength==strength);
    assert(CsOnGameThread());*token=++starts;return 1;
}
static void End(HfMod* owner,const HfStatusEffectEnd* end,void* user) { (void)owner;(void)end;(void)user; }

static uint8_t PerQuery(uintptr_t m,uintptr_t out,const float* point,float radius,const uint64_t* mask,uint16_t* scratch)
{
    assert(m==(uintptr_t)vol && out==(uintptr_t)native+0xb30 && point[0]==5 && radius==2 &&
        mask[0]==0 && scratch[0]==17 && !CsOnGameThread());
    if (customPath)
    {
        const int contact = CsNsAllowZeroMaskCandidate(m,out,0);
        assert(!CsNsAllowZeroMaskCandidate(m+1,out,0) && !CsNsAllowZeroMaskCandidate(m,out+1,0));
        assert(!CsNsSkipZeroMetadata(m,out,80));
        assert(CsNsSkipZeroMetadata(m,out,0)==contact);
        assert(!CsNsSkipZeroMetadata(m+1,out,0) && !CsNsSkipZeroMetadata(m,out+1,0));
        if (contact && shapeHit) CsNsStockShapePassed(m,out,0,zeroWeight);
        if (mixed)
        {
            assert(contact && !CsNsSkipZeroMetadata(m,out,80));
            CsNsStockShapePassed(m,out,80,.5f);
        }
        assert(!CsNsAllowZeroMaskCandidate(m,out,1) && !CsNsSkipZeroMetadata(m,out,0));
    }
    if (stockAdmitted)
    {
        ++extraWrites;
        CsNsStockShapePassed(m,out,0,.5f);
    }
    return 29;
}
#ifdef _WIN32
static unsigned long __stdcall Worker(void* raw)
#else
static int Worker(void* raw)
#endif
{
    fixtureThread=2;
    CsNsQueueRow q;
    memcpy(&q,vol+HFNS_QUEUE,sizeof q);
    uint16_t scratch=17;
    int result=CsNsQuery((uintptr_t)vol,q.output,q.point,q.radius,(const uint64_t*)raw,&scratch);
    fixtureThread=1;
    return result;
}
static uint32_t Kick(void* f,uint32_t** rows,const char* name,uint32_t flags,int32_t priority,uint32_t jobs,void* extra)
{
    assert(f==(void*)(g_eventsGame+HFNS_WORKER) && rows && strcmp(name,"fixture")==0 && flags==4 &&
        priority==3 && jobs==1 && !extra);
    ++nativeJobs;
    for (unsigned i=0;i<1u+(repeated!=0);++i)
    {
        void* mask = vol+HFNS_QUEUE+offsetof(CsNsQueueRow,mask);
#ifdef _WIN32
        thrd_t worker=CreateThread(NULL,0,Worker,mask,0,NULL);
        unsigned long result=0;
        assert(worker && WaitForSingleObject(worker,5000)==0 &&
            GetExitCodeThread(worker,&result) && CloseHandle(worker) && result==29);
#else
        thrd_t worker;
        int result=0;
        assert(thrd_create(&worker,Worker,mask)==thrd_success);
        assert(thrd_join(worker,&result)==thrd_success && result==29);
#endif
    }
    return 37;
}
static void Join(void* arg)
{
    assert(!arg);
    Put32(vol+HFNS_QUEUE_COUNT,0);
    vol[0x134d00]=0;
}
static void Boot(void)
{
    g_eventsGame=(uintptr_t)gbl;g_csNsTargetOf=Target;g_csNativeAreaRecipientValid=FixtureRecipient;g_csWorldClock=Clock;
    g_csNsQueryNext=PerQuery;g_csNsKickNext=Kick;g_csNsJoinNext=Join;g_csNsWorkerLive=1;g_csEffectsReady=1;
    PutPtr(ctx+0x12e0,(uintptr_t)native);PutPtr(ctx+0x12c0,(uintptr_t)map);Put32(ctx+0x12b4,1);Put32(ctx+0x12c8,2);
    Put32(ctx+0x12cc,UINT32_MAX);Put32(vol+HFNS_FIELDS+0x18,9);
}

#if defined(__x86_64__) && !defined(_WIN32)
#include <xmmintrin.h>
void NsFixtureStock(void);
uint64_t NsFixtureInvoke(uintptr_t stub, uintptr_t mgr, uintptr_t out, uintptr_t row, float weight);
__asm__(".text\n"
    ".globl NsFixtureInvoke\nNsFixtureInvoke:\n"
    "push %rbx\npush %rbp\npush %r14\npush %r15\nsub $0x118,%rsp\n"
    "mov %rsp,%rbp\nmovq $40,0x100(%rbp)\nmov $20,%r14d\n"
    "mov %rdi,%rax\nmov %rsi,%rbx\nmov %rdx,%rdi\nmov %rcx,%r15\nmovaps %xmm0,%xmm6\n"
    "stc\njmp *%rax\n"
    ".globl NsFixtureStock\nNsFixtureStock:\n"
    "mov %r14,%rax\nadc $1,%rax\njmp .Lns_fixture_return\n"
    ".Lns_fixture_return:\nadd $0x118,%rsp\npop %r15\npop %r14\npop %rbp\npop %rbx\nret\n");
static void __attribute__((ms_abi)) FixtureAbiCall(uintptr_t manager, uintptr_t output, uintptr_t row, float weight)
{
    assert(manager==1 && output==2 && row==80 && (weight==.25f || weight==.75f));
    _mm_setcsr(_mm_getcsr() | 1u);
}

static void VerifySiteAbi(void)
{
    uint8_t* page=mmap(NULL,4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(page != MAP_FAILED);
    assert(CsNsStubCode(page,(uintptr_t)FixtureAbiCall,(uintptr_t)NsFixtureStock)<512);
    assert(mprotect(page,4096,PROT_READ|PROT_EXEC)==0);
    const unsigned csr=_mm_getcsr();
    assert(NsFixtureInvoke((uintptr_t)page,1,2,80,.25f)==42);
    assert(NsFixtureInvoke((uintptr_t)page,1,2,80,.75f)==42);
    assert(_mm_getcsr()==csr);
    assert(munmap(page,4096)==0);
}
#else
static void VerifySiteAbi(void) {}
#endif

static void VerifyPartialInstall(void)
{
    const uintptr_t base=(uintptr_t)sitePage;
    patchFail=1;
    assert(!CsNsInstallSites(base) && patchCalls==1 && siteFrees==1);
    assert(patchAddresses[0]==base+HFNS_SHAPE_BRANCH);
    patchCalls=siteFrees=0;patchFail=4;
    assert(!CsNsInstallSites(base) && patchCalls==7 && !siteFrees);
    assert(patchAddresses[0]==base+HFNS_SHAPE_BRANCH && patchAddresses[1]==base+HFNS_META_A &&
        patchAddresses[2]==base+HFNS_META_B && patchAddresses[3]==base+HFNS_ZERO_BRANCH &&
        patchAddresses[4]==base+HFNS_META_B && patchAddresses[5]==base+HFNS_META_A &&
        patchAddresses[6]==base+HFNS_SHAPE_BRANCH);
    patchCalls=siteFrees=0;patchFail=0;
    assert(CsNsInstallSites(base) && patchCalls==4 && !siteFrees);
    const size_t test=1536+sizeof kCsNsStubEnter+sizeof(uintptr_t);
    const size_t first=test+6+sizeof kCsNsStubLeave;
    const size_t second=first+14+sizeof kCsNsStubLeave;
    uintptr_t firstTarget, secondTarget;
    memcpy(&firstTarget,sitePage+first+6,sizeof firstTarget);
    memcpy(&secondTarget,sitePage+second+6,sizeof secondTarget);
    assert(sitePage[test+4]==0x74 && test+6+sitePage[test+5]==first+14 &&
        firstTarget==base+HFNS_SHAPE_ENTRY && secondTarget==base+HFNS_SHAPE_SKIP);
    assert(!memcmp(sitePage+second-1024,kCsNsMetaAOriginal,sizeof kCsNsMetaAOriginal));
    assert(!memcmp(sitePage+second-512,kCsNsMetaBOriginal,sizeof kCsNsMetaBOriginal));
}

int main(void)
{
    VerifySiteAbi();
    VerifyPartialInstall();
    Boot();
    HfMod mod={"fixture.native-area",0,0,0};
    HfStatusDef d={.size=sizeof d,.name="tile",.duration=3,.eligible=EnemiesOnly,.user=&mod,.begin=Start,.end=End};
    g_callingMod=&mod;g_modsSettingUp=1;uint32_t id=ApiRegisterStatus(&mod,&d);g_modsSettingUp=0;
    const HfMod* owners[]={&mod};
    assert(id && CsCommitOwners(NULL,0,owners,1) && HfsBind(&g_cs,(HfsKey){HF_STATUS_BIND_NATIVE_AREA,8,0},&mod,id,8,0));
    assert(CsNativeVolumeBorn(&g_csNsState,42,8,1,9).incarnation);
    CsNsQueueRow row={.output=(uintptr_t)native+0xb30,.point={5,6,7},.radius=2};
    memcpy(vol+HFNS_QUEUE,&row,sizeof row);
    CsNsJobRow job={.manager=(uintptr_t)vol,.first=0,.end=1};
    memcpy(vol+HFNS_JOB_ROWS,&job,sizeof job);
    uint32_t* rows[]={(uint32_t*)(vol+HFNS_JOB_ROWS)};
    Put32(vol+HFNS_QUEUE_COUNT,1);
    vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37 && nativeJobs==1);
    assert(!starts && !extraWrites);
    CsNsJoin(NULL);
    assert(!starts && !g_csNsState.liveFrame && !extraWrites);
    stockAdmitted=1;
    Put32(vol+HFNS_QUEUE_COUNT,1);
    vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37 && nativeJobs==2);
    assert(!starts && extraWrites==1);
    CsNsJoin(NULL);
    assert(starts==1 && !g_csNsState.liveFrame);
    CsNsJoin(NULL);
    assert(starts==1 && extraWrites==1);
    repeated=1;
    seconds=14;
    CsEffectsOnGameThread();
    Put32(vol+HFNS_QUEUE_COUNT,1);
    vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37 && nativeJobs==3);
    CsNsJoin(NULL);
    assert(starts==1 && !g_csNsState.liveFrame && extraWrites==3);
    repeated=0; stockAdmitted=0; customPath=1;
    g_csNsState.fields[0].zeroOnly=1; /* revalidate live zero-only facts in the worker */
    Put32(vol+HFNS_FIELDS+8,4); shapeHit=1; /* stock mask miss must not qualify */
    Put32(vol+HFNS_QUEUE_COUNT,1); vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37);
    CsNsJoin(NULL); assert(starts==1 && extraWrites==3);
    Put32(vol+HFNS_FIELDS+8,0);
    Put32(vol+HFNS_FIELDS+0x30,7); /* inconsistent zero mask with a stock ID */
    Put32(vol+HFNS_QUEUE_COUNT,1); vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37);
    CsNsJoin(NULL); assert(starts==1 && extraWrites==3);
    Put32(vol+HFNS_FIELDS+0x30,0); shapeHit=0; /* native shape miss */
    Put32(vol+HFNS_QUEUE_COUNT,1); vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37);
    CsNsJoin(NULL); assert(starts==1 && extraWrites==3);
    shapeHit=1; zeroWeight=5; /* accepted native depth is not limited to 1 */
    Put32(vol+HFNS_QUEUE_COUNT,1); vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37);
    CsNsJoin(NULL); assert(starts==2 && extraWrites==3 && lastContact.strength==40);
    CsNsJoin(NULL); assert(starts==2 && extraWrites==3);
    seconds=18; CsEffectsOnGameThread();
    Put32(vol+HFNS_QUEUE_COUNT,1); vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37);
    CsNativeVolumeRetire(&g_csNsState,g_csNsState.fields[0].key);
    assert(CsNativeVolumeBorn(&g_csNsState,42,8,1,9).incarnation);
    CsNsJoin(NULL); assert(starts==2 && extraWrites==3);
    g_csNsState.fields[0].zeroOnly=1;
    assert(CsNativeVolumeBorn(&g_csNsState,42,8,1,10).incarnation);
    Put32(vol+HFNS_FIELDS+80+0x18,10);
    mixed=1;zeroWeight=NAN; /* malformed value must not poison a valid stock-derived receipt */
    Put32(vol+HFNS_QUEUE_COUNT,1); vol[0x134d00]=1;
    assert(CsNsKick((void*)(g_eventsGame+HFNS_WORKER),rows,"fixture",4,3,1,NULL)==37);
    CsNsJoin(NULL); assert(starts==3 && extraWrites==3); /* stock-bearing receipt survived */
    for (int closed=0;closed<2;++closed)
    {
        g_csNsWorkerLive=1;
        g_csNsBatch.manager=(uintptr_t)vol;
        g_csNsBatch.published=1;
        g_csNsState.liveFrame=73;
        replaced=closed==0;
        failRead=closed==1;
        CsNsDrainJoined();
        assert(g_csNsWorkerLive==-1 && g_csNsBatch.published && g_csNsState.liveFrame==73);
    }
    assert(g_csNsCatalogueChanged && disabledNotes==2);
    puts("PASS native worker query without changing stock admission, game-thread deferred effect and single drain");
    return 0;
}
