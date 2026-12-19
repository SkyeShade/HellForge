/* Synthetic receipt contract only: the game image is never loaded and no native hook is installed. */
#include <assert.h>
#include <stdio.h>
#define HFS_REGISTRY_FIXTURE
#include "../custom_status_core.h"

#ifndef HFS_HIT_ADMISSION
int main(void)
{
    fputs("RED: no source-slot-recipient receipt binds the local decision to its originating hit\n", stderr);
    return 1;
}
#else
static HfsState s;
static int owner;

static HfsHitTrace Trace(HfsKey key, HfsTarget target, uint64_t ticket)
{
    return (HfsHitTrace){key, target, ticket, 42};
}

int main(void)
{
    /* Equal numeric source values still denote different things: projectile type vs explosion type. */
    HfsKey hit = {1, 21, 0}, blast = {2, 21, 0}, otherBlast = {2, 22, 0}, otherSlot = {2, 21, 1}, area = {3, 21, 0};
    HfsTarget diver = {9, 101}, reused = {9, 102}, other = {11, 201};
    unsigned h = HfsRegister(&s, &owner, "synthetic", "hit", "Hit", 3);
    unsigned b = HfsRegister(&s, &owner, "synthetic", "blast", "Blast", 5);
    assert(h && b && HfsBind(&s, hit, &owner, h, 12, 0) && HfsBind(&s, blast, &owner, b, 21, 0));
    assert(HfsBind(&s, otherBlast, &owner, h, 99, 0) && HfsBind(&s, otherSlot, &owner, h, 101, 0));
    assert(HfsBind(&s, area, &owner, b, 40, 0));
    HfsHitTrace pending = Trace(hit, diver, 123);
    HfsHitReceipt receipt = {Trace(blast, diver, 123), HFS_LOCAL_ACCEPTED};
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10));
    assert(!HfsActive(&s, diver, h, 10) && !HfsActive(&s, diver, b, 10) && pending.ticket == 123);
    receipt.trace = Trace(hit, reused, 123);
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10));
    receipt.trace = Trace(hit, diver, 124);
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10));
    receipt.trace = Trace(hit, diver, 123);
    assert(!HfsAcceptHit(&s, &pending, &receipt, 43, 10));
    receipt.disposition = HFS_NO_DECISION;
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10) && pending.ticket == 123);
    receipt.disposition = HFS_LOCAL_ACCEPTED;
    assert(HfsAcceptHit(&s, &pending, &receipt, 42, 10) && pending.ticket == 0);
    assert(HfsActive(&s, diver, h, 10)->strength == 12 && !HfsActive(&s, diver, b, 10));
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 11)); /* cannot refresh from a replay */
    assert(!HfsActive(&s, diver, h, 13));

    pending = Trace(blast, other, 124);
    receipt.trace = Trace(otherBlast, other, 124);
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10)); /* no leak between explosions sharing damage */
    receipt.trace = Trace(otherSlot, other, 124);
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10));
    receipt.trace = Trace(blast, diver, 124);
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10));
    receipt.trace = Trace(blast, other, 124);
    receipt.disposition = HFS_REMOTE_HANDOFF;
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10) && !pending.ticket);
    assert(!HfsActive(&s, other, b, 10));
    receipt.disposition = HFS_LOCAL_ACCEPTED;
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10));

    pending = Trace(blast, other, 125);
    receipt = (HfsHitReceipt){pending, HFS_REFUSED};
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10) && !pending.ticket);
    assert(!HfsActive(&s, other, b, 10));
    pending = Trace(blast, other, 126);
    receipt = (HfsHitReceipt){pending, HFS_LOCAL_ACCEPTED};
    assert(HfsAcceptHit(&s, &pending, &receipt, 42, 10));
    assert(HfsActive(&s, other, b, 10)->strength == 21 && !HfsActive(&s, other, h, 10));

    pending = Trace(area, diver, 127);
    receipt = (HfsHitReceipt){pending, HFS_LOCAL_ACCEPTED};
    assert(!HfsAcceptHit(&s, &pending, &receipt, 42, 10) && !HfsActive(&s, diver, b, 10));
    puts("Custom status admission: source, slot, recipient generation, world, local authority, refusal and replay.");
    return 0;
}
#endif
