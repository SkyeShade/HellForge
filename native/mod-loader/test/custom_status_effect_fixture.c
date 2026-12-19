#define main PriorStatusFixture
#include "custom_status_loader_fixture.c"
#undef main
#include <stdlib.h>

#ifndef HF_STATUS_AUTHORED_EFFECTS
int main(void)
{
    fputs("RED: an accepted named mark has no author begin/end callbacks\n", stderr);
    return 1;
}
#else
static HfMod author = {"fixture.effect", 0, 0, 0}, outer = {"fixture.outer", 0, 0, 0};
static unsigned starts, ends;
static int markCounter, failStart, invalidateOnStart;
static HfStatusEffectEnd lastEnd;
static int reenterDuringSweep, switchEffectDuringSweep;

static int ReenteringRecipient(uint64_t world, HfsTarget target)
{
    assert(!g_csLock && !CsLifecycleAllowed()); /* adapter may read; lifecycle must not nest */
    if (switchEffectDuringSweep)
    {
        switchEffectDuringSweep = 0;
        assert(g_csEffectCount == 1);
        g_csEffects[0].sequence++; /* simulate a different ledger entry behind this snapshot */
    }
    if (reenterDuringSweep)
    {
        reenterDuringSweep = 0;
        CsEffectsTick(world, 13);
    }
    return FixtureRecipient(world, target);
}

static int BeginMark(HfMod* mod, const HfStatusContact* c, void* user, uint64_t* token)
{
    assert(mod == &author && user == &author && g_callingMod == &author && !g_csLock && !CsLifecycleAllowed());
    assert(GetCurrentThreadId() == g_gameThread && c->recipient == 11 && c->recipient_incarnation == 100);
    starts++;
    if (failStart) return -1;
    markCounter++;
    *token = 500 + starts;
    if (invalidateOnStart) verifiedTarget = 0;
    return 1;
}

static void EndMark(HfMod* mod, const HfStatusEffectEnd* end, void* user)
{
    assert(mod == &author && user == &author && g_callingMod == &author && !g_csLock && !CsLifecycleAllowed());
    assert(GetCurrentThreadId() == g_gameThread && end->size == sizeof *end);
    markCounter--;
    ends++;
    lastEnd = *end;
}

static int ContactAt(HfsKey key, uint32_t recipient, uint64_t sequence, double now)
{
    HfsHitTrace pending = AuthoredTrace(key, recipient, sequence);
    HfsHitReceipt receipt = {pending, HFS_LOCAL_ACCEPTED};
    return CsDispatchHit(&pending, &receipt, 42, now);
}

#ifdef HF_CS_RETIREMENT_RESERVATION
static void CheckRetirementReservation(HfsKey key, uint32_t running, uint32_t pending, const HfMod* const* retiring)
{
    assert(HfsId(&g_cs, running) && !HfsId(&g_cs, pending) && markCounter == 1);
    assert(!CsReserveRetirement(retiring, 1) && markCounter == 1); /* no early undo */
    CsEffectsTick(42, 20);
    assert(!markCounter && HfsId(&g_cs, running));
    fixtureThread = 2;
    assert(!CsReserveRetirement(retiring, 1)); /* a successful fallback on the wrong thread is not proof */
    fixtureThread = 1;
    assert(CsReserveRetirement(retiring, 1));
    unsigned before = starts;
    assert(!ContactAt(key, 11, 100, 20.25) && starts == before);
    assert(HfsId(&g_cs, running) && !HfsId(&g_cs, pending));
    CsCancelRetirement(retiring, 1); /* downstream LiveContentMake refusal */
    assert(ContactAt(key, 11, 101, 20.25) && starts == before + 1 && markCounter == 1);
    CsEffectsTick(42, 22.25);
    assert(!markCounter && CsReserveRetirement(retiring, 1));
    assert(!ContactAt(key, 11, 102, 22.5));
}
#endif

