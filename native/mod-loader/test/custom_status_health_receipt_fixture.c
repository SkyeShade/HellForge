/* Portable verification of a contact carried through the native health queue's pre-drain compaction. */
#include <assert.h>
#include <stdio.h>
#if __has_include("../custom_status_health_receipt.h")
#include "../custom_status_health_receipt.h"

static const HfsTarget target = {0x40000B, 0x1000000040000Bull};
static const HfsKey hit = {1, 276, 0};
static const HfqStamp a = {.target = 0x40000B, .kind = 0, .dealer = 8, .owner = 9, .amount = 80,
    .key = 0, .creditor = 0x45, .position = {0x3F800000, 0x40000000, 0x40400000}, .nativeGroup = 100, .groupKnown = 1};
static const HfqStamp z = {.target = 25, .kind = 4, .element = 1, .amount = 10, .nativeGroup = 101, .groupKnown = 1};
static const HfsHitTrace trace = {{1, 276, 0}, {0x40000B, 0x1000000040000Bull}, 11, 55};

static void MoveAndConsume(void)
{
    HfqBatch b = {0};
    HfqBegin(&b, 55, 42);
    const HfqStamp input[] = {z, a}, compacted[] = {a, z};
    assert(HfqPrepare(&b, 42, trace, a));
    assert(HfqPreCompact(&b, 55, 42, input, 2));
    assert(HfqPostCompact(&b, 55, 42, compacted, 2));
    HfsHitReceipt receipt = {0};
    assert(!HfqConsume(&b, &(HfqObservation){55, 41, 0, a, target, 100, 20, 1}, &receipt));
    assert(!HfqConsume(&b, &(HfqObservation){56, 42, 0, a, target, 100, 20, 1}, &receipt));
    assert(HfqConsume(&b, &(HfqObservation){55, 42, 0, a, target, 100, 20, 1}, &receipt));
    assert(HfsSameHit(trace, receipt.trace) && receipt.disposition == HFS_LOCAL_ACCEPTED);
    assert(!HfqConsume(&b, &(HfqObservation){55, 42, 0, a, target, 100, 20, 1}, &receipt));
}

static void DuplicatesAndRewrites(void)
{
    HfqBatch b = {0};
    HfsHitReceipt receipt = {0};
    const HfqStamp merged[] = {a}, duplicates[] = {a, a};
    HfqBegin(&b, 55, 42);
    assert(HfqPrepare(&b, 42, trace, a));
    assert(HfqPreCompact(&b, 55, 42, duplicates, 2));
    assert(HfqPostCompact(&b, 55, 42, merged, 1));
    assert(!HfqConsume(&b, &(HfqObservation){55, 42, 0, a, target, 100, 20, 1}, &receipt));
    HfqBegin(&b, 55, 43);
    assert(HfqPrepare(&b, 43, trace, a));
    assert(HfqPreCompact(&b, 55, 43, merged, 1));
    assert(HfqPostCompact(&b, 55, 43, duplicates, 2));
    assert(!HfqConsume(&b, &(HfqObservation){55, 43, 0, a, target, 100, 20, 1}, &receipt));
    HfqBegin(&b, 55, 44);
    assert(HfqPrepare(&b, 44, trace, a));
    HfsHitTrace second = {hit, target, 12, 55};
    assert(!HfqPrepare(&b, 44, second, a)); /* same stamp seen twice by admitted-source capture */
    assert(HfqPreCompact(&b, 55, 44, merged, 1));
    assert(HfqPostCompact(&b, 55, 44, merged, 1));
    assert(!HfqConsume(&b, &(HfqObservation){55, 44, 0, a, target, 100, 20, 1}, &receipt));
    HfqBegin(&b, 55, 45);
    assert(HfqPrepare(&b, 45, trace, a));
    assert(HfqPreCompact(&b, 55, 45, merged, 1));
    HfqStamp changed = a;
    changed.position[1]++;
    assert(HfqPostCompact(&b, 55, 45, &changed, 1));
    assert(!HfqConsume(&b, &(HfqObservation){55, 45, 0, changed, target, 100, 20, 1}, &receipt));
}

static void ConflictsRetireEveryContributingIdentity(void)
{
    HfqBatch b = {0};
    HfsHitReceipt receipt = {0};
    HfqStamp other = a;
    other.key = 1; other.nativeGroup = 110;
    const HfqStamp rows[] = {a, other};
    HfsHitTrace second = trace;
    second.ticket++;
    HfqBegin(&b, 55, 53);
    assert(HfqPrepare(&b, 53, trace, a) && HfqPrepare(&b, 53, second, other));
    assert(!HfqPrepare(&b, 53, second, a)); /* same row as first, same ticket as second */
    assert(HfqPreCompact(&b, 55, 53, rows, 2) && HfqPostCompact(&b, 55, 53, rows, 2));
    assert(!HfqConsume(&b, &(HfqObservation){55, 53, 0, a, target, 100, 20, 1}, &receipt));
    assert(!HfqConsume(&b, &(HfqObservation){55, 53, 1, other, target, 100, 20, 1}, &receipt));
    HfqBegin(&b, 56, 1);
    HfqBegin(&b, 55, 54); /* old world cannot reopen a legitimate old receipt */
    assert(!HfqPrepare(&b, 54, trace, a));
}

