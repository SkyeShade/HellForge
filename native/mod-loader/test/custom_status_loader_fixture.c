#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifndef _WIN32
#include <threads.h>
#endif
#ifndef _WIN32
#define __declspec(x)
#endif
#include "../../mod-sdk/hellforge_mod.h"

typedef int SRWLOCK;
#define SRWLOCK_INIT 0
typedef int CONDITION_VARIABLE;
#define CONDITION_VARIABLE_INIT 0
#define INFINITE 0xffff
static void (*fixtureWhileWaiting)(int* lock);
static void SleepConditionVariableSRW(int* cv, int* lock, unsigned timeout, unsigned flags)
{
    (void)cv; (void)timeout; (void)flags;
    assert(fixtureWhileWaiting && *lock == 1);
    fixtureWhileWaiting(lock);
    assert(*lock == 1);
}
static void WakeAllConditionVariable(int* cv) { (void)cv; }

static void AcquireSRWLockExclusive(int* lock) { assert(*lock == 0); *lock = 1; }
static void ReleaseSRWLockExclusive(int* lock) { assert(*lock == 1); *lock = 0; }
#define AcquireSRWLockShared AcquireSRWLockExclusive
#define ReleaseSRWLockShared ReleaseSRWLockExclusive

struct HfMod { char id[80]; int editor, removing, staging; };
enum { RANK_EDITOR = 2 };
static int ModGone(const HfMod* mod) { return mod->removing; }
static int ModRank(const HfMod* mod) { return mod->editor ? RANK_EDITOR : 0; }
static void ApiLog(HfMod* mod, const char* message, ...) { assert(mod && message); }

static HfMod* g_callingMod;
static HfMod* g_liveSetup;
static int g_modsSettingUp;
static unsigned g_gameThread = 1;
static _Thread_local unsigned fixtureThread = 1;
static unsigned GetCurrentThreadId(void) { return fixtureThread; }
#include "../custom_status.c"
#ifdef HF_CS_TRANSACTION
static int acceptSource;
static HfMod* removeDuringCheck;
static int FixtureReady(const HfMod* mod, HfsKey key)
{
    if (removeDuringCheck && removeDuringCheck == mod) removeDuringCheck->removing = 1;
    return mod && acceptSource && key.kind == HF_STATUS_BIND_HIT && key.source == 10 && key.slot == 0;
}
#endif

#ifdef HF_CS_AUTHORED_ELIGIBILITY
static HfStatusContact lastContact;
static unsigned ruleCalls;
static HfMod* retireDuringRule;
static int verifiedTarget = 1;
static int ruleWrongOwner;
static int fixtureDecision = 1;

static int FixtureRecipient(uint64_t world, HfsTarget target)
{
    return world == 42 && target.incarnation == 100 && target.entity >= 11 && target.entity <= 13 ? verifiedTarget : 0;
}

static int EnemiesOnly(HfMod* mod, const HfStatusContact* contact, void* user)
{
    assert(GetCurrentThreadId() == g_gameThread && mod == user && g_csLock == 0 && !CsLifecycleAllowed());
    assert(contact->size == sizeof *contact && contact->recipient_incarnation == 100);
    if (g_callingMod != mod) ruleWrongOwner = 1;
    ruleCalls++;
    lastContact = *contact;
    if (retireDuringRule) retireDuringRule->removing = 1; /* removal may start while predicate runs */
    return contact->recipient == 11 ? fixtureDecision : 0; /* synthetic enemy; 12 player, 13 ally */
}

static HfsHitTrace AuthoredTrace(HfsKey key, uint32_t target, uint64_t ticket)
{
    return (HfsHitTrace){key, {target, 100}, ticket, 42};
}

typedef struct FixtureWorker
{
    HfsHitTrace* pending;
    const HfsHitReceipt* receipt;
} FixtureWorker;

static int ProbeOffThread(void* args)
{
    FixtureWorker* work = args;
    fixtureThread = 2;
    int accepted = CsDispatchHit(work->pending, work->receipt, 42, 10);
    fixtureThread = 1;
    return accepted;
}

