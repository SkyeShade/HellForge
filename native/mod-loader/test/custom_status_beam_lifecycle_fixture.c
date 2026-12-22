// SPDX-License-Identifier: GPL-3.0-or-later
#define main ParentFixture
#include "custom_status_loader_fixture.c"
#undef main

static double stage;
static unsigned starts, ends;
static int Time(uint64_t* world,double* now) { *world=42;*now=stage;return 1; }
static int CanBind(const HfMod* mod,uint32_t source) { return mod && source==31; }
static int Start(HfMod* mod,const HfStatusContact* c,void* user,uint64_t* token)
{
    assert(mod==user && c->kind==HF_STATUS_BIND_BEAM && c->source==31 && c->recipient==11 && c->strength==1.25f);
    *token=++starts;return 1;
}
static void End(HfMod* mod,const HfStatusEffectEnd* end,void* user)
{
    assert(mod==user && end->reason==HF_STATUS_END_EXPIRED && end->recipient_valid && end->token==1);
    ++ends;
}
static void Hit(double now)
{
    stage=now;
    const CsContact c={{HF_STATUS_BIND_BEAM,31,1},{11,100},{0},42,now,1.f};
    assert(CsApplyContactChecked(&c,NULL,NULL)==1);
}
int main(void)
{
    HfMod mod={"fixture.beam",0,0,0};
    HfStatusDef d={.size=sizeof d,.name="beam_mark",.duration=3,.eligible=EnemiesOnly,.begin=Start,.end=End,.user=&mod};
    g_callingMod=&mod;g_modsSettingUp=1;uint32_t mark=ApiRegisterStatus(&mod,&d);g_modsSettingUp=0;
    const HfMod* owners[]={&mod};
    assert(mark && CsCommitOwners(NULL,0,owners,1));
    g_csWorldClock=Time;g_csCanBindBeam=CanBind;g_csSplashRecipientValid=FixtureRecipient;g_csEffectsReady=1;
    const HfStatusBindingTarget target={sizeof target,HF_STATUS_BIND_BEAM,31,1,0};
    assert(ApiSetStatusBinding(&mod,&target,"fixture.beam:beam_mark",1.25f,0));
    assert(!HfsRead(&g_cs,(HfsKey){HF_STATUS_BIND_HIT,31,1},0));
    Hit(12); Hit(14);
    stage=15; CsEffectsOnGameThread();assert(starts==1 && !ends);
    HfCustomStatusValue value={.size=sizeof value};
    assert(ApiCustomStatusActive(&mod,11,mark,&value) && value.remaining==2.f);
    stage=17; CsEffectsOnGameThread();assert(starts==1 && ends==1);
    puts("PASS author beam assignment, separate projectile key, sustained single start and expiry after last pulse");
}
