// SPDX-License-Identifier: GPL-3.0-or-later
#define main PriorNativeFixture
#include "custom_status_blast_status_native_fixture.c"
#undef main

#define BEAM_TABLE 0x37c8250u
#define BEAM_VANILLA 31u
#define BA_MAX_NEW 4u
#define HF_STATUS_BIND_BEAM 5u
#define HF_STATUS_BIND_HIT 1u
#define RANK_EDITOR 1u
typedef int SRWLOCK;
static SRWLOCK g_csLock;
static void AcquireSRWLockShared(SRWLOCK* lock) { assert(!*lock); *lock=1; }
static void ReleaseSRWLockShared(SRWLOCK* lock) { assert(*lock==1);*lock=0; }
#define AcquireSRWLockExclusive AcquireSRWLockShared
#define ReleaseSRWLockExclusive ReleaseSRWLockShared
static int ModRank(const HfMod* mod) { (void)mod;return 0; }
static struct {
    uint8_t* list;
    uint32_t count;
    struct { HfMod* mod; uintptr_t row; } added[BA_MAX_NEW];
} g_beams;
static int BeamTypeUsable(uint32_t type) { return type < BEAM_VANILLA + g_beams.count; }
static uintptr_t ApiBeamRow(uint32_t type) { return type >= BEAM_VANILLA ? g_beams.added[type-BEAM_VANILLA].row : 0; }
static size_t FarJump(uint8_t* dst,uint64_t target)
{
    const uint8_t jump[] = {0xff,0x25,0,0,0,0};
    memcpy(dst,jump,sizeof jump); memcpy(dst+sizeof jump,&target,8);return 14;
}
#include "../custom_status_beam.c"

static unsigned nativeCalls, accept, targetValid=1;
static uint32_t expectedStock;
static uint8_t packet[256], otherPacket[256];
static void Native(uint64_t combat,float* values,uint8_t* hit,uint32_t zero)
{
    assert(combat==77 && values[1]==5.f && (hit==packet || hit==otherPacket) && !zero);
    assert(hit[0xc0]==0);
    ++nativeCalls;
    if (accept) CsBlastStatusAdmitted(hit);
    CsNativePair observed;
    memcpy(&observed,hit+0xc0,sizeof observed);
    assert(observed.id==expectedStock && (!expectedStock || observed.strength==3));
}
static int Target(uint64_t world,uint32_t entity,HfsTarget* result)
{
    if (!targetValid || world!=5 || entity!=17) return 0;
    *result=(HfsTarget){17,123};return 1;
}
static void NestedNative(void* system)
{
    assert(system==packet);
    float values[]={0,5.f};
    CsBeamStatusForward(77,values,otherPacket,19,HFBEAM_PERIODIC);
}

static void CheckPassThroughReentry(void)
{
    accept=1;
    g_csBeamOriginal=NestedNative;
    g_csBeamBusy=true;
    CsBeamStatusEvaluate(packet);
    assert(!g_csBeamCount && nativeCalls==1 && g_csBeamWorld==5 && g_csBeamBusy);
    g_csBeamBusy=false;
    float values[]={0,5.f};
    CsBeamStatusForward(77,values,packet,19,HFBEAM_PERIODIC);
    assert(g_csBeamCount==1 && nativeCalls==2 && g_csBeamWorld==5);
    puts("PASS nested stock-only beam call cannot enqueue in its outer custom evaluation");
}

int main(int argc,char** argv)
{
    static uint32_t stockRow=19, copiedRow=31;
    static uintptr_t table[BEAM_VANILLA+BA_MAX_NEW];
    HfMod copy={0};
    g_beams.list=(uint8_t*)table;
    g_beams.count=1;
    g_beams.added[0].mod=&copy;
    g_beams.added[0].row=(uintptr_t)&copiedRow;
    table[19]=(uintptr_t)&stockRow; table[31]=(uintptr_t)&copiedRow;
    g_csBeamLive=1;
    g_csBeamProduceOriginal=Native;
    g_csBeamRecipient=Target;
    CsBeamStatusRefresh();
    assert(CsBeamStatusGeneration(&copy,(HfsKey){HF_STATUS_BIND_BEAM,31,0}) &&
        !CsBeamStatusGeneration(&copy,(HfsKey){HF_STATUS_BIND_HIT,31,0}));
    uint32_t id=17;memcpy(packet+0x20,&id,4);memcpy(otherPacket+0x20,&id,4);
    const float values[]={0,5.f};
    g_csBeamWorld=5;
    accept=1;
    for (unsigned i=0;i<HFBEAM_LIMIT+1;++i) CsBeamStatusForward(77,(float*)values,packet,19,HFBEAM_IMMEDIATE);
    assert(!g_csBeamCount && !g_csBeamOverflow && nativeCalls==HFBEAM_LIMIT+1);
    fixtureSnapshot=(CsSlotSnapshot){.stock={{7,3},{0,0},{0,0},{0,0}},.replaceMask=1};
    expectedStock=7;
    CsBeamStatusForward(77,(float*)values,packet,19,HFBEAM_IMMEDIATE);
    assert(!g_csBeamCount && !g_csBeamOverflow && !packet[0xc0]);
    expectedStock=nativeCalls=0;
    fixtureSnapshot=(CsSlotSnapshot){.named={{&copy,7,3}},.replaceMask=1};
    if (argc > 1 && argv[1][0] == 'n') { CheckPassThroughReentry(); return 0; }
    accept=0;
    CsBeamStatusForward(77,(float*)values,packet,19,HFBEAM_IMMEDIATE);
    assert(!g_csBeamCount && nativeCalls==1);
    accept=1;
    CsBeamStatusForward(77,(float*)values,packet,19,HFBEAM_IMMEDIATE);
    CsBeamStatusForward(77,(float*)values,otherPacket,19,HFBEAM_IMMEDIATE);
    assert(g_csBeamCount==2 && nativeCalls==3);
    CsBeamStatusForward(77,(float*)values,packet,31,HFBEAM_PERIODIC);
    assert(g_csBeamCount==3 && nativeCalls==4);
    CsBeamStatusForward(77,(float*)values,packet,31,33);
    assert(g_csBeamCount==3 && nativeCalls==5);
    assert(CsBeamStatusCurrent(&g_csBeamBatch[2]));
    copy.gone=1;
    assert(!CsBeamStatusCurrent(&g_csBeamBatch[2]) && CsBeamStatusCurrent(&g_csBeamBatch[0]));
    targetValid=0;
    g_csBeamCount=0;
    CsBeamStatusForward(77,(float*)values,packet,19,HFBEAM_PERIODIC);
    assert(!g_csBeamCount && nativeCalls==6);
    puts("PASS exact beam branches, zero stock status passthrough, refusal, same-type simultaneous occurrences, stock/copy identity");
}