static int CheckAuthoredEligibility(void)
{
    HfMod mod = {"fixture.author", 0, 0, 0};
    HfStatusDef d = {.size = sizeof d, .name = "tracking_mark", .title = "Tracking Mark", .duration = 3};
    g_callingMod = &mod;
    g_modsSettingUp = 1;
    assert(!ApiRegisterStatus(&mod, &d)); /* no implicit eligibility default */
    d.eligible = EnemiesOnly;
    d.user = &mod;
    unsigned mark = ApiRegisterStatus(&mod, &d);
    assert(mark);
    g_modsSettingUp = 0;
    const HfMod* boot[] = {&mod};
    CsCommitOwners(NULL, 0, boot, 1);
    HfMod outer = {"fixture.outer", 0, 0, 0};
    g_callingMod = &outer;

    HfsKey hit = {HF_STATUS_BIND_HIT, 30, 0}, blast = {HF_STATUS_BIND_SPLASH, 30, 1}, area = {HF_STATUS_BIND_AREA, 20, 2};
    /* The synthetic producer's only engine facts are the native contact receipt and live recipient incarnation. */
    assert(HfsBind(&g_cs, hit, &mod, mark, 70, 0));
    assert(HfsBind(&g_cs, blast, &mod, mark, 70, 0));
    assert(HfsBind(&g_cs, area, &mod, mark, 40, 0));
    g_csRecipientValid = FixtureRecipient;
    HfsHitTrace pending = AuthoredTrace(hit, 11, 1); /* stun-immune enemy is represented by no stock status at all */
    HfsHitReceipt receipt = {pending, HFS_LOCAL_ACCEPTED};
    FixtureWorker work = {&pending, &receipt};
#ifndef _WIN32
    thrd_t worker;
    int workerResult = -1;
    assert(thrd_create(&worker, ProbeOffThread, &work) == thrd_success);
    assert(thrd_join(worker, &workerResult) == thrd_success && !workerResult);
#else
    assert(!ProbeOffThread(&work));
#endif
    assert(!ruleCalls && pending.ticket == 1);
    receipt.disposition = HFS_REMOTE_HANDOFF;
    assert(!CsDispatchHit(&pending, &receipt, 42, 10) && !ruleCalls && !pending.ticket);

    pending = AuthoredTrace(hit, 11, 2);
    receipt = (HfsHitReceipt){pending, HFS_LOCAL_ACCEPTED};
    verifiedTarget = -1; /* resolution errors are not accepted */
    assert(!CsDispatchHit(&pending, &receipt, 42, 10) && !ruleCalls);
    verifiedTarget = 1;
    pending = AuthoredTrace(hit, 11, 3);
    receipt = (HfsHitReceipt){pending, HFS_LOCAL_ACCEPTED};
    assert(CsDispatchHit(&pending, &receipt, 42, 10) && ruleCalls == 1);
    if (ruleWrongOwner || g_callingMod != &outer || !CsLifecycleAllowed())
    {
        fputs("RED: authored rule did not scope the calling-mod context to the definition owner\n", stderr);
        return 0;
    }
    assert(lastContact.kind == hit.kind && lastContact.source == hit.source && lastContact.slot == hit.slot);
    assert(HfsActive(&g_cs, pending.target, mark, 12.99) && !HfsActive(&g_cs, pending.target, mark, 13));
    assert(!CsDispatchHit(&pending, &receipt, 42, 11) && ruleCalls == 1);

    pending = AuthoredTrace(blast, 12, 4);
    receipt = (HfsHitReceipt){pending, HFS_LOCAL_ACCEPTED};
    assert(!CsDispatchHit(&pending, &receipt, 42, 10) && ruleCalls == 2);
    assert(!ruleWrongOwner && g_callingMod == &outer);
    assert(lastContact.kind == blast.kind && lastContact.slot == 1 && !HfsActive(&g_cs, pending.target, mark, 10));

    HfsFieldKey field = {1, 42, 1000};
    assert(HfsAreaMade(&g_cs, area, field, 16));
    HfsTarget enemy = {11, 100}, ally = {13, 100};
    fixtureThread = 2;
    assert(!CsDispatchArea(field, enemy, 1, 0.5f, 14) && ruleCalls == 2);
    fixtureThread = 1;
    assert(!CsDispatchArea(field, ally, 1, 1, 14) && ruleCalls == 3 && !HfsActive(&g_cs, ally, mark, 14));
    assert(CsDispatchArea(field, enemy, 1, 0.5f, 14) && ruleCalls == 4);
    assert(lastContact.kind == area.kind && lastContact.source == area.source && lastContact.slot == area.slot);
    assert(HfsActive(&g_cs, enemy, mark, 15)->strength == 20);
    assert(!CsDispatchArea(field, enemy, 0, 1, 15) && ruleCalls == 4);
    HfsAreaRetire(&g_cs, field);
    assert(!CsDispatchArea(field, enemy, 1, 1, 15) && ruleCalls == 4);

    pending = AuthoredTrace(hit, 11, 5);
    receipt = (HfsHitReceipt){pending, HFS_LOCAL_ACCEPTED};
    fixtureDecision = -1;
    assert(!CsDispatchHit(&pending, &receipt, 42, 17) && ruleCalls == 5 && !HfsActive(&g_cs, enemy, mark, 17));
    fixtureDecision = 1;
    pending = AuthoredTrace(hit, 11, 6);
    receipt = (HfsHitReceipt){pending, HFS_LOCAL_ACCEPTED};
    retireDuringRule = &mod;
    assert(!CsDispatchHit(&pending, &receipt, 42, 17) && ruleCalls == 6 && !HfsActive(&g_cs, enemy, mark, 17));
    retireDuringRule = NULL;
    CsForget(&mod);
    assert(!HfsId(&g_cs, mark));
    assert(!ruleWrongOwner && g_callingMod == &outer);
    g_callingMod = NULL;
    return 1;
}
#endif

