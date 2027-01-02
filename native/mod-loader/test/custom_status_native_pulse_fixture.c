// SPDX-License-Identifier: GPL-3.0-or-later
#define main PriorStatusFixture
#include "custom_status_loader_fixture.c"
#undef main

#ifndef HF_STATUS_NATIVE_PULSE_FIRST
int main(void)
{
    fputs("RED: a native accepted status cannot commit a provenance-bound damage pulse\n", stderr);
    return 1;
}
#else
static HfMod author={"fixture.pulse",0,0,0}, other={"fixture.other",0,0,0};
static unsigned emitted;
static int eligible=1, sourceCurrent=1;
static double seconds=10;
static const HfsTarget target={11,100};
static const uint64_t remotePeer=UINT64_C(0x10001234567);
static CsPulse requested;
static int NativeStage(const void* scope,HfMod* mod,const HfStatusNativePulse* request,CsPulse* out)
{
    assert(scope==&requested && mod==&author && request->damage_type==690);
    *out=requested;
    return 1;
}
static int Eligibility(HfMod* mod,const HfStatusContact* c,void* user)
{
    (void)user;
    const HfStatusNativePulse p={sizeof p,690,0,0,HF_STATUS_NATIVE_PULSE_FIRST};
    const HfStatusContact copy=*c;
    assert(!ApiSelectNativeStatusPulse(mod,&copy,&p));
    assert(!ApiSelectNativeStatusPulse(&other,c,&p));
    assert(ApiSelectNativeStatusPulse(mod,c,&p));
    assert(!ApiSelectNativeStatusPulse(mod,c,&p));
    return eligible;
}
static int Clock(uint64_t* world,double* now) { *world=42; *now=seconds; return 1; }
static int Current(void* ignored) { (void)ignored; return sourceCurrent; }
static void Emit(const CsEffect* e,double now,float* carry)
{
    assert(!g_csLock && e->owner==&author && e->pulse.peer==remotePeer && e->pulse.source==77);
    assert(HfsSame(CsEffectTarget(e),target));
    (void)now;
    ++emitted;
    *carry=.5f;
    CsEffectsSweep(42,now,1); /* reentry cannot tick again */
}
static int Contact(HfsFieldKey field, double now)
{
    seconds=now;
    requested.field=field;
    const CsContact c={.key={HF_STATUS_BIND_NATIVE_AREA,450,2},.target=target,.field=field,.world=42,.now=now,
        .weight=1,.profile={.scope=&requested,.stage=NativeStage}};
    return CsApplyContactChecked(&c,Current,NULL);
}
int main(void)
{
    g_callingMod=&author;
    g_modsSettingUp=1;
    HfStatusDef def={.size=sizeof def,.name="pulse",.duration=.5f,.eligible=Eligibility};
    const uint32_t id=ApiRegisterStatus(&author,&def);
    g_modsSettingUp=0;
    const HfMod* mods[]={&author};
    assert(id && CsCommitOwners(NULL,0,mods,1));
    assert(HfsBind(&g_cs,(HfsKey){HF_STATUS_BIND_NATIVE_AREA,450,2},&author,id,1,0));
    g_csNativeAreaRecipientValid=FixtureRecipient;
    g_csWorldClock=Clock;
    g_csNativePulseEmit=Emit;
    CsNativeVolumeState state={0};
    const HfsFieldKey a=CsNativeVolumeBorn(&state,42,450,23,19), b=CsNativeVolumeBorn(&state,42,450,23,20);
    assert(a.incarnation && b.incarnation && !HfnvSameField(a,b));
    requested=(CsPulse){.generation=23,.shooter={77,501},.source=77,.peer=remotePeer,.damage=690,.unit=321,.group=7,.scale=.5f};
    eligible=0;
    assert(!Contact(a,10) && !emitted && !g_csEffectCount);
    eligible=1;
    requested.indirectOwner=(HfsTarget){76,502};
    assert(Contact(a,10) && g_csEffectCount==1 && !emitted);
    ++requested.indirectOwner.incarnation;
    if (Contact(a,10.0625))
    {
        fputs("RED: changed raw owner birth refreshed the committed indirect pulse\n",stderr);
        return 1;
    }
    --requested.indirectOwner.incarnation;
    assert(!Contact(b,10.125) && g_csEffectCount==1 && !emitted);
    CsEffectsSweep(42,10.25,1);
    assert(emitted==1 && g_csEffects[0].pulse.carry==.5f);
    assert(Contact(a,10.375)); /* same-source refresh survives retirement */
    sourceCurrent=0;
    assert(!Contact(a,10.4375));
    CsEffectsSweep(42,10.5,1);
    assert(emitted==2);
    CsEffectsSweep(42,10.875,1);
    assert(emitted==2 && !g_csEffectCount);
    sourceCurrent=1;
    assert(Contact(b,11));
    verifiedTarget=0;
    CsEffectsSweep(42,11.25,1);
    assert(emitted==2 && !g_csEffectCount);
    puts("Committed native pulse: borrow, refusal, same-source refresh, overlap, tail, reentry, target authority");
    return 0;
}
#endif