// SPDX-License-Identifier: GPL-3.0-or-later
/* Synthetic queue location only. The held worker does not call the original game. */
#include "../hellforge_modloader.c"
#undef NDEBUG
#include <assert.h>

typedef struct FixtureOverlap {
    void* queue;
    HANDLE inside, done;
} FixtureOverlap;

static DWORD WINAPI SilentAppend(void* context)
{
    FixtureOverlap* f=context;
    HfnqProbe before={0};
    CsNsProjectileEnqueueBegin(f->queue,&before);
    assert(before.foreign && !before.queue);
    assert(SetEvent(f->inside));
    assert(WaitForSingleObject(f->done,5000)==WAIT_OBJECT_0);
    CsNsProjectileEnqueueEnd(&before,0,NULL,NULL);
    return 0;
}

int main(void)
{
    uint8_t queue[HFMAD_REQUEST_BASE+HFMAD_REQUEST_STRIDE]={0}, other[HFMAD_REQUEST_BASE]={0};
    uintptr_t activeQueue=(uintptr_t)queue;
    g_eventsGame=(uintptr_t)&activeQueue-COVER_EXPLOSIONS;
    g_gameThread=GetCurrentThreadId();
    uint64_t before=0,after=0;
    assert(CsNsProjectileIdleEpoch(&before));
    HfnqProbe foreign={0};
    CsNsProjectileForeignBegin(other,&foreign);
    assert(!foreign.foreign && CsNsProjectileSameEpoch(before));

    FixtureOverlap f={.queue=queue,.inside=CreateEventW(NULL,FALSE,FALSE,NULL),.done=CreateEventW(NULL,FALSE,FALSE,NULL)};
    assert(f.inside && f.done);
    HANDLE worker=CreateThread(NULL,0,SilentAppend,&f,0,NULL);
    assert(worker && WaitForSingleObject(f.inside,5000)==WAIT_OBJECT_0);
    /* The request observer may see an append before the gather observer comes online. */
    assert(!InterlockedExchange(&g_csProjectileGatherLive,1));
    /* The queued count and exact row bytes have never changed, but any claim made before
     * or during the overlapping producer must still fail. Sampling cannot unmark it. */
    assert(!CsNsProjectileIdleEpoch(&after) && !CsNsProjectileSameEpoch(before));
    assert(!CsNsProjectileIdleEpoch(&after) && !CsNsProjectileSameEpoch(before));
    assert(SetEvent(f.done) && WaitForSingleObject(worker,5000)==WAIT_OBJECT_0);
    assert(CsNsProjectileIdleEpoch(&after) && after==before+2 && !CsNsProjectileSameEpoch(before));

    HfnqProbe a={0},b={0};
    CsNsProjectileForeignBegin(queue,&a);
    CsNsProjectileForeignBegin(queue,&b);
    assert(a.foreign && b.foreign);
    CsNsProjectileForeignEnd();
    assert(!CsNsProjectileIdleEpoch(&after));
    CsNsProjectileForeignEnd();
    assert(CsNsProjectileIdleEpoch(&after) && after==before+6);
    CloseHandle(worker);
    CloseHandle(f.inside);
    CloseHandle(f.done);
    puts("projectile observer rejects actual concurrent and nested producers without queue writes");
}