static CsContact retireProbeContact;
static int retiredGenerationWasClosed;

static void SimulateReplacementWait(int* lock)
{
    assert(g_csInFlight);
    ReleaseSRWLockExclusive(lock);
    g_csInFlight = NULL; /* first lease returns while the lifecycle thread is waiting */
    CsDecision another = CsBeginDecision(&retireProbeContact);
    retiredGenerationWasClosed = !another.owner;
    g_csInFlight = NULL; /* don't hang the broken implementation on its newly admitted lease */
    AcquireSRWLockExclusive(lock);
}

static int CheckRetirementClosing(void)
{
    HfMod old = {"fixture.close", 0, 0, 0}, replacement = {"fixture.close", 0, 0, 1};
    HfStatusDef d = {sizeof d, "mark", "Mark", 2, EnemiesOnly, &old, NULL, NULL};
    g_modsSettingUp = 1;
    g_callingMod = &old;
    unsigned original = ApiRegisterStatus(&old, &d);
    assert(original);
    g_modsSettingUp = 0;
    const HfMod* oldOwner[] = {&old}, *newOwner[] = {&replacement};
    CsCommitOwners(NULL, 0, oldOwner, 1);
    HfsKey key = {HF_STATUS_BIND_HIT, 50, 0};
    assert(HfsBind(&g_cs, key, &old, original, 80, 0));
    retireProbeContact = (CsContact){key, {11, 100}, {0}, 42, 10, 1};
    assert(CsBeginDecision(&retireProbeContact).owner == &old);
    g_liveSetup = g_callingMod = &replacement;
    d.user = &replacement;
    unsigned next = ApiRegisterStatus(&replacement, &d);
    assert(next);
    fixtureWhileWaiting = SimulateReplacementWait;
    fixtureThread = 2; /* lifecycle worker, not the game thread owning the first lease */
    CsCommitOwners(oldOwner, 1, newOwner, 1);
    fixtureThread = 1;
    fixtureWhileWaiting = NULL;
    assert(HfsId(&g_cs, next) && !HfsId(&g_cs, original));
    CsForget(&replacement);
    if (!retiredGenerationWasClosed)
    {
        fputs("RED: retiring owner acquired a new lease while replacement waited\n", stderr);
        return 0;
    }
    return 1;
}

