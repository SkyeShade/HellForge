#pragma once

#include "custom_status_core.h"

#define HFQ_MAX 16u
#define HFQ_NATIVE_GROUP
typedef struct HfqStamp
{
    uint32_t target, kind, element, dealer, owner, key;
    int32_t amount;
    uint64_t creditor;
    uint32_t position[3]; /* exact engine float bits, not compared with rounded units */
    uint32_t nativeGroup;
    int groupKnown;
} HfqStamp;
typedef struct HfqContact
{
    HfsHitTrace trace;
    HfqStamp stamp;
    unsigned stage; /* private state; never passed by a mod */
    unsigned currentOrdinal;
} HfqContact;
typedef struct HfqBatch
{
    uint64_t world, epoch;
    unsigned count, phase;
    HfqContact contacts[HFQ_MAX];
} HfqBatch;

typedef struct HfqObservation
{
    uint64_t world, epoch;
    unsigned ordinal;
    HfqStamp row;
    HfsTarget recipient;
    int32_t before, after;
    int locallyOwned;
} HfqObservation;

enum { HFQ_CLOSED, HFQ_PRODUCING, HFQ_BEFORE_COMPACTION, HFQ_AFTER_COMPACTION };
enum { HFQ_REJECTED, HFQ_PREPARED, HFQ_PRE_UNIQUE, HFQ_POST_UNIQUE };

/* The reviewed compactor hashes 40 little-endian bytes and retains only the high 32 bits. A shared group is a
 * reason to refuse attribution, never proof that two events are the same. */
static inline uint32_t HfqNativeGroupOf(const unsigned char prefix[40])
{
    const uint64_t mul = UINT64_C(0xC6A4A7935BD1E995);
    uint64_t h = UINT64_C(0x09BA2F0658CC7F48);
    for (unsigned i = 0; i < 40; i += 8)
    {
        uint64_t word = 0;
        for (unsigned byte = 0; byte < 8; byte++) word |= (uint64_t)prefix[i + byte] << (8 * byte);
        word *= mul;
        word = (word ^ (word >> 47)) * mul;
        h = (h ^ word) * mul;
    }
    return (uint32_t)(((h ^ (h >> 47)) * mul) >> 32);
}

static inline int HfqSameStamp(HfqStamp a, HfqStamp b)
{
    return a.target == b.target && a.kind == b.kind && a.element == b.element && a.dealer == b.dealer &&
        a.owner == b.owner && a.key == b.key && a.amount == b.amount && a.creditor == b.creditor &&
        a.position[0] == b.position[0] && a.position[1] == b.position[1] && a.position[2] == b.position[2];
}

static inline void HfqBegin(HfqBatch* b, uint64_t world, uint64_t epoch)
{
    if (!world || !epoch || world < b->world || (b->world == world && epoch <= b->epoch))
    {
        b->phase = HFQ_CLOSED;
        return;
    }
    *b = (HfqBatch){.world = world, .epoch = epoch, .phase = HFQ_PRODUCING};
}

/* One registration per independently attested source contact, not per configured status slot. Store the resolved
 * native source outside the physical queue, whose pointer is unstable. No region beyond the bounded phase can deliver. */
static inline int HfqPrepare(HfqBatch* b, uint64_t epoch, HfsHitTrace contact, HfqStamp stamp)
{
    if (b->phase != HFQ_PRODUCING || b->epoch != epoch || b->world != contact.world || !contact.ticket ||
        !HfsKeyValid(contact.key) || contact.key.kind == 3 || !contact.target.entity || contact.target.entity == UINT32_MAX ||
        !contact.target.incarnation || contact.target.entity != stamp.target || stamp.amount <= 0 || stamp.groupKnown != 1) return 0;
    int conflict = 0;
    for (unsigned i = 0; i < b->count; i++)
    {
        HfqContact* old = &b->contacts[i];
        if (HfqSameStamp(old->stamp, stamp) || old->trace.ticket == contact.ticket)
        {
            old->stage = HFQ_REJECTED;
            conflict = 1;
        }
    }
    if (conflict) return 0;
    if (b->count == HFQ_MAX)
    {
        b->phase = HFQ_CLOSED; /* untracked contacts may overlap one we remembered */
        return 0;
    }
    b->contacts[b->count++] = (HfqContact){contact, stamp, HFQ_PREPARED, 0};
    return 1;
}

