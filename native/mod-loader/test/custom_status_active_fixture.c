#define main PriorStatusFixture
#include "custom_status_loader_fixture.c"
#undef main

#ifndef HF_CS_ACTIVE_QUERY
int main(void)
{
    fputs("RED: no SDK query confirms an exact living instance or clears metadata on world change\n", stderr);
    return 7;
}
#else
static uint64_t currentWorld = 42;
static double currentTime = 10;
static int ReadClock(uint64_t* world, double* now) { *world = currentWorld; *now = currentTime; return 1; }

int main(void)
{
    HfMod author = {"fixture.status.query", 0, 0, 0}, reader = {"fixture.reader", 0, 0, 0};
    HfStatusDef def = {.size = sizeof def, .name = "track", .duration = 3, .eligible = EnemiesOnly, .user = &author};
    g_callingMod = &author;
    g_modsSettingUp = 1;
    const uint32_t mark = ApiRegisterStatus(&author, &def);
    g_modsSettingUp = 0;
    const HfMod* added[] = {&author};
    assert(mark && CsCommitOwners(NULL, 0, added, 1));
    const HfsKey key = {1, 276, 0};
    assert(HfsBind(&g_cs, key, &author, mark, 35, 0));
    g_csRecipientValid = FixtureRecipient;
    g_csWorldClock = ReadClock;
    HfCustomStatusValue out = {.size = sizeof out};
    HfsHitTrace trace = AuthoredTrace(key, 11, 1);
    HfsHitReceipt receipt = {trace, HFS_LOCAL_ACCEPTED};
    assert(!ApiCustomStatusActive(&reader, 11, mark, &out));
    assert(CsDispatchHit(&trace, &receipt, 42, 10));
    assert(ApiCustomStatusActive(&reader, 11, mark, &out) && out.remaining == 3 && out.strength == 35);
    fixtureThread = 2;
    assert(!ApiCustomStatusActive(&reader, 11, mark, &out));
    fixtureThread = 1;
    verifiedTarget = 0;
    assert(!ApiCustomStatusActive(&reader, 11, mark, &out));
    verifiedTarget = 1;
    currentTime = 12;
    assert(ApiCustomStatusActive(&reader, 11, mark, &out) && out.remaining == 1);
    currentWorld = 43;
    currentTime = 1; /* next mission's clock restarted; old instance cannot appear live */
    assert(!ApiCustomStatusActive(&reader, 11, mark, &out));
    CsEffectsOnGameThread();
    assert(g_cs.instanceCount == 0 && !ApiCustomStatusActive(&reader, 11, mark, &out));
    currentWorld = 42;
    currentTime = 20;
    trace = AuthoredTrace(key, 11, 2);
    receipt = (HfsHitReceipt){trace, HFS_LOCAL_ACCEPTED};
    assert(CsDispatchHit(&trace, &receipt, 42, 20));
    assert(ApiCustomStatusActive(&reader, 11, mark, &out));
    currentTime = 23;
    CsEffectsOnGameThread();
    assert(g_cs.instanceCount == 0 && !ApiCustomStatusActive(&reader, 11, mark, &out));
    assert(out.size == sizeof out);
    puts("PASS SDK active readback on the game thread, exact recipient, quiet expiry and world-change retirement");
    return 0;
}
#endif
