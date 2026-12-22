// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "native_status_pulse.h"

typedef HfnPulseCredit HfniCredit;
typedef HfnPulsePlayer HfniPlayer;
typedef HfniCredit* (*HfniCreditFn)(uint64_t,HfniCredit*,uint32_t,uint32_t,uint64_t);

/* A direct owner link is not the resolver's optional peer/current-avatar fallback. */
static uint32_t HfniPlayerOf(const HfniCredit* raw,uint32_t caller,uint64_t linkPeer,
    const HfniPlayer* players,unsigned count)
{
    if (!raw->source || raw->source==UINT32_MAX || !raw->owner || raw->owner==UINT32_MAX ||
        !raw->peer || !caller || caller==UINT32_MAX || caller==raw->owner ||
        (linkPeer && linkPeer!=raw->peer)) return 0;
    uint32_t player=0;
    for (unsigned i=0; i<count; ++i)
    {
        const HfniPlayer* p=players+i;
        if (p->avatar==raw->owner) return 0;
        if (p->peer!=raw->peer && p->avatar!=caller) continue;
        if (player || p->peer!=raw->peer || p->avatar!=caller ||
            !p->player || p->player==UINT32_MAX) return 0;
        player=p->player;
    }
    unsigned named=0;
    for (unsigned i=0; i<count; ++i) named+=players[i].player==player;
    return player && named==1 ? player : 0;
}

static int HfniNormalized(const HfniCredit* raw,uint32_t caller,const HfniCredit* resolved)
{
    return resolved->source==raw->source && resolved->owner==caller && resolved->peer==raw->peer;
}

static int HfniResolve(const HfniCredit* raw,uint32_t caller,HfniCreditFn resolve,HfniCredit* out)
{
    HfniCredit native={0};
    if (!resolve || resolve(0,&native,raw->source,raw->owner,raw->peer)!=&native ||
        !HfniNormalized(raw,caller,&native)) return 0;
    *out=native;
    return 1;
}