static inline int HfqGroupsKnown(const HfqStamp* rows, unsigned count)
{
    for (unsigned i = 0; i < count; i++) if (rows[i].groupKnown != 1) return 0;
    return 1;
}

static inline int HfqFindUnique(HfqContact* candidate, const HfqStamp* rows, unsigned count, int before)
{
    unsigned matches = 0, group = 0;
    for (unsigned j = 0; j < count; j++)
    {
        int nativeSibling = before && candidate->stamp.nativeGroup == rows[j].nativeGroup;
        if (nativeSibling) group++;
        if (HfqSameStamp(candidate->stamp, rows[j]) && (!before || nativeSibling))
        {
            candidate->currentOrdinal = j;
            matches++;
        }
    }
    return matches == 1 && (!before || group == 1);
}

/* The whole bounded phase is required; a duplicate might be discarded during compaction. */
static inline int HfqObservePhase(HfqBatch* b, uint64_t world, uint64_t epoch,
    const HfqStamp* rows, unsigned count, unsigned phase)
{
    if (!world || b->world != world || b->epoch != epoch || phase != b->phase + 1) return 0;
    int before = phase == HFQ_BEFORE_COMPACTION;
    if (count > HFQ_MAX || (count && !rows) || (before && !HfqGroupsKnown(rows, count)))
    {
        b->phase = HFQ_CLOSED;
        return 0;
    }
    const unsigned need = before ? HFQ_PREPARED : HFQ_PRE_UNIQUE;
    const unsigned next = before ? HFQ_PRE_UNIQUE : HFQ_POST_UNIQUE;
    for (unsigned i = 0; i < b->count; i++)
    {
        HfqContact* candidate = &b->contacts[i];
        if (candidate->stage == need) candidate->stage = HfqFindUnique(candidate, rows, count, before) ? next : HFQ_REJECTED;
    }
    b->phase = phase;
    return 1;
}

static inline int HfqPreCompact(HfqBatch* b, uint64_t world, uint64_t epoch, const HfqStamp* rows, unsigned n)
{ return HfqObservePhase(b, world, epoch, rows, n, HFQ_BEFORE_COMPACTION); }

static inline int HfqPostCompact(HfqBatch* b, uint64_t world, uint64_t epoch, const HfqStamp* rows, unsigned n)
{ return HfqObservePhase(b, world, epoch, rows, n, HFQ_AFTER_COMPACTION); }

/* Consume only the actual row at this phase's unique ordinal, with proof of the exact living local recipient after
 * original native consumption. A real seen refusal consumes this contact too. A marker receipt is not a stock status. */
static inline int HfqConsume(HfqBatch* b, const HfqObservation* o, HfsHitReceipt* receipt)
{
    if (!o || !o->world || b->phase != HFQ_AFTER_COMPACTION || b->world != o->world || b->epoch != o->epoch ||
        o->ordinal >= HFQ_MAX) return 0;
    for (unsigned i = 0; i < b->count; i++)
    {
        HfqContact* candidate = &b->contacts[i];
        if (candidate->stage != HFQ_POST_UNIQUE || candidate->currentOrdinal != o->ordinal) continue;
        candidate->stage = HFQ_REJECTED;
        if (!receipt || o->locallyOwned != 1 || o->after <= 0 || o->before <= o->after ||
            !HfsSame(o->recipient, candidate->trace.target) || !HfqSameStamp(o->row, candidate->stamp)) return 0;
        *receipt = (HfsHitReceipt){candidate->trace, HFS_LOCAL_ACCEPTED};
        return 1;
    }
    return 0;
}
