// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_status_receiver_profile.h"

typedef struct CsNsLiveReceiver
{
    uintptr_t record;
    uint32_t unit, groups;
} CsNsLiveReceiver;

static int CsNsLiveReceiverOf(const CsNativeProfileScope* scope,CsNsLiveReceiver* out)
{
    if (!scope->receivers || HfnvOutputEntity(scope->receivers,scope->output)!=scope->target.entity ||
        !CsRecipientCurrentFor(HFNV_RECEIVER_KIND,scope->world,scope->target)) return 0;
    /* Receiver and health must refer to the same validated output slot. */
    const uintptr_t index=(scope->output-scope->receivers->records-0xb30u)/0xdd8u;
    uintptr_t manager, list;
    uint32_t entity;
    uint8_t flags;
    CsNsLiveReceiver live={0};
    if (!EvpPtr(g_eventsGame+HFNS_RECEIVERS,&manager) || !EvpPtr(manager+0x12d8u,&list) ||
        !EvpPtr(list+index*sizeof(uintptr_t),&live.record) ||
        SafeRead(live.record+8u,&entity,sizeof entity) || entity!=scope->target.entity ||
        SafeRead(live.record+12u,&live.unit,sizeof live.unit) || !live.unit || live.unit==UINT32_MAX ||
        SafeRead(live.record+0x14u,&flags,sizeof flags) || (flags&2u) ||
        SafeRead(scope->output-0xb30u+4u,&live.groups,sizeof live.groups) ||
        !live.groups || live.groups>HF_STATUS_RECEIVER_GROUPS) return 0;
    *out=live;
    return 1;
}

static int CsNsReadReceiverGroups(const CsNsLiveReceiver* live,HfStatusReceiverProfile* out)
{
    if (!ApiCodeMatches(g_eventsGame+0x512740u,"48 83 EC 28 4C 8B D1 48 85 C9 75 07 33 C0 48 83 C4 28 C3")) return 0;
    const uintptr_t settings=((uintptr_t (*)(uintptr_t))(g_eventsGame+0x512740u))(live->record);
    unsigned char bytes[HF_STATUS_RECEIVER_GROUPS*HFNP_GROUP_STRIDE];
    const size_t size=(size_t)live->groups*HFNP_GROUP_STRIDE;
    return settings && !SafeRead(settings,bytes,size) && HfnpDecode(bytes,size,live->groups,out);
}

static int CsNsNativeReceiverProfile(const void* borrowed,HfStatusReceiverProfile* out)
{
    CsNsLiveReceiver live;
    return CsNsLiveReceiverOf(borrowed,&live) && CsNsReadReceiverGroups(&live,out);
}