static int FixtureNeverApply(HfMod* mod, const HfStatusContact* c, void* user)
{
    (void)mod; (void)c; (void)user;
    return 0;
}

#ifdef HF_CS_NAMED_SAVE
static uint64_t fixtureSourceGeneration = 44;
static uint64_t FixtureSourceGeneration(const HfMod* mod, HfsKey key)
{
    assert(g_csLock == 1);
    return mod->editor && FixtureReady(mod, key) ? fixtureSourceGeneration : 0;
}

static uint32_t FixtureDefineSavedStatus(HfMod* owner)
{
    HfStatusDef def = {.size = sizeof def, .name = "mark", .duration = 2, .eligible = EnemiesOnly, .user = owner};
    g_modsSettingUp = 1;
    g_callingMod = owner;
    uint32_t id = ApiRegisterStatus(owner, &def);
    g_callingMod = NULL;
    g_modsSettingUp = 0;
    const HfMod* added[] = {owner};
    assert(id && CsCommitOwners(NULL, 0, added, 1));
    return id;
}

static void CheckNamedSave(void)
{
    HfMod ed = {"hellforge.editor", 1, 0, 0}, wrong = {"fixture.wrong", 1, 0, 0};
    HfMod former = {"fixture.former", 0, 0, 0}, author = {"fixture.fresh", 0, 0, 0};
    HfStatusBindingTarget slot = {sizeof slot, HF_STATUS_BIND_HIT, 10, 0, 0};
    HfsKey key = {HF_STATUS_BIND_HIT, 10, 0}, neighbor = {HF_STATUS_BIND_HIT, 10, 1};
    HfStatusBindingValue out = {.size = sizeof out};
    memset(&g_cs, 0, sizeof g_cs);
    uint32_t absent = FixtureDefineSavedStatus(&former);
    uint32_t fresh = FixtureDefineSavedStatus(&author);
    assert(absent && fresh && HfsBind(&g_cs, key, &ed, absent, 19, 1));
    assert(HfsBind(&g_cs, key, &author, fresh, 7, 0));
    assert(HfsBind(&g_cs, neighbor, &ed, fresh, 32, 1));
    assert(CsForget(&former));
    acceptSource = 1;
    g_csReady = FixtureReady;
    assert(!ApiPrepareStatusBinding(&ed, &slot, "fixture.fresh:mark", 30, fixtureSourceGeneration, fresh)); /* no trusted source generation, no save allowed */
    g_csReadyGeneration = FixtureSourceGeneration;
    assert(!ApiPrepareStatusBinding(&author, &slot, "fixture.fresh:mark", 30, fixtureSourceGeneration, fresh));
    assert(!ApiPrepareStatusBinding(&ed, &slot, "fixture.former:mark", 30, fixtureSourceGeneration, absent)); /* missing selectable definition */
    assert(!ApiPrepareStatusBinding(&ed, &slot, "fixture.fresh:mark", 0, fixtureSourceGeneration, fresh));
    uint64_t t = ApiPrepareStatusBinding(&ed, &slot, "fixture.fresh:mark", 30, fixtureSourceGeneration, fresh);
    assert(t && !ApiPrepareStatusBinding(&ed, &slot, "", 0, fixtureSourceGeneration, 0)); /* one short editor save at a time */
    assert(ApiGetStatusBinding(&ed, &slot, &out) && (out.flags & HF_STATUS_BIND_UNAVAILABLE) &&
        !out.current[0] && !strcmp(out.unavailable, "fixture.former:mark"));
    assert(!ApiSetStatusBinding(&ed, &slot, "", 0, 0) && !ApiSetStatusBinding(&author, &slot, NULL, 0, 0));
    assert(ApiFinishStatusBinding(&wrong, t, 1) == HF_STATUS_SAVE_INVALID);
    fixtureThread = 2;
    assert(ApiFinishStatusBinding(&ed, t, 1) == HF_STATUS_SAVE_INVALID);
    fixtureThread = 1;
    assert(ApiFinishStatusBinding(&ed, t, 0) == HF_STATUS_SAVE_CANCELLED); /* settings write failed */
    assert(HfsRead(&g_cs, key, 0)->id == absent && HfsRead(&g_cs, key, 0)->owner == &ed &&
        HfsRead(&g_cs, key, 0)->strength == 19 && HfsRead(&g_cs, neighbor, 0)->strength == 32);
    assert(ApiFinishStatusBinding(&ed, t, 1) == HF_STATUS_SAVE_INVALID);
    t = ApiPrepareStatusBinding(&ed, &slot, "fixture.fresh:mark", 30, fixtureSourceGeneration, fresh);
    assert(t && ApiFinishStatusBinding(&ed, t, 1) == HF_STATUS_SAVE_COMMITTED);
    assert(ApiGetStatusBinding(&ed, &slot, &out) && !(out.flags & HF_STATUS_BIND_UNAVAILABLE) &&
        !strcmp(out.current, "fixture.fresh:mark") && out.current_strength == 30 &&
        !strcmp(out.base, "fixture.fresh:mark") && out.base_strength == 7);
    t = ApiPrepareStatusBinding(&ed, &slot, "", 0, fixtureSourceGeneration, 0);
    assert(t && ApiFinishStatusBinding(&ed, t, 1) == HF_STATUS_SAVE_COMMITTED);
    assert(ApiGetStatusBinding(&ed, &slot, &out) && (out.flags & HF_STATUS_BIND_OVERRIDDEN) && !out.current[0]);
    t = ApiPrepareStatusBinding(&ed, &slot, NULL, 0, fixtureSourceGeneration, 0);
    assert(t && ApiFinishStatusBinding(&ed, t, 1) == HF_STATUS_SAVE_COMMITTED);
    assert(ApiGetStatusBinding(&ed, &slot, &out) && !(out.flags & HF_STATUS_BIND_OVERRIDDEN) && out.current_strength == 7);

    t = ApiPrepareStatusBinding(&ed, &slot, "fixture.fresh:mark", 30, fixtureSourceGeneration, fresh);
    fixtureSourceGeneration++;
    assert(t && ApiFinishStatusBinding(&ed, t, 1) == HF_STATUS_SAVE_STALE);
    assert(ApiGetStatusBinding(&ed, &slot, &out) && !(out.flags & HF_STATUS_BIND_OVERRIDDEN) && out.current_strength == 7);
    t = ApiPrepareStatusBinding(&ed, &slot, "fixture.fresh:mark", 30, fixtureSourceGeneration, fresh);
    assert(t && CsForget(&author));
    fresh = FixtureDefineSavedStatus(&author);
    assert(fresh);
    assert(ApiFinishStatusBinding(&ed, t, 1) == HF_STATUS_SAVE_STALE); /* same name is a different live definition */
    assert(ApiGetStatusBinding(&ed, &slot, &out) && !(out.flags & HF_STATUS_BIND_OVERRIDDEN) && !out.current[0]);
    t = ApiPrepareStatusBinding(&ed, &slot, "fixture.fresh:mark", 30, fixtureSourceGeneration, fresh);
    assert(t && CsForget(&ed) && ApiFinishStatusBinding(&ed, t, 1) == HF_STATUS_SAVE_STALE);
    g_csReadyGeneration = NULL;
    g_csReady = NULL;
}
#endif

