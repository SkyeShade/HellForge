// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_status_indirect_owner.h"

#define HFNI_OWNER_MANAGER 0x3326C38u

/* Read the same direct owner link the stock hit credit resolver uses, not its
 * fallback to the peer's latest avatar after the original handle disappears. */
static uint32_t CsNsIndirectLink(uint32_t owner,uint64_t* peer,uint32_t* handle)
{
    uintptr_t manager, descriptors, actor, peers, handles, entities, records;
    uint32_t index, network, slot, avatar;
    const uintptr_t game=g_eventsGame;
    if (!ApiCodeMatches(game+0x12A124Eu,"48 8B 2D E3 59 08 02") ||
        !ApiCodeMatches(game+0x12A12C1u,"44 8B E0 48 8B 45 40 42 8B 14 A0 81 FA FF 7F 00 00") ||
        !ApiCodeMatches(game+0x9EF1D5u,"8B C8 49 8B 42 38 48 8B 04 C8") ||
        !EvpPtr(game+HFNI_OWNER_MANAGER,&manager) || !EvpHash(manager+0x18u,owner,8,4,&index) ||
        !EvpPtr(manager+0x30u,&descriptors) || !EvpPtr(descriptors+(uintptr_t)index*8,&actor) ||
        EvpU32(actor+8u,0)!=owner || !EvpPtr(manager+0x38u,&peers) ||
        SafeRead(peers+(uintptr_t)index*8,peer,sizeof *peer) ||
        !EvpPtr(manager+0x40u,&handles) || SafeRead(handles+(uintptr_t)index*4,&network,sizeof network) ||
        network==0x7FFFu || !EvpRecords(game,&entities,&records) ||
        !EvpHash(entities+EVP_NETWORK_MAP,network,8,4,&slot) || slot>=0x100000u ||
        SafeRead(records+(uintptr_t)slot*24+8,&avatar,sizeof avatar) || !EvpEntityResource(game,avatar,NULL)) return 0;
    *handle=network;
    return avatar;
}

static int CsNsIndirectCaller(const HfmadExplosion* request,uint64_t world,HfnqIndirect* out)
{
    if (!HfnqSourceValid(request) || !request->creditor ||
        !EvpEntityResource(g_eventsGame,request->owner,NULL) ||
        !EvpEntityResource(g_eventsGame,request->source,NULL)) return 0;
    HfnqIndirect witness={0};
    uint64_t linkPeer=0;
    witness.avatar=CsNsIndirectLink(request->owner,&linkPeer,&witness.handle);
    if (!witness.avatar || (linkPeer && linkPeer!=request->creditor)) return 0;
    EvpPlayer roster[EVT_MAX_PLAYERS];
    const int count=EvpPlayers(g_eventsGame,roster);
    if (count<=0) return 0;
    HfniPlayer players[EVT_MAX_PLAYERS];
    for (int i=0; i<count; ++i)
        players[i]=(HfniPlayer){roster[i].peer,roster[i].player,roster[i].avatar};
    const HfniCredit raw={request->source,request->owner,request->creditor};
    witness.player=HfniPlayerOf(&raw,witness.avatar,linkPeer,players,(unsigned)count);
    witness.sourceBirth=CsTrackedNativeActor(world,request->source);
    witness.ownerBirth=CsTrackedNativeActor(world,request->owner);
    witness.avatarBirth=CsTrackedNativeActor(world,witness.avatar);
    if (!witness.player || !witness.sourceBirth || !witness.ownerBirth || !witness.avatarBirth) return 0;
    *out=witness;
    return 1;
}