static void AdmissionGates(void)
{
    HfqBatch b = {0};
    HfsHitReceipt receipt = {0};
    HfqStamp after = a;
    HfqBegin(&b, 55, 46);
    assert(!HfqConsume(&b, &(HfqObservation){55, 46, 0, a, target, 100, 20, 1}, &receipt));
    assert(HfqPrepare(&b, 46, trace, a));
    assert(!HfqPostCompact(&b, 55, 46, &after, 1));
    assert(!HfqPreCompact(&b, 55, 46, &after, 17)); /* never read past proven bounded batch */
    HfqBegin(&b, 55, 47);
    assert(HfqPrepare(&b, 47, trace, a) && HfqPreCompact(&b, 55, 47, &after, 1) && HfqPostCompact(&b, 55, 47, &after, 1));
    assert(!HfqConsume(&b, &(HfqObservation){55, 47, 0, a, target, 100, 95, 0}, &receipt));
    assert(!HfqConsume(&b, &(HfqObservation){55, 47, 0, a, target, 100, 20, 1}, &receipt)); /* unauthoritative consumption is terminal */
    HfqBegin(&b, 55, 48);
    assert(HfqPrepare(&b, 48, trace, a) && HfqPreCompact(&b, 55, 48, &after, 1) && HfqPostCompact(&b, 55, 48, &after, 1));
    HfsTarget recycled = target; recycled.incarnation++;
    assert(!HfqConsume(&b, &(HfqObservation){55, 48, 0, a, recycled, 100, 95, 1}, &receipt));
    HfqBegin(&b, 55, 49);
    assert(HfqPrepare(&b, 49, trace, a) && HfqPreCompact(&b, 55, 49, &after, 1) && HfqPostCompact(&b, 55, 49, &after, 1));
    assert(!HfqConsume(&b, &(HfqObservation){55, 49, 0, a, target, 100, 100, 1}, &receipt));
    HfqBegin(&b, 55, 50);
    assert(HfqPrepare(&b, 50, trace, a) && HfqPreCompact(&b, 55, 50, &after, 1) && HfqPostCompact(&b, 55, 50, &after, 1));
    assert(!HfqConsume(&b, &(HfqObservation){55, 50, 0, a, target, 100, 0, 1}, &receipt)); /* dead/drained recipient isn't a live status target */
}

#ifdef HFQ_NATIVE_GROUP
static void NativeGroupCollision(void)
{
    unsigned char bytes[40];
    for (unsigned i = 0; i < sizeof bytes; i++) bytes[i] = (unsigned char)i;
    assert(HfqNativeGroupOf(bytes) == 0x7F3F408Bu);
    memset(bytes, 0, sizeof bytes);
    assert(HfqNativeGroupOf(bytes) == 0xAAD4716Cu);
    HfqBatch b = {0};
    HfsHitReceipt receipt = {0};
    HfqStamp input[] = {a, z};
    input[1].nativeGroup = a.nativeGroup; /* different immutable record, same native pre-compaction group */
    HfqBegin(&b, 55, 51);
    assert(HfqPrepare(&b, 51, trace, a));
    assert(HfqPreCompact(&b, 55, 51, input, 2));
    assert(HfqPostCompact(&b, 55, 51, &a, 1));
    assert(!HfqConsume(&b, &(HfqObservation){55, 51, 0, a, target, 100, 20, 1}, &receipt));
    HfqBegin(&b, 55, 52);
    assert(HfqPrepare(&b, 52, trace, a));
    input[1].groupKnown = 0;
    assert(!HfqPreCompact(&b, 55, 52, input, 2));
}
#endif

int main(void)
{
    MoveAndConsume();
    DuplicatesAndRewrites();
    AdmissionGates();
    ConflictsRetireEveryContributingIdentity();
#ifdef HFQ_NATIVE_GROUP
    NativeGroupCollision();
#else
    fputs("RED: distinct receipts with the same native grouping hash are not ruled out\n", stderr);
    return 7;
#endif
    puts("PASS contact moved, seen once, bounded, unambiguous, same owned living recipient with positive HP loss");
}
#else
int main(void)
{
    fputs("RED: no provenance-safe contact receipt carries the source through health queue compaction\n", stderr);
    return 7;
}
#endif
