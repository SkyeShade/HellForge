// SPDX-License-Identifier: GPL-3.0-or-later
/* Included after the status registry. Only the game thread mutates fields or calls mod code. */
#include <float.h>
#include <stdlib.h>

typedef struct CsNativeVolumeState
{
    HfnvField fields[HFS_AREAS];
    uint64_t incarnation, frame, liveFrame, joinedFrame;
} CsNativeVolumeState;

typedef struct CsNativeVolumeGuard
{
    const HfnvField* captured;
    CsNativeVolumeState* state;
    int (*sourceCurrent)(const HfnvField*);
} CsNativeVolumeGuard;


typedef struct CsNativeProfileScope
{
    uint64_t world;
    HfsTarget target;
    uintptr_t output;
    const HfnvReceivers* receivers;
    const HfnvField* field;
} CsNativeProfileScope;

static int (*g_csNativeProfileRead)(const void*,HfStatusReceiverProfile*);
static int (*g_csNativePulseStage)(const void*,HfMod*,const HfStatusNativePulse*,CsPulse*);

static inline HfsFieldKey CsNativeVolumeBornPicked(CsNativeVolumeState* s,uint64_t world,uint32_t source,
    uint64_t generation,uint32_t serial,const HfsLayer* captured)
{
    HfsFieldKey key = {0};
    if (!s || !CsOnGameThread() || !CsLifecycleAllowed() || !world || !source || !generation || s->incarnation == UINT64_MAX) return key;
    unsigned slot = HFS_AREAS;
    for (unsigned i = 0; i < HFS_AREAS; ++i)
    {
        const HfnvField* f = &s->fields[i];
        if (!f->key.incarnation) { if (slot == HFS_AREAS) slot = i; }
        else if (f->key.world == world && f->serial == serial) return key;
    }
    if (slot == HFS_AREAS) return key;
    key = (HfsFieldKey){HFNV_DOMAIN + slot, world, ++s->incarnation};
    AcquireSRWLockExclusive(&g_csLock);
    const int made=HfsAreaMadeWithChoices(&g_cs,(HfsKey){HF_STATUS_BIND_NATIVE_AREA,source,0},key,DBL_MAX,captured);
    ReleaseSRWLockExclusive(&g_csLock);
    if (!made) return (HfsFieldKey){0};
    s->fields[slot] = (HfnvField){.key=key,.generation=generation,.serial=serial,.source=source};
    return key;
}

static inline HfsFieldKey CsNativeVolumeBorn(CsNativeVolumeState* s,uint64_t world,uint32_t source,
    uint64_t generation,uint32_t serial)
{
    return CsNativeVolumeBornPicked(s,world,source,generation,serial,NULL);
}

static inline void CsNativeVolumeRetire(CsNativeVolumeState* s, HfsFieldKey key)
{
    if (!s || !CsOnGameThread() || !HfnvOwned(key)) return;
    HfnvField* f = &s->fields[key.field - HFNV_DOMAIN];
    if (!key.incarnation || !HfnvSameField(f->key, key)) return;
    *f = (HfnvField){0};
    AcquireSRWLockExclusive(&g_csLock);
    HfsAreaRetire(&g_cs, key);
    ReleaseSRWLockExclusive(&g_csLock);
}

static int CsNativeVolumeSerialOrder(const void* a, const void* b)
{
    const uint32_t x = *(const uint32_t*)a, y = *(const uint32_t*)b;
    return (x > y) - (x < y);
}

/* The scheduler owns frame and query storage until all native workers join. Repeated publication
 * is refused until the preceding frame joins and retires. */
static inline int CsNativeVolumeFrame(CsNativeVolumeState* s, uint64_t world, HfnvFrame* frame)
{
    if (!s || !frame || !CsOnGameThread() || !CsLifecycleAllowed() || !world || s->liveFrame || s->frame == UINT64_MAX) return 0;
    frame->joined = 0;
    frame->count = frame->zeroCount = 0;
    frame->world = world;
    frame->ticket = s->liveFrame = ++s->frame;
    for (unsigned i = 0; i < HFS_AREAS; ++i)
    {
        const HfnvField* f = &s->fields[i];
        if (!f->key.incarnation) continue;
        if (f->key.world != world) CsNativeVolumeRetire(s, f->key);
        else
        {
            frame->fields[frame->count++] = *f;
            if (f->zeroOnly) frame->zeroSerials[frame->zeroCount++] = f->serial;
        }
    }
    if (frame->zeroCount > 1) qsort(frame->zeroSerials,frame->zeroCount,sizeof(uint32_t),CsNativeVolumeSerialOrder);
    return 1;
}

