// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "../native_status_projectile_queue.h"

#define EVT_MAX_PLAYERS 4
typedef struct EvpPlayer { uint64_t peer; uint32_t player,avatar; int local; } EvpPlayer;
typedef struct ActHealth { unsigned unused; } ActHealth;
static const uintptr_t g_eventsGame=1;
static const uint32_t shooter=596, weapon=639;
static uint32_t mapped=596;
static unsigned dying, present=1, owned=1, mission=1, local=1, players=1;

static int CsManagedOwnMission(void) { return mission; }
static int EvpPlayers(uintptr_t game,EvpPlayer* out)
{
    assert(game==g_eventsGame);
    out[0]=(EvpPlayer){0,31,mapped,local};
    out[1]=(EvpPlayer){7,32,597,0};
    return players;
}
static uint32_t ActLocalAvatar(uintptr_t game,int dead,ActHealth* health,const char** why)
{
    assert(game==g_eventsGame && health && why);
    return local && present && owned && (!dying || dead) ? mapped : 0;
}

#include "../native_status_projectile_owner.inc"

int main(void)
{
    const HfmadExplosion shot={{1,2,3},423,weapon,shooter,0};
    assert(CsNsProjectileOwner(&shot) && CsNsProjectileSoloPlayer(weapon,shooter,0)==31);
    dying=1; /* An ordinary projectile was already fired; original avatar remains present and owned. */
    if (!CsNsProjectileOwner(&shot) || CsNsProjectileSoloPlayer(weapon,shooter,0)!=31)
    {
        fputs("RED: an already-fired solo projectile lost its verified original owner when the avatar went down\n",stderr);
        return 1;
    }
    dying=2;
    assert(CsNsProjectileOwner(&shot));
    HfnqState queue={0};
    HfnqSync(&queue,91,1,0);
    HfnqAppend(&queue,0,1,&shot,&shot,NULL);
    assert(HfnqOpen(&queue,1) && HfnqTake(&queue,0,&shot,NULL));
    HfnqClose(&queue,0);
    present=0;
    assert(!CsNsProjectileOwner(&shot));
    present=1;
    mapped=597;
    assert(!CsNsProjectileOwner(&shot));
    mapped=shooter;
    owned=0;
    assert(!CsNsProjectileOwner(&shot));
    owned=1;
    local=0;
    assert(!CsNsProjectileOwner(&shot));
    local=1;
    players=2;
    assert(!CsNsProjectileOwner(&shot));
    const HfmadExplosion peerShot={{1,2,3},423,weapon,597,7};
    assert(CsNsProjectileOwner(&peerShot));
    players=1;
    assert(!CsNsProjectileOwner(&peerShot));
    mission=0;
    assert(!CsNsProjectileOwner(&shot));
    puts("Native projectile owner: delayed solo impact keeps the present original owner; gone, replaced, foreign and non-solo denied");
    return 0;
}
