// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string.h>
#include "../mod-sdk/hellforge_mod.h"

#define HFNP_GROUP_STRIDE 0x16b8u
#define HFNP_ENTRY_STRIDE (offsetof(HfStatusEffectReceiver,entry_1_type)-offsetof(HfStatusEffectReceiver,entry_0_type))

_Static_assert((HF_STATUS_RECEIVER_GROUPS-1u)*HFNP_GROUP_STRIDE+(HF_STATUS_RECEIVER_DESCRIPTORS-1u)*HFNP_ENTRY_STRIDE+
    offsetof(HfStatusEffectReceiver,entry_0_damage_multiplier)+sizeof(float) <= sizeof(HfStatusEffectReceiver),
    "the published fields must fit the native status settings");

static int HfnpDecode(const unsigned char* bytes,size_t size,uint32_t count,HfStatusReceiverProfile* out)
{
    if (!bytes || !out || !count || count>HF_STATUS_RECEIVER_GROUPS || size<(size_t)count*HFNP_GROUP_STRIDE) return 0;
    HfStatusReceiverProfile profile={.size=sizeof profile,.group_count=count};
    for (uint32_t group=0;group<count;++group)
    {
        HfStatusReceiverGroup* dest=profile.groups+group;
        const unsigned char* base=bytes+(size_t)group*HFNP_GROUP_STRIDE;
        memcpy(&dest->tag,base,sizeof dest->tag);
        if (!dest->tag) continue;
        for (uint32_t entry=0;entry<HF_STATUS_RECEIVER_DESCRIPTORS;++entry)
        {
            const unsigned char* row=base+entry*HFNP_ENTRY_STRIDE;
            HfStatusReceiverDescriptor* descriptor=dest->descriptors+entry;
            memcpy(&descriptor->category,row+offsetof(HfStatusEffectReceiver,entry_0_type),sizeof descriptor->category);
            if (!descriptor->category) break;
            memcpy(&descriptor->damage_multiplier,row+offsetof(HfStatusEffectReceiver,entry_0_damage_multiplier),
                sizeof descriptor->damage_multiplier);
            ++dest->descriptor_count;
        }
    }
    *out=profile;
    return 1;
}