int main(int argc, char** argv)
{
    assert(PriorStatusFixture(1, NULL) == 0);
    const HfsKey key = {HF_STATUS_BIND_HIT, 77, 1};
    const HfsTarget enemy = {11, 100};
    const uint64_t world = 42;
    HfStatusDef def = {.size = sizeof def, .name = "tracking_mark", .title = "Synthetic tracker",
        .duration = 2, .eligible = EnemiesOnly, .user = &author, .begin = BeginMark};
    g_callingMod = &author;
    g_modsSettingUp = 1;
    assert(!ApiRegisterStatus(&author, &def));
    HfStatusDef old = def;
    old.size = HF_STATUS_DEF_BASE_SIZE;
    old.name = "prefix";
    void* prefix = malloc(HF_STATUS_DEF_BASE_SIZE);
    assert(prefix);
    memcpy(prefix, &old, HF_STATUS_DEF_BASE_SIZE);
    uint32_t metadataOnly = ApiRegisterStatus(&author, prefix);
    free(prefix);
    assert(metadataOnly);
    def.end = EndMark;
    const uint32_t mark = ApiRegisterStatus(&author, &def);
    assert(mark);
    g_modsSettingUp = 0;
    const HfMod* boot[] = {&author};
    CsCommitOwners(NULL, 0, boot, 1);
    assert(HfsBind(&g_cs, key, &author, mark, 7, 0));
    g_callingMod = &outer;
    g_csRecipientValid = FixtureRecipient;
    /* Without a reviewed retirement and tick route, don't allow a side effect. */
    assert(!ContactAt(key, 11, 1, 9) && !starts);
    g_csEffectsReady = 1; /* synthetic host has synchronous game-thread retirement and owns the clock */
    assert(!ContactAt(key, 12, 2, 10) && !starts); /* author refused */
    failStart = 1;
    assert(!ContactAt(key, 11, 3, 10) && starts == 1 && ends == 0 && !markCounter && !HfsActive(&g_cs, enemy, mark, 10));
    failStart = 0;
    if (argc == 1 || strcmp(argv[1], "recipient"))
    {
        for (uint32_t i = 0; i < HFS_INSTANCES; i++)
            g_cs.instances[i] = (HfsInstance){{1000 + i, 1}, metadataOnly, 1, 2};
        g_cs.instanceCount = HFS_INSTANCES; /* expired metadata is reclaimable before begin */
    }
    assert(ContactAt(key, 11, 4, 10) && starts == 2 && ends == 0 && markCounter == 1);
    assert(HfsActive(&g_cs, enemy, mark, 10));
    assert(ContactAt(key, 11, 5, 11) && starts == 2 && HfsActive(&g_cs, enemy, mark, 12.9));
    fixtureThread = 2;
    CsEffectsTick(world, 13);
    assert(!ends && markCounter == 1);
    fixtureThread = 1;
    g_csRecipientValid = ReenteringRecipient;
    reenterDuringSweep = 1;
    switchEffectDuringSweep = 1;
    CsEffectsTick(world, 13);
    assert(!reenterDuringSweep && !switchEffectDuringSweep && !ends && markCounter == 1);
    CsEffectsTick(world, 13);
    assert(ends == 1 && !markCounter && !HfsActive(&g_cs, enemy, mark, 13));
    assert(lastEnd.reason == HF_STATUS_END_EXPIRED && lastEnd.token == 502 && lastEnd.recipient_valid == 1);
    assert(lastEnd.contact.source == key.source && lastEnd.contact.recipient_incarnation == 100 && lastEnd.contact.strength == 7);
    CsEffectsTick(world, 13);
    assert(ends == 1);

    invalidateOnStart = 1;
    assert(!ContactAt(key, 11, 6, 14) && starts == 3 && ends == 2 && !markCounter);
    assert(lastEnd.reason == HF_STATUS_END_CANCELLED && !lastEnd.recipient_valid && lastEnd.token == 503);
    invalidateOnStart = 0;
    verifiedTarget = 1;
    assert(ContactAt(key, 11, 7, 15) && starts == 4 && markCounter == 1);
    verifiedTarget = 0; /* target was removed or recycled: sender cannot act on a new entity */
    CsEffectsTick(world, 15.25);
    assert(ends == 3 && !markCounter && lastEnd.reason == HF_STATUS_END_TARGET_LOST && !lastEnd.recipient_valid);
    assert(!HfsActive(&g_cs, enemy, mark, 15.25));
    verifiedTarget = 1;

    assert(ContactAt(key, 11, 8, 16) && starts == 5 && markCounter == 1);
    g_csEffectsReady = 0; /* stopping new effects must not strand an old one */
    CsEffectsTick(world + 1, 16.5);
    assert(ends == 4 && !markCounter && lastEnd.reason == HF_STATUS_END_WORLD_ENDED && !lastEnd.recipient_valid);
    g_csEffectsReady = 1;
    assert(ContactAt(key, 11, 9, 18) && starts == 6 && markCounter == 1);
    HfMod replacement = {"fixture.effect", 0, 0, 1};
    HfStatusDef replacementDef = {.size = HF_STATUS_DEF_BASE_SIZE, .name = "tracking_mark", .duration = 2,
        .eligible = EnemiesOnly, .user = &replacement};
    g_callingMod = g_liveSetup = &replacement;
    uint32_t next = ApiRegisterStatus(&replacement, &replacementDef);
    assert(next && !HfsId(&g_cs, next));
    g_callingMod = &outer;
    const HfMod* retiring[] = {&author}, *added[] = {&replacement};
    fixtureThread = 2;
    assert(!CsCommitOwners(retiring, 1, added, 1) && HfsId(&g_cs, mark) && !HfsId(&g_cs, next));
    assert(!CsEndOwnerEffects(&author) && ends == 4 && markCounter == 1);
    assert(!CsForget(&author) && HfsId(&g_cs, mark)); /* no callbacks off-thread or losing their state */
    fixtureThread = 1;
#ifndef HF_CS_RETIREMENT_RESERVATION
    fputs("RED: transaction cannot reserve an old author generation without tearing down a live token\n", stderr);
    return 1;
#else
    CheckRetirementReservation(key, mark, next, retiring);
#endif
    assert(CsCommitOwners(retiring, 1, added, 1) && !HfsId(&g_cs, mark) && HfsId(&g_cs, next));
    assert(CsForget(&author) && CsForget(&replacement) && g_callingMod == &outer && CsLifecycleAllowed());
    puts("Author mark callbacks: exact start/end, refusal, failed start, expiry, retirement, no stale target.");
    return 0;
}


#endif