static inline int CsNativeVolumeJoin(CsNativeVolumeState* s, HfnvFrame* frame)
{
    if (!s || !frame || !CsOnGameThread() || !CsLifecycleAllowed() || !frame->ticket ||
        s->liveFrame != frame->ticket || s->joinedFrame) return 0;
    s->joinedFrame = frame->ticket;
    frame->joined = 1;
    return 1;
}

static inline void CsNativeVolumeEnd(CsNativeVolumeState* s, const HfnvFrame* frame)
{
    if (!s || !frame || !CsOnGameThread() || !CsLifecycleAllowed() || !frame->ticket ||
        s->joinedFrame != frame->ticket || s->liveFrame != frame->ticket) return;
    s->liveFrame = s->joinedFrame = 0;
}

static int CsNativeVolumeCurrent(void* opaque)
{
    const CsNativeVolumeGuard* guard = opaque;
    const HfnvField* old = guard->captured;
    if (!HfnvOwned(old->key)) return 0;
    const HfnvField* now = &guard->state->fields[old->key.field - HFNV_DOMAIN];
    return HfnvSameField(now->key, old->key) && now->serial == old->serial && now->source == old->source &&
        now->generation == old->generation && guard->sourceCurrent(old) == 1;
}

/* The field's author/editor choices are captured at birth, just like its native template.
 * Missing or retired choices should not start recipient checks or the effect sweep. */
static unsigned CsNativeVolumeSlots(HfsFieldKey key)
{
    unsigned mask = 0;
    AcquireSRWLockShared(&g_csLock);
    const HfsArea* area = HfsAreaOf(&g_cs,key);
    if (area)
        for (unsigned i = 0; i < 4; ++i)
            if (area->slots[i].id && HfsId(&g_cs,area->slots[i].id)) mask |= 1u << i;
    ReleaseSRWLockShared(&g_csLock);
    return mask;
}

/* Consume the receiver's query exactly once, after the worker join. The caller must resolve
 * the same output object back to its live receiver at this boundary, not a nearby actor. */
static inline unsigned CsNativeVolumeDrain(CsNativeVolumeState* s, const HfnvFrame* frame, HfnvQuery* q,
    uintptr_t output, const HfnvReceivers* receivers, HfsTarget currentTarget, int (*sourceCurrent)(const HfnvField*))
{
    if (!CsOnGameThread() || !CsLifecycleAllowed() || !s || !frame || !q || !q->ticket || s->joinedFrame != frame->ticket || !frame->ticket) return 0;
    uint64_t ticket = q->ticket, world = 0;
    double now = 0;
    q->ticket = 0;
    if (q->failed || ticket != frame->ticket || ticket != s->liveFrame || !output || q->output != output ||
        HfnvOutputEntity(receivers, output) != currentTarget.entity || !HfsSame(q->target, currentTarget) || !sourceCurrent || !CsReadStatusClock(&world, &now) ||
        frame->world != world || !g_csNativeAreaRecipientValid) return 0;
    unsigned applied = 0;
    for (unsigned i = 0; i < q->count; ++i)
    {
        const HfnvContact c = q->contacts[i];
        if (c.index >= frame->count) return applied;
        const HfnvField* f = &frame->fields[c.index];
        const CsNativeProfileScope profile={world,currentTarget,output,receivers,f};
        CsNativeVolumeGuard guard = {f, s, sourceCurrent};
        const unsigned slots = CsNativeVolumeSlots(f->key);
        for (unsigned slot = 0; slot < 4; ++slot)
        {
            if (!(slots & (1u << slot))) continue;
            const CsContact hit = {{HF_STATUS_BIND_NATIVE_AREA, f->source, slot}, currentTarget, f->key, world, now, c.weight,
                NULL, 0, c.zeroDepth,{g_csNativeProfileRead,&profile,g_csNativePulseStage}};
            if (CsApplyContactChecked(&hit,CsNativeVolumeCurrent,&guard)) ++applied;
        }
    }
    return applied;
}
