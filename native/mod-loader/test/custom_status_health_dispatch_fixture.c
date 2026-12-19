#define main PriorStatusFixture
#include "custom_status_loader_fixture.c"
#undef main
#include "../custom_status_health_receipt.h"

#ifndef HF_CS_HEALTH_DISPATCH
int main(void)
{
    fputs("RED: qualified physical contacts cannot drive the existing public author effects by slot\n", stderr);
    return 7;
}
#else
static HfMod author = {"fixture.native-effects", 0, 0, 0};
static uint64_t nowWorld = 42;
static double now = 10;
static uint32_t beginnings, endings;
static uint64_t tokens[4];

static int Clock(uint64_t* world, double* time)
{
    *world = nowWorld; *time = now; return 1;
}

static int Begin(HfMod* mod, const HfStatusContact* c, void* user, uint64_t* token)
{
    assert(mod == &author && g_callingMod == &author && !g_csLock && !CsLifecycleAllowed() && user == mod);
    assert(c->recipient == 11 && c->recipient_incarnation == 100 && c->source == 276 && c->kind == 1);
    assert(c->slot == 0 || c->slot == 2);
    uint32_t mask = 1u << c->slot;
    assert(!(beginnings & mask));
    beginnings |= mask;
    *token = tokens[c->slot] = 0x14 + c->slot;
    return 1;
}

static void End(HfMod* mod, const HfStatusEffectEnd* e, void* user)
{
    assert(mod == &author && g_callingMod == &author && !g_csLock && user == mod && e->recipient_valid);
    assert(e->reason == HF_STATUS_END_EXPIRED && e->token == tokens[e->contact.slot]);
    endings |= 1u << e->contact.slot;
}
static uint32_t Register(const char* name, float seconds)
{
    HfStatusDef d = {.size = sizeof d, .name = name, .duration = seconds, .eligible = EnemiesOnly, .user = &author,
        .begin = Begin, .end = End};
    return ApiRegisterStatus(&author, &d);
}

int main(void)
{
    g_callingMod = &author;
    g_modsSettingUp = 1;
    const uint32_t a = Register("short", 2), b = Register("long", 3);
    g_modsSettingUp = 0;
    const HfMod* add[] = {&author};
    assert(a && b && CsCommitOwners(NULL, 0, add, 1));
    HfsKey source = {1, 276, 0}, sibling = {1, 276, 2}, unrelated = {1, 275, 0};
    assert(HfsBind(&g_cs, source, &author, a, 7, 0) && HfsBind(&g_cs, sibling, &author, b, 9, 0));
    assert(HfsBind(&g_cs, unrelated, &author, b, 40, 0));
    g_csRecipientValid = FixtureRecipient;
    g_csWorldClock = Clock;
    g_csEffectsReady = 1;
    const HfsTarget target = {11, 100};
    HfsHitTrace trace = {source, target, 100, 42};
    HfqStamp damage = {.target = 11, .amount = 80, .nativeGroup = 100, .groupKnown = 1};
    HfqBatch q = {0};
    HfqBegin(&q, 42, 1);
    assert(HfqPrepare(&q, 1, trace, damage));
    assert(HfqPreCompact(&q, 42, 1, &damage, 1) && HfqPostCompact(&q, 42, 1, &damage, 1));
    HfqObservation observed = {42, 1, 0, damage, target, 100, 80, 1};
    fixtureThread = 2;
    assert(!CsDispatchMatchedHealth(&q, &observed, now) && !beginnings);
    fixtureThread = 1;
    assert(CsDispatchMatchedHealth(&q, &observed, now) == 5);
    assert(beginnings == 5);
    observed.after = 20;
    assert(!CsDispatchMatchedHealth(&q, &observed, now));
    HfCustomStatusValue active = {.size = sizeof active};
    assert(ApiCustomStatusActive(&author, 11, a, &active) && active.strength == 7 && active.remaining == 2);
    assert(ApiCustomStatusActive(&author, 11, b, &active) && active.strength == 9 && active.remaining == 3);
    now = 12; CsEffectsOnGameThread();
    assert(endings == 1 && !ApiCustomStatusActive(&author, 11, a, &active));
    assert(ApiCustomStatusActive(&author, 11, b, &active) && active.remaining == 1);
    now = 13; CsEffectsOnGameThread();
    assert(endings == 5 && !ApiCustomStatusActive(&author, 11, b, &active));
    puts("PASS one normalized stock hit delivers exactly configured slots and their actual begin/expiry callbacks");
}
#endif
