// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string.h>
#include "native_explosion_request.h"

#define HFNQ_PENDING_COUNT 0x20u
#define HFNQ_MAX_KICKED 8u

typedef struct HfnqProbe {
    uint64_t world;
    uintptr_t queue;
    uint32_t pending;
    uint64_t epoch;
    int foreign;
} HfnqProbe;

typedef struct HfnqIndirect {
    uint64_t sourceBirth, ownerBirth, avatarBirth;
    uint32_t handle, avatar, player;
} HfnqIndirect;

typedef struct HfnqReceipt {
    HfmadExplosion request;
    HfnqIndirect indirect;
} HfnqReceipt;

static int HfnqSameIndirect(const HfnqIndirect* a,const HfnqIndirect* b)
{
    return a->sourceBirth==b->sourceBirth && a->ownerBirth==b->ownerBirth &&
        a->avatarBirth==b->avatarBirth && a->handle==b->handle &&
        a->avatar==b->avatar && a->player==b->player;
}

static int HfnqAdmit(int observed,const HfnqIndirect* saved,const HfnqIndirect* live)
{
    return observed && (!saved->player || (live && HfnqSameIndirect(saved,live)));
}

typedef struct HfnqState {
    uint64_t world;
    uintptr_t queue;
    uint32_t pending, wave, next;
    HfnqReceipt observed[HFMAD_REQUEST_LIMIT];
} HfnqState;

_Static_assert(sizeof(HfmadExplosion)==32, "the native explosion request prefix");

static void HfnqForget(HfnqState* s)
{
    memset(s->observed,0,sizeof s->observed);
    s->wave=s->next=0;
}

static void HfnqSync(HfnqState* s,uint64_t world,uintptr_t queue,uint32_t pending)
{
    if (s->world==world && s->queue==queue && s->pending==pending) return;
    HfnqForget(s);
    s->world=world;
    s->queue=queue;
    s->pending=pending;
}

static int HfnqIdle(uint64_t first,uint32_t inFlight,uint64_t last)
{
    return !inFlight && first==last;
}

/* Structural check only. The producer validates the native roster owner and
 * solo versus peer credit before passing observed row bytes to HfnqAppend. */
static int HfnqSourceValid(const HfmadExplosion* hit)
{
    return hit && hit->type && hit->source && hit->source!=UINT32_MAX &&
        hit->owner && hit->owner!=UINT32_MAX;
}

static int HfnqSame(const HfmadExplosion* a,const HfmadExplosion* b)
{
    return HfnqSourceValid(a) && b && !memcmp(a,b,sizeof *a);
}

static void HfnqAppend(HfnqState* s,uint32_t index,uint32_t after,const HfmadExplosion* expected,
    const HfmadExplosion* observed,const HfnqIndirect* indirect)
{
    if (index==s->pending && after==index) return; /* The native enqueue was refused. */
    if (index!=s->pending || index>=HFMAD_REQUEST_LIMIT || after!=index+1)
    {
        HfnqForget(s); /* The same count can also hide a missed or re-entrant append. */
        s->pending=after;
        return;
    }
    s->observed[index]=(HfnqReceipt){0};
    if (HfnqSame(expected,observed))
    {
        s->observed[index].request=*observed;
        if (indirect) s->observed[index].indirect=*indirect;
    }
    s->pending=after;
}

static int HfnqOpen(HfnqState* s,uint32_t kicked)
{
    if (s->wave || kicked>HFNQ_MAX_KICKED || kicked>s->pending)
    {
        HfnqForget(s);
        return 0;
    }
    s->wave=kicked;
    s->next=0;
    return kicked!=0;
}

static int HfnqTake(HfnqState* s,uint32_t index,const HfmadExplosion* hit,HfnqIndirect* indirect)
{
    if (indirect) *indirect=(HfnqIndirect){0};
    if (!s->wave) return 0;
    if (index!=s->next || index>=s->wave)
    {
        HfnqForget(s);
        return 0;
    }
    ++s->next;
    const int matched=HfnqSame(&s->observed[index].request,hit);
    if (matched && indirect) *indirect=s->observed[index].indirect;
    s->observed[index]=(HfnqReceipt){0};
    return matched;
}

static void HfnqClose(HfnqState* s,uint32_t after)
{
    if (!s->wave || s->next!=s->wave || after>HFMAD_REQUEST_LIMIT ||
        s->pending<s->wave || after!=s->pending-s->wave)
    {
        HfnqForget(s);
    }
    else
    {
        memmove(s->observed,s->observed+s->wave,after*sizeof *s->observed);
        memset(s->observed+after,0,(HFMAD_REQUEST_LIMIT-after)*sizeof *s->observed);
    }
    s->pending=after;
    s->wave=s->next=0;
}
