// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "../native_status_pulse.h"
#include "../native_status_indirect_owner.h"

#include "../native_status_projectile_queue.h"

static const HfniCredit kFixtureRaw={91,71,UINT64_C(0x123456701)};
static const HfniCredit kFixtureNormalized={91,41,UINT64_C(0x123456701)};
static const HfnqIndirect kFixtureIndirect={.sourceBirth=101,.ownerBirth=102,.avatarBirth=103,
    .handle=309,.avatar=41,.player=11};
static HfnqState fixtureQueue;
static unsigned fixtureProduced, fixtureResolveCalls;
static int fixtureWrongPeer;

static HfniCredit* FixtureResolve(uint64_t opaque,HfniCredit* out,uint32_t source,uint32_t owner,uint64_t peer)
{
    assert(!opaque && source==kFixtureRaw.source && owner==kFixtureRaw.owner && peer==kFixtureRaw.peer);
    ++fixtureResolveCalls;
    *out=kFixtureNormalized;
    if (fixtureWrongPeer) out->peer^=1u;
    return out;
}

static void FixturePut64(void* out,size_t at,uint64_t value) { memcpy((char*)out+at,&value,sizeof value); }

static int FixtureCurrent(void* owned) { return *(const int*)owned; }
static int FixtureRoom(void* opaque) { (void)opaque; return 1; }

static void FixtureInit(uint64_t queues,void* hit,uint32_t type,uint32_t kind,uint64_t creditRaw,void* actor,uint64_t pose)
{
    const HfnPulseCredit* credit=(const HfnPulseCredit*)(uintptr_t)creditRaw;
    assert(queues==1 && type==2 && !kind && actor && pose);
    assert(credit->source==kFixtureNormalized.source && credit->owner==kFixtureNormalized.owner && credit->peer==kFixtureRaw.peer);
    HfnPulseSetU32(hit,0,type);
    HfnPulseSetU32(hit,0x20,54);
    HfnPulseSetU32(hit,0x80,credit->source);
    HfnPulseSetU32(hit,0x100,credit->owner);
    FixturePut64(hit,0x110,credit->peer);
    HfnPulseSetF32(hit,0x98,100.f);
}

static float* FixtureValues(uint64_t unused,float* values,void* hit)
{
    (void)unused;
    assert(HfnPulseU32(hit,0x100)==kFixtureNormalized.owner && HfnPulseU64(hit,0x110)==kFixtureRaw.peer);
    values[0]=HfnPulseF32(hit,0x98);
    return values;
}

static void FixtureProduce(uint64_t queues,float* values,void* hit,uint32_t mode)
{
    assert(queues==1 && mode==0 && values[0]==50.f && HfnPulseU32(hit,0x20)==54);
    assert(((const unsigned char*)hit)[0x14]==1 && HfnPulseU32(hit,0x100)==kFixtureNormalized.owner);
    ++fixtureProduced;
}

static void FixtureQueueAndHit(uint32_t type)
{
    const HfmadExplosion request={{1,2,3},type,kFixtureRaw.source,kFixtureRaw.owner,kFixtureRaw.peer};
    HfnqIndirect found={0};
    HfnqSync(&fixtureQueue,101,1,0);
    HfnqAppend(&fixtureQueue,0,1,NULL,&request,&kFixtureIndirect);
    HfnqAppend(&fixtureQueue,1,2,&request,&request,&kFixtureIndirect);
    assert(HfnqOpen(&fixtureQueue,1) && !HfnqTake(&fixtureQueue,0,&request,&found) && !found.player);
    HfnqClose(&fixtureQueue,1);
    assert(HfnqOpen(&fixtureQueue,1) && HfnqTake(&fixtureQueue,0,&request,&found));
    assert(HfnqSameIndirect(&found,&kFixtureIndirect));
    HfnqIndirect stale=found;
    ++stale.handle;
    assert(!HfnqSameIndirect(&stale,&found));
    stale=found;
    ++stale.ownerBirth;
    assert(!HfnqSameIndirect(&stale,&found));
    stale=found;
    ++stale.avatarBirth;
    assert(!HfnqSameIndirect(&stale,&found));
    stale=found;
    ++stale.sourceBirth;
    assert(!HfnqSameIndirect(&stale,&found));
    assert(!HfnqTake(&fixtureQueue,0,&request,&found) && !found.player);
    HfnqClose(&fixtureQueue,0);
    assert(request.owner==kFixtureRaw.owner);
    HfniCredit normalized={0};
    const unsigned calls=fixtureResolveCalls;
    assert(HfniResolve(&kFixtureRaw,kFixtureIndirect.avatar,FixtureResolve,&normalized));
    assert(fixtureResolveCalls==calls+1);
    fixtureWrongPeer=1;
    HfniCredit refused={0};
    assert(!HfniResolve(&kFixtureRaw,kFixtureIndirect.avatar,FixtureResolve,&refused) && !refused.peer);
    fixtureWrongPeer=0;
    const HfnPulseInput in={.credit=normalized,.target=54,.unit=7,.damage=660,
        .actor=UINT32_MAX,.emptyEntity=UINT32_MAX,.scale=.5f};
    const HfnPulseWork work={FixtureCurrent,FixtureRoom,FixtureInit,FixtureValues,FixtureProduce};
    float carry=0;
    int targetOwned=0;
    const unsigned before=fixtureProduced;
    assert(!HfnPulseProduce(1,&work,&targetOwned,&in,&carry) && fixtureProduced==before);
    targetOwned=1;
    assert(HfnPulseProduce(1,&work,&targetOwned,&in,&carry) && fixtureProduced==before+1);
}


int main(void)
{
    const HfniCredit raw={91,71,UINT64_C(0x123456701)};
    HfniPlayer players[]={{raw.peer,11,41},{0x222,22,42}};
    assert(HfniPlayerOf(&raw,41,raw.peer,players,2)==11 &&
        "normally credited indirect ownership uses the real linked roster player");

    assert(HfniPlayerOf(&raw,41,0,players,2)==11);
    assert(!HfniPlayerOf(&raw,41,0x999,players,2) && !HfniPlayerOf(&raw,42,raw.peer,players,2));
    assert(!HfniPlayerOf(&raw,0,raw.peer,players,2) && !HfniPlayerOf(&raw,71,raw.peer,players,2));
    assert(!HfniPlayerOf(&raw,41,raw.peer,players,0));
    players[1].avatar=41;
    assert(!HfniPlayerOf(&raw,41,raw.peer,players,2));
    players[1].avatar=42; players[1].peer=raw.peer;
    assert(!HfniPlayerOf(&raw,41,raw.peer,players,2));
    players[1].peer=0x222;
    const HfniCredit zero={91,71,0};
    assert(!HfniPlayerOf(&zero,41,0,players,2));
    const HfniCredit native={91,41,raw.peer};
    assert(HfniNormalized(&raw,41,&native));
    assert(!HfniNormalized(&raw,42,&native));
    const HfniCredit wrongOwner={91,71,raw.peer}, wrongSource={71,41,raw.peer}, wrongPeer={91,41,0x222};
    assert(!HfniNormalized(&raw,41,&wrongOwner) && !HfniNormalized(&raw,41,&wrongSource) &&
        !HfniNormalized(&raw,41,&wrongPeer));
    FixtureQueueAndHit(50);
    FixtureQueueAndHit(424);
    puts("normal indirect ownership proves unique real caller, stock normalization and unchanged source/peer");
    return 0;
}
