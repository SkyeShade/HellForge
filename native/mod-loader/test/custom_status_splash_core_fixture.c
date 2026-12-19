// SPDX-License-Identifier: GPL-3.0-or-later
#define main PriorLoaderFixture
#include "custom_status_loader_fixture.c"
#undef main

static unsigned starts, ends;
static int sourcePresent = 1;
static int sourceChanges;
static float strength;
static HfMod author = {"fixture.blast", 0, 0, 0};

static int SourceCurrent(void* unused)
{
    (void)unused;
    return sourcePresent;
}

static int OnStart(HfMod* mod, const HfStatusContact* contact, void* user, uint64_t* token)
{
    assert(mod == user && contact->kind == HF_STATUS_BIND_SPLASH && contact->source == 19 && contact->slot == 2);
    *token = 17;
    strength = contact->strength;
    ++starts;
    if (sourceChanges) sourcePresent = 0;
    return 1;
}

static void OnFinish(HfMod* mod, const HfStatusEffectEnd* end, void* user)
{
    assert(mod == user && end->token == 17);
    ++ends;
}

int main(void)
{
    g_csSplashRecipientValid = FixtureRecipient;
    g_csEffectsReady = 1;
    g_modsSettingUp = 1;
    g_callingMod = &author;
    HfStatusDef status = {.size = sizeof status, .name = "timed_mark", .title = "Timed mark", .duration = 3,
        .eligible = EnemiesOnly, .user = &author, .begin = OnStart, .end = OnFinish};
    const uint32_t id = ApiRegisterStatus(&author, &status);
    assert(id);
    const HfMod* boot[] = {&author};
    CsCommitOwners(NULL, 0, boot, 1);
    g_modsSettingUp = 0;
    g_callingMod = NULL;
    CsContact contact = {{HF_STATUS_BIND_SPLASH, 19, 2}, {11, 100}, {0}, 42, 1., 1.};
    assert(HfsBind(&g_cs, contact.key, &author, id, 42, 0));
    assert(CsApplyContactChecked(&contact, SourceCurrent, NULL) && starts == 1 && !ends && strength == 42);
    contact.key.kind = HF_STATUS_BIND_AREA;
    assert(!CsApplyContactChecked(&contact, SourceCurrent, NULL) && starts == 1);
    contact.key.kind = HF_STATUS_BIND_SPLASH;
    contact.now = 5.;
    CsEffectsTick(contact.world, contact.now);
    assert(ends == 1);
    sourceChanges = 1;
    assert(!CsApplyContactChecked(&contact, SourceCurrent, NULL) && starts == 2 && ends == 2);
    assert(!HfsActive(&g_cs, contact.target, id, contact.now));
}
