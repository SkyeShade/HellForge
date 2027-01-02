// SPDX-License-Identifier: GPL-3.0-or-later
/* Zero is the original native solo encoding, not permission to derive a
 * network credit. After admission follow the same roster player, never use
 * a redeployed avatar as the original hit source/owner. */
static uint32_t CsNsProjectileSoloPlayer(uint32_t source,uint32_t owner,uint32_t retained)
{
    if (!source || source==UINT32_MAX || !owner || owner==UINT32_MAX || !CsManagedOwnMission()) return 0;
    EvpPlayer players[EVT_MAX_PLAYERS];
    if (EvpPlayers(g_eventsGame,players)!=1 || !players[0].local ||
        !players[0].player || players[0].player==UINT32_MAX) return 0;
    if (retained) return players[0].player==retained ? retained : 0;
    ActHealth health;
    const char* why;
    /* The projectile was already fired; match authored field admission for a present original avatar. */
    return players[0].avatar==owner && ActLocalAvatar(g_eventsGame,1,&health,&why)==owner ? players[0].player : 0;
}

static int CsNsProjectileOwner(const HfmadExplosion* request)
{
    if (!HfnqSourceValid(request)) return 0;
    if (!request->creditor) return CsNsProjectileSoloPlayer(request->source,request->owner,0)!=0;
    EvpPlayer players[EVT_MAX_PLAYERS];
    const int count=EvpPlayers(g_eventsGame,players);
    int matched=0;
    for (int i=0;i<count;++i)
        matched+=players[i].avatar==request->owner && players[i].peer==request->creditor;
    return matched==1;
}