int main(int argc, char** argv)
{
    (void)argv;
    if (argc > 1) return CheckRetirementClosing() ? 0 : 1;
    HfMod a = {"fixture.a", 0, 0, 0}, ed = {"fixture.editor", 1, 0, 0}, b = {"fixture.b", 0, 0, 0};
    HfStatusDef d = {sizeof d, "mark", "Mark", 2, FixtureNeverApply, NULL, NULL, NULL};
    HfStatusBindingTarget t = {sizeof t, HF_STATUS_BIND_HIT, 10, 0, 0};
    HfStatusBindingValue v = {0};
    v.size = sizeof v;
    assert(!ApiRegisterStatus(&a, &d));
    g_modsSettingUp = 1;
    g_callingMod = &a;
    assert(ApiRegisterStatus(&a, &d));
    assert(!ApiRegisterStatus(&b, &d));
    g_modsSettingUp = 0;
#ifdef HF_CS_TRANSACTION
    const HfMod* boot[] = {&a};
    CsCommitOwners(NULL, 0, boot, 1);
    g_csReady = FixtureReady;
#endif
    unsigned index = 0;
    HfContent content = {0};
    assert(CsContent(&index, sizeof content, &content));
    assert(content.kind == HF_KIND_CUSTOM_STATUS && !strcmp(content.name, "fixture.a:mark"));
    assert(ApiGetStatusBinding(&ed, &t, &v) && !(v.flags & HF_STATUS_BIND_READY));
    assert(!ApiSetStatusBinding(&a, &t, "fixture.a:mark", 100, 0));
#ifdef HF_CS_TRANSACTION
    acceptSource = 1;
    HfStatusBindingTarget wrong = t;
    wrong.source = 11;
    assert(ApiGetStatusBinding(&ed, &wrong, &v) && !(v.flags & HF_STATUS_BIND_READY));
    assert(!ApiSetStatusBinding(&a, &wrong, "fixture.a:mark", 100, 0));
#else
    g_csBridges = 1u << HF_STATUS_BIND_HIT;
#endif
    assert(ApiSetStatusBinding(&a, &t, "fixture.a:mark", 100, 0));
    assert(!ApiSetStatusBinding(&b, &t, "fixture.a:mark", 100, 0));
    assert(ApiGetStatusBinding(&ed, &t, &v) && (v.flags & HF_STATUS_BIND_READY));
    assert(!strcmp(v.current, "fixture.a:mark") && !strcmp(v.base, v.current));
    assert(ApiSetStatusBinding(&ed, &t, "", 0, 0));
    assert(ApiGetStatusBinding(&ed, &t, &v) && (v.flags & HF_STATUS_BIND_OVERRIDDEN) && !v.current[0]);
    assert(ApiSetStatusBinding(&ed, &t, NULL, 0, 0));
    assert(ApiGetStatusBinding(&ed, &t, &v) && !(v.flags & HF_STATUS_BIND_OVERRIDDEN) && !strcmp(v.current, v.base));
    CsForget(&a);
    strcpy(a.id, "fixture.reused");
    if (strcmp(content.mod, "fixture.a"))
    {
        fputs("RED: retained catalogue identity aliases reused mod metadata\n", stderr);
        return 1;
    }
    index = 0;
    assert(!CsContent(&index, sizeof content, &content));
    assert(ApiGetStatusBinding(&ed, &t, &v) && !v.current[0]);
    HfMod old = {"fixture.replace", 0, 0, 0}, staged = {"fixture.replace", 0, 0, 1}, refused = {"fixture.refused", 0, 0, 1};
    g_liveSetup = g_callingMod = &refused;
    d.title = "Must not be listed";
    assert(ApiRegisterStatus(&refused, &d));
    index = 0;
    if (CsContent(&index, sizeof content, &content))
    {
        fputs("RED: a staged definition is visible before live init has committed\n", stderr);
        return 1;
    }
#ifdef HF_CS_TRANSACTION
    CsForget(&refused); /* TxnUnstage/CodeRemove: refusal or failed game-thread dispatch */
    g_modsSettingUp = 1;
    g_liveSetup = NULL;
    g_callingMod = &old;
    d.title = "Running generation";
    unsigned first = ApiRegisterStatus(&old, &d);
    assert(first);
    index = 0;
    assert(!CsContent(&index, sizeof content, &content));
    g_modsSettingUp = 0;
    const HfMod* oldBoot[] = {&old};
    CsCommitOwners(NULL, 0, oldBoot, 1);
    assert(CsContent(&index, sizeof content, &content) && content.id == first);
    assert(ApiSetStatusBinding(&ed, &t, "fixture.replace:mark", 90, 0));

    g_liveSetup = g_callingMod = &staged;
    d.title = "New generation";
    unsigned second = ApiRegisterStatus(&staged, &d);
    assert(second && second != first);
    assert(!ApiRegisterStatus(&staged, &d)); /* duplicate within one generation */
    index = 0;
    assert(CsContent(&index, sizeof content, &content) && content.id == first && !strcmp(content.title, "Running generation"));
    index = 1;
    assert(!CsContent(&index, sizeof content, &content));
    CsForget(&staged); /* rollback must not touch active generation or its choices */
    index = 0;
    assert(CsContent(&index, sizeof content, &content) && content.id == first);
    assert(ApiGetStatusBinding(&ed, &t, &v) && !(v.flags & HF_STATUS_BIND_UNAVAILABLE) && !strcmp(v.current, content.name));

    unsigned final = ApiRegisterStatus(&staged, &d);
    assert(final && final != second);
    const HfMod* retired[] = {&old}, *added[] = {&staged};
    CsCommitOwners(retired, 1, added, 1);
    CsForget(&old); /* normal retire or retry must not remove new generation */
    index = 0;
    assert(CsContent(&index, sizeof content, &content) && content.id == final && !strcmp(content.title, "New generation"));
    assert(ApiGetStatusBinding(&ed, &t, &v) && (v.flags & HF_STATUS_BIND_UNAVAILABLE) && !v.current[0] &&
        !strcmp(v.unavailable, "fixture.replace:mark"));
    removeDuringCheck = &ed; /* readiness was valid, then the calling owner began an unload */
    if (ApiSetStatusBinding(&ed, &t, "fixture.replace:mark", 95, 0))
    {
        fputs("RED: removing owner could write a binding after validation\n", stderr);
        return 1;
    }
    removeDuringCheck = NULL;
    ed.removing = 0;
    assert(ApiGetStatusBinding(&ed, &t, &v) && (v.flags & HF_STATUS_BIND_UNAVAILABLE) && !v.current[0]);
    assert(ApiSetStatusBinding(&ed, &t, "fixture.replace:mark", 95, 0)); /* explicit re-resolution on new generation */
    assert(ApiGetStatusBinding(&ed, &t, &v) && !(v.flags & HF_STATUS_BIND_UNAVAILABLE) && !strcmp(v.current, content.name));
    CsForget(&staged); /* also called before waiting for game-thread dispatch */
    index = 0;
    assert(!CsContent(&index, sizeof content, &content));
    assert(ApiGetStatusBinding(&ed, &t, &v) && (v.flags & HF_STATUS_BIND_UNAVAILABLE) && !v.current[0] &&
        !strcmp(v.unavailable, "fixture.replace:mark"));
#else
    (void)old;
    (void)staged;
#endif
#ifndef HF_CS_AUTHORED_ELIGIBILITY
    fputs("RED: accepted contacts cannot be filtered by an author rule on the game thread\n", stderr);
    return 1;
#else
    if (!CheckAuthoredEligibility() || !CheckRetirementClosing()) return 1;
#endif
#ifndef HF_CS_NAMED_SAVE
    fputs("RED: no prepared named status choice preserves the retained layer on settings failure\n", stderr);
    return 1;
#else
    CheckNamedSave();
#endif
    puts("Custom status loader catalogue, binding guards and authored eligibility passed.");
    return 0;
}
