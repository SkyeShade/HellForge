// SPDX-License-Identifier: GPL-3.0-or-later
#define main ParentFixture
#include "custom_status_loader_fixture.c"
#undef main

static double seconds = 10;
static unsigned starts, ends;
static uint64_t sourceGeneration = 21;
static int ReadClock(uint64_t* world, double* now) { *world = 42; *now = seconds; return 1; }
static int CurrentSource(const HfnvField* f) { return f->source == 450 && f->generation == sourceGeneration; }
#include "../native_status_receiver_profile.h"

static int FixtureProfile(const void* borrowed,HfStatusReceiverProfile* out)
{
    const CsNativeProfileScope* scope=borrowed;
    unsigned char bytes[HFNP_GROUP_STRIDE]={0};
    assert(scope->world==42 && scope->target.entity==11 && scope->target.incarnation==100 &&
        HfnvOutputEntity(scope->receivers,scope->output)==11 && CsOnGameThread());
    const uint32_t tag=7, category=19;
    const float multiplier=.5f;
    memcpy(bytes,&tag,sizeof tag);
    memcpy(bytes+offsetof(HfStatusEffectReceiver,entry_0_type),&category,sizeof category);
    memcpy(bytes+offsetof(HfStatusEffectReceiver,entry_0_damage_multiplier),&multiplier,sizeof multiplier);
    return HfnpDecode(bytes,sizeof bytes,1,out);
}

static HfMod otherMod={"fixture.other",0,0,0};
static unsigned profiles;
static int ProfiledEnemy(HfMod* owner,const HfStatusContact* contact,void* user)
{
    HfStatusReceiverProfile profile={.size=sizeof profile};
    HfStatusContact copy=*contact;
    assert(!ApiStatusReceiverProfile(&otherMod,contact,&profile));
    assert(!ApiStatusReceiverProfile(owner,&copy,&profile));
    assert(ApiStatusReceiverProfile(owner,contact,&profile));
    assert(profile.group_count==1 && profile.groups[0].tag==7 &&
        profile.groups[0].descriptor_count==1 && profile.groups[0].descriptors[0].category==19u &&
        profile.groups[0].descriptors[0].damage_multiplier==.5f);
    ++profiles;
    return EnemiesOnly(owner,contact,user);
}
static int Start(HfMod* owner, const HfStatusContact* c, void* user, uint64_t* token)
{
    assert(owner == user && c->kind == HF_STATUS_BIND_NATIVE_AREA && c->slot == 2 && c->source == 450 &&
        c->recipient == 11 && c->strength == 5 && CsOnGameThread());
    HfStatusReceiverProfile profile={.size=sizeof profile};
    assert(!ApiStatusReceiverProfile(owner,c,&profile));
    *token = ++starts;
    return 1;
}
static void End(HfMod* owner, const HfStatusEffectEnd* event, void* user)
{
    assert(owner == user && event->recipient_valid && event->reason == HF_STATUS_END_EXPIRED && event->token == 1);
    ++ends;
}

