// SPDX-License-Identifier: GPL-3.0-or-later
#define main PriorBlastNativeFixture
#include "custom_status_blast_status_native_fixture.c"
#undef main

static int g_csLock;
static void AcquireSRWLockShared(int* lock) { assert((*lock)++ == 0); }
static void ReleaseSRWLockShared(int* lock) { assert((*lock)-- == 1); }
#define AcquireSRWLockExclusive AcquireSRWLockShared
#define ReleaseSRWLockExclusive ReleaseSRWLockShared

#define PRJ_VANILLA 351u
#define PRJ_MAX_NEW 1024u
static struct { HfMod* mod; } g_projectiles[PRJ_MAX_NEW];
static uint32_t g_projectilesIn;
static uintptr_t projectileRows[PRJ_VANILLA + PRJ_MAX_NEW];
static int ProjectileReadable(uint32_t type) { return type && type < PRJ_VANILLA + g_projectilesIn; }
static uintptr_t ProjectileTable(uintptr_t game) { (void)game; return (uintptr_t)projectileRows; }
static uintptr_t ApiProjectileRow(uint32_t type) { return projectileRows[type]; }
static int ModRank(const HfMod* mod) { (void)mod; return 0; }
#define RANK_EDITOR 2
#define HF_STATUS_BIND_HIT 1u
#include "../custom_status_direct.c"

static int seenNative;
static uint32_t nativeKey;
static void OriginalDamage(uint64_t combat, float* values, uint8_t* hit, uint32_t key)
{
    (void)combat;
    (void)values;
    nativeKey = key;
    ++seenNative;
    CsBlastStatusAdmitted(hit);
}

#if defined(__x86_64__) && defined(__linux__)
extern const char DirectPinnedReturn[], SplashPinnedReturn[];
extern void DirectPinnedCall(uint64_t, float*, uint8_t*, uint32_t);
extern void SplashPinnedCall(uint64_t, float*, uint8_t*, uint32_t);
static void (*const keepDirectProducer)(uint64_t,float*,uint8_t*,uint32_t) __attribute__((used)) = CsHitStatusProduce;
static void (*const keepSplashProducer)(uint64_t,float*,uint8_t*,uint32_t) __attribute__((used)) = CsBlastStatusProduce;
__asm__(".text\n"
    ".globl DirectPinnedCall\nDirectPinnedCall:\n"
    "sub $8,%rsp\ncall CsHitStatusProduce\n"
    ".globl DirectPinnedReturn\nDirectPinnedReturn:\nadd $8,%rsp\nret\n"
    ".globl SplashPinnedCall\nSplashPinnedCall:\n"
    "sub $8,%rsp\ncall CsBlastStatusProduce\n"
    ".globl SplashPinnedReturn\nSplashPinnedReturn:\nadd $8,%rsp\nret\n");

static uint8_t nestedData[0x24], queueData[16], requestData[16];
static uint32_t stockType=9;
static int Recipient(uint64_t world,uint32_t entity,HfsTarget* out)
{
    if (world != 5 || entity != 17) return 0;
    *out=(HfsTarget){17,77};
    return 1;
}

static void NativeNestedDirect(void* outer)
{
    assert(outer==nestedData);
    DirectPinnedCall(0,NULL,nestedData,stockType);
}

static void NativeNestedSplash(uint8_t* queue,const uint8_t* request)
{
    assert(queue==queueData && request==requestData);
    SplashPinnedCall(0,NULL,nestedData,4321);
}

static void CheckDirectReentry(void)
{
    projectileRows[stockType]=(uintptr_t)&stockType;
    g_csHitLive=1;
    g_csHitWorld=5;
    g_csHitBusy=true;
    const uint32_t id=17;
    memcpy(nestedData+0x20,&id,4);
    g_csHitGame=(uintptr_t)DirectPinnedReturn-HFHD_HIT_RETURN;
    g_csHitOriginal=NativeNestedDirect;
    g_csHitProduceOriginal=OriginalDamage;
    g_csHitRecipient=Recipient;
    CsHitStatusRefresh();
    CsHitStatusEvaluate(nestedData);
    assert(seenNative==1 && nativeKey==0 && !g_csHitCount && g_csHitWorld==5 && g_csHitBusy && !g_csStatusWitness);
    DirectPinnedCall(0,NULL,nestedData,stockType);
    assert(seenNative==2 && nativeKey==0 && g_csHitCount==1 && g_csHitBatch[0].target==17);
    puts("PASS nested direct stock call preserves the outer scope without enrolling its own contact");
}

static void CheckSplashReentry(void)
{
    CsBlastStatusContext outer={.world=5,.source=43};
    g_csBlastStatusLive=1;
    g_csBlastStatusContext=&outer;
    g_csBlastStatusGame=(uintptr_t)SplashPinnedReturn-HFBS_PRODUCE_CALLER;
    g_csBlastStatusEvaluateOriginal=NativeNestedSplash;
    g_csBlastStatusProduceOriginal=OriginalDamage;
    g_csBlastStatusRecipient=Recipient;
    const uint32_t id=17;
    memcpy(nestedData+0x20,&id,4);
    CsBlastStatusEvaluate(queueData,requestData);
    assert(seenNative==1 && nativeKey==4321 && !g_csBlastStatusBatch.count &&
        g_csBlastStatusContext==&outer && !g_csStatusWitness);
    SplashPinnedCall(0,NULL,nestedData,4321);
    assert(seenNative==2 && nativeKey==4321 && g_csBlastStatusBatch.count==1 &&
        g_csBlastStatusBatch.targets[0].entity==17 && g_csBlastStatusContext==&outer);
    g_csBlastStatusContext=NULL;
    puts("PASS nested splash stock call preserves the outer context without enrolling its own contact");
}
#endif

int main(int argc,char** argv)
{
#if defined(__x86_64__) && defined(__linux__)
    if (argc > 1 && argv[1][0]=='d') { CheckDirectReentry(); return 0; }
    if (argc > 1 && argv[1][0]=='s') { CheckSplashReentry(); return 0; }
#else
    (void)argc; (void)argv;
#endif

    static const uint32_t stock = 9, copy = PRJ_VANILLA;
    HfMod owner = {0}, replacing = {0};
    projectileRows[stock] = (uintptr_t)&stock;
    projectileRows[copy] = (uintptr_t)&copy;
    g_projectiles[0].mod = &owner;
    g_projectilesIn = 1;
    g_csHitLive = 1;
    CsHitStatusRefresh();
    assert(CsHitStatusGeneration(&owner, (HfsKey){HF_STATUS_BIND_HIT, stock, 0}));
    const HfhdSource row = CsHitStatusSource(copy);
    assert(row.generation && row.owner == &owner);
    assert(!CsHitStatusGeneration(&replacing, (HfsKey){HF_STATUS_BIND_HIT, copy, 0}));
    const HfhdReceipt accepted = {row, 5, 9, copy, 8};
    assert(CsHitStatusCurrent((void*)&accepted));
    g_projectiles[0].mod = &replacing;
    assert(!CsHitStatusCurrent((void*)&accepted));
    CsHitStatusRefresh();
    assert(CsHitStatusSource(copy).generation > row.generation);
    g_csHitProduceOriginal = OriginalDamage;
    uint8_t hit[0x24] = {0};
    CsHitStatusProduce(0, NULL, hit, copy);
    assert(seenNative == 1 && nativeKey == 0 && g_csHitCount == 0);
    assert(!CsHitStatusInstall(0, NULL));
    return 0;
}