int main(void)
{
    CsNativeVolumeState state = {0};
    HfnvFrame frame = {0};
    HfnvQuery q = {0};
    HfMod mod = {"fixture.volume", 0, 0, 0};
    HfStatusDef d = {.size = sizeof d, .name = "mark", .duration = 3, .eligible = ProfiledEnemy, .user = &mod, .begin = Start, .end = End};
    g_callingMod = &mod;
    g_modsSettingUp = 1;
    uint32_t mark = ApiRegisterStatus(&mod, &d);
    g_modsSettingUp = 0;
    const HfMod* added[] = {&mod};
    assert(mark && CsCommitOwners(NULL,0,added,1));
    assert(HfsBind(&g_cs, (HfsKey){HF_STATUS_BIND_AREA,450,2}, &mod, mark, 20, 0));
    assert(HfsBind(&g_cs, (HfsKey){HF_STATUS_BIND_NATIVE_AREA,450,2}, &mod, mark, 10, 0));
    assert(HfsBind(&g_cs, (HfsKey){HF_STATUS_BIND_NATIVE_AREA,451,1}, &mod, mark, 10, 0));
    g_csWorldClock = ReadClock;
    g_csEffectsReady = 1;
    g_csNativeAreaRecipientValid = FixtureRecipient;
    g_csNativeProfileRead = FixtureProfile;
    assert(!g_csRecipientValid && !g_csSplashRecipientValid);
    const HfsFieldKey field = CsNativeVolumeBorn(&state, 42,450,21,0);
    const HfsFieldKey other = CsNativeVolumeBorn(&state, 42,451,12,9);
    assert(field.incarnation && other.incarnation && !HfnvSameField(field,other));
    assert(!CsNativeVolumeBorn(&state,42,450,21,0).incarnation);
    assert(HfsAreaOf(&g_cs, field));
    assert(CsNativeVolumeFrame(&state,42,&frame) && frame.count == 2);
    const uintptr_t out = 0x10000 + 0xdd8 + 0xb30;
    HfnvReceiverEntry table[] = {{41,0},{11,1},{UINT32_MAX,1},{UINT32_MAX,0}};
    const HfnvReceivers receivers = {0x10000,2,UINT32_MAX,table,4,NULL};
    HfsTarget enemy = {11,100};
    assert(!HfnvOutputEntity(&receivers, out - 1) && HfnvOutputEntity(&receivers,out) == 11);
    table[2].entity = 39;
    assert(!HfnvOutputEntity(&receivers,out));
    table[2].entity = UINT32_MAX;
    CsNativeVolumeEnd(&state,&frame);
    if (frame.joined) assert(CsNativeVolumeFrame(&state,42,&frame));
    assert(HfnvOpen(&frame,&q,out,&receivers,enemy));
    HfnvAccepted(&frame,&q,out+1,0,.5f,0);
    HfnvAccepted(&frame,&q,out,300,.5f,0);
    assert(!q.count && !CsNativeVolumeFrame(&state,42,&frame) && !CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource));
    assert(q.ticket && CsNativeVolumeJoin(&state,&frame));
    assert(!q.count && !CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource) && !starts);
    CsNativeVolumeEnd(&state,&frame);
    if (frame.joined) assert(CsNativeVolumeFrame(&state,42,&frame));
    assert(HfnvOpen(&frame,&q,out,&receivers,enemy));
    fixtureThread = 2;
    HfnvAccepted(&frame,&q,out,0,.5f,0);
    HfnvAccepted(&frame,&q,out,0,.5f,0);
    HfnvAccepted(&frame,&q,out,9,.8f,0);
    assert(q.count == 2 && !starts && !CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource));
    fixtureThread = 1;
    assert(CsNativeVolumeJoin(&state,&frame));
    assert(CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource) == 1 && starts == 1);
    assert(!CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource));
    HfCustomStatusValue value = {.size=sizeof value};
    assert(ApiCustomStatusActive(&mod,11,mark,&value) && value.strength == 5);
    CsNativeVolumeEnd(&state,&frame);
    if (frame.joined) assert(CsNativeVolumeFrame(&state,42,&frame));
    assert(HfnvOpen(&frame,&q,out,&receivers,enemy));
    HfnvAccepted(&frame,&q,out,0,.5f,0);
    assert(CsNativeVolumeJoin(&state,&frame));
    table[1].entity = 19;
    assert(!CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource));
    table[1].entity = 11;
    CsNativeVolumeEnd(&state,&frame);
    if (frame.joined) assert(CsNativeVolumeFrame(&state,42,&frame));
    assert(HfnvOpen(&frame,&q,out,&receivers,enemy));
    HfnvAccepted(&frame,&q,out,0,.5f,0);
    assert(CsNativeVolumeJoin(&state,&frame));
    assert(!CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,(HfsTarget){11,101},CurrentSource));
    CsNativeVolumeEnd(&state,&frame);
    if (frame.joined) assert(CsNativeVolumeFrame(&state,42,&frame));
    assert(HfnvOpen(&frame,&q,out,&receivers,enemy));
    HfnvAccepted(&frame,&q,out,0,.5f,0);
    assert(CsNativeVolumeJoin(&state,&frame));
    ++sourceGeneration;
    assert(!CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource));
    --sourceGeneration;
    seconds = 11;
    CsNativeVolumeEnd(&state,&frame);
    if (frame.joined) assert(CsNativeVolumeFrame(&state,42,&frame));
    assert(HfnvOpen(&frame,&q,out,&receivers,enemy));
    HfnvAccepted(&frame,&q,out,0,.5f,0);
    assert(CsNativeVolumeJoin(&state,&frame));
    assert(CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource) == 1 && starts == 1);
    CsNativeVolumeEnd(&state,&frame);
    if (frame.joined) assert(CsNativeVolumeFrame(&state,42,&frame));
    assert(HfnvOpen(&frame,&q,out,&receivers,enemy));
    HfnvAccepted(&frame,&q,out,0,.5f,0);
    assert(CsNativeVolumeJoin(&state,&frame));
    CsNativeVolumeRetire(&state,field);
    HfsFieldKey reused = CsNativeVolumeBorn(&state,42,450,21,0);
    assert(reused.incarnation && !HfnvSameField(reused,field));
    assert(!CsNativeVolumeJoin(&state,&frame));
    CsNativeVolumeRetire(&state,field);
    assert(HfsAreaOf(&g_cs,reused) && !CsNativeVolumeDrain(&state,&frame,&q,out,&receivers,enemy,CurrentSource));
    assert(!ends);
    seconds = 14;
    CsEffectsOnGameThread();
    assert(ends == 1 && !ApiCustomStatusActive(&mod,11,mark,&value));
    assert(profiles==2);
    CsNativeVolumeEnd(&state,&frame);
    assert(CsNativeVolumeFrame(&state,43,&frame) && frame.count == 0 && !g_cs.areaCount);
    puts("PASS native field capture, real receiver result identity, source + target generations, refresh, retirement and independent effect expiry");
    return 0;
}
