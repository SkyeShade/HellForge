/* Synthetic test of the same registry and queue used by the loader. */
#define _DEFAULT_SOURCE
#define HF_MOD_LOADER
#define __declspec(x)
#include "hellforge_mod.h"
#include <assert.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

typedef pthread_mutex_t SRWLOCK;
typedef pthread_cond_t CONDITION_VARIABLE;
#define SRWLOCK_INIT PTHREAD_MUTEX_INITIALIZER
#define CONDITION_VARIABLE_INIT PTHREAD_COND_INITIALIZER
#define AcquireSRWLockExclusive pthread_mutex_lock
#define ReleaseSRWLockExclusive pthread_mutex_unlock
#define SleepConditionVariableSRW(cond, lock, a, b) pthread_cond_wait(cond, lock)
#define WakeAllConditionVariable pthread_cond_broadcast
#define EDITOR_ID "hellforge.editor"
struct HfMod { char id[80]; int loaded, staging, removed, removing; };
static HfMod* g_callingMod;
static HfApi g_api;
static int g_modsSettingUp, g_tickState = 1;
static int ModGone(const HfMod* mod) { return mod && mod->removing; }

#include "../provider.c"

static HfMod g_owner = {"test.owner", 1, 0, 0, 0};
static HfMod g_editor = {EDITOR_ID, 1, 0, 0, 0};
static HfMod g_other = {"test.foreign", 1, 0, 0, 0};
static int g_calls, g_accept = 1;
static pthread_mutex_t g_testLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_testCondition = PTHREAD_COND_INITIALIZER;
static int g_wait, g_entered;
static atomic_int g_retired;

static int Apply(HfMod* mod, const HfProviderBatch* batch, HfProviderResult* result, void* user)
{
    assert(mod == &g_owner && batch->count > 0 && user == &g_calls);
    HfProviderGroup group = { .size = sizeof group };
    assert(ApiProviderGroup(&g_editor, 0, &group)); /* no host lock held across callback */
    ++g_calls;
    pthread_mutex_lock(&g_testLock);
    g_entered = 1;
    pthread_cond_broadcast(&g_testCondition);
    while (g_wait) pthread_cond_wait(&g_testCondition, &g_testLock);
    pthread_mutex_unlock(&g_testLock);
    result->effect = HF_PROVIDER_EFFECT_NEXT_USE;
    result->persistence = HF_PROVIDER_PERSIST_FAILED;
    snprintf(result->reason, sizeof result->reason, "owner receipt");
    return g_accept;
}

static uint64_t Register(const char* key)
{
    HfProviderField defs[] = {
        {.size = sizeof(HfProviderField), .type = HF_PROVIDER_U64,
            .flags = HF_PROVIDER_EDITABLE | HF_PROVIDER_ALLOW_AUTO | HF_PROVIDER_BOUNDED,
            .key = "power", .title = "Power",
            .minimum = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 0}},
            .maximum = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = UINT64_MAX}},
            .configured = {HF_PROVIDER_U64, HF_PROVIDER_AUTO}},
        {.size = sizeof(HfProviderField), .type = HF_PROVIDER_BOOL,
            .flags = HF_PROVIDER_EDITABLE,
            .key = "hud", .title = "HUD",
            .configured = {HF_PROVIDER_BOOL, HF_PROVIDER_PRESENT, {.u64 = 0}}}
    };
    HfProviderDef def = {.size = sizeof def, .field_count = 2, .title = "Test owner",
        .fields = defs, .apply = Apply, .user = &g_calls};
    snprintf(def.key, sizeof def.key, "%s", key);
    if (!strcmp(key, "profile"))
    {
        def.target_kind = HF_KIND_ENTITY;
        def.target = UINT64_C(0x12345678DEADBEEF);
        snprintf(def.target_section, sizeof def.target_section, "beam");
    }
    if (!strcmp(key, "legacy")) def.size = offsetof(HfProviderDef, target_kind);
    if (!strcmp(key, "legacy") || !strcmp(key, "bad-target"))
    {
        def.target_kind = HF_KIND_PROJECTILE;
        def.target = 5;
    }
    g_callingMod = &g_owner;
    g_modsSettingUp = 1;
    uint64_t generation = ApiProviderRegister(&g_owner, &def);
    g_callingMod = NULL;
    g_modsSettingUp = 0;
    memset(&defs, 0, sizeof defs); /* host must take an owned copy */
    return generation;
}


static uint64_t RegisterEnum(unsigned bad)
{
    HfProviderChoice choices[] = {
        {sizeof(HfProviderChoice), 0, 0, "Normal"},
        {sizeof(HfProviderChoice), 0, UINT64_MAX, "High"}
    };
    if (bad == 1) choices[1].value = 0;
    HfProviderEnumDef e = {.size = sizeof e, .choice_count = 2, .field = "mode", .choices = choices};
    HfProviderField field = {.size = sizeof field, .type = HF_PROVIDER_ENUM,
        .flags = HF_PROVIDER_EDITABLE | HF_PROVIDER_ALLOW_AUTO, .key = "mode", .title = "Fire mode",
        .default_value = {HF_PROVIDER_ENUM, HF_PROVIDER_PRESENT, {.u64 = 0}},
        .configured = {HF_PROVIDER_ENUM, HF_PROVIDER_AUTO}};
    if (bad == 2) field.default_value.data.u64 = 1;
    if (bad == 3) field.configured = (HfProviderValue){HF_PROVIDER_ENUM, HF_PROVIDER_PRESENT, {.u64 = 1}};
    if (bad == 4) strcpy(e.field, "unknown");
    HfProviderDef def = {.size = sizeof def, .field_count = 1, .key = "enum", .title = "Weapon",
        .fields = &field, .apply = Apply, .user = &g_calls, .enum_count = bad == 5 ? 0u : 1u, .enums = &e};
    if (bad == 6) { e.choice_count = 33; }
    g_callingMod = &g_owner;
    g_modsSettingUp = 1;
    uint64_t id = ApiProviderRegister(&g_owner, &def);
    g_callingMod = NULL;
    g_modsSettingUp = 0;
    if (id) ProviderActivate(&g_owner);
    memset(choices, 0, sizeof choices);
    return id;
}

static uint64_t SubmitEnum(uint64_t generation, uint64_t revision, uint32_t flags, uint64_t value)
{
    HfProviderEdit edit = {.key = "mode", .value = {HF_PROVIDER_ENUM, flags, {.u64 = value}}};
    HfProviderBatch batch = {sizeof batch, 1, generation, revision, &edit};
    return ApiProviderSubmit(&g_editor, &batch);
}

static uint64_t Submit(uint64_t generation, uint64_t revision, uint64_t hud)
{
    const HfProviderEdit edits[] = {
        {.key = "power", .value = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = UINT64_MAX - 1}}},
        {.key = "hud", .value = {HF_PROVIDER_BOOL, HF_PROVIDER_PRESENT, {.u64 = hud}}}
    };
    HfProviderBatch batch = {sizeof batch, 2, generation, revision, edits};
    assert(!ApiProviderSubmit(&g_other, &batch));
    return ApiProviderSubmit(&g_editor, &batch);
}

static HfProviderReceipt Poll(uint64_t ticket, uint32_t status)
{
    HfProviderReceipt r = { .size = sizeof r };
    assert(ticket && !ApiProviderPoll(&g_other, ticket, &r));
    assert(ApiProviderPoll(&g_editor, ticket, &r) && r.status == status);
    return r;
}

static void* Tick(void* unused) { ProviderTick(); return NULL; }
static void* Retire(void* unused) { ProviderRetire(&g_owner); atomic_store(&g_retired, 1); return NULL; }


static void EnumLegacyGuard(void)
{
    const size_t bytes = offsetof(HfProviderDef, enum_count);
    long page = sysconf(_SC_PAGESIZE);
    assert(page > 0 && (size_t)page >= bytes);
    char* memory = mmap(NULL, (size_t)page * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(memory != MAP_FAILED && mprotect(memory + page, (size_t)page, PROT_NONE) == 0);
    HfProviderField field = {.size = sizeof field, .type = HF_PROVIDER_BOOL, .flags = HF_PROVIDER_EDITABLE,
        .key = "toggle", .title = "Toggle"};
    HfProviderDef def = {.size = (uint32_t)bytes, .field_count = 1, .key = "legacy-abi", .title = "Old definition",
        .fields = &field, .apply = Apply, .user = &g_calls};
    HfProviderDef* legacy = (void*)(memory + page - bytes);
    memcpy(legacy, &def, bytes);
    g_callingMod = &g_owner; g_modsSettingUp = 1;
    uint64_t generation = ApiProviderRegister(&g_owner, legacy);
    g_callingMod = NULL; g_modsSettingUp = 0;
    assert(generation && munmap(memory, (size_t)page * 2) == 0);
    ProviderActivate(&g_owner);
    HfProviderField snapshot = {.size = sizeof snapshot};
    assert(ApiProviderField(&g_editor, generation, 1, 0, &snapshot) && !strcmp(snapshot.key, "toggle"));
    ProviderRetire(&g_owner);
}

static void EnumCases(void)
{
    for (unsigned bad = 1; bad <= 6; bad++) assert(!RegisterEnum(bad));
    uint64_t gen = RegisterEnum(0);
    assert(gen);
    HfProviderChoice choice = { .size = sizeof choice };
    assert(!ApiProviderEnumChoice(&g_other, gen, 1, "mode", 0, &choice));
    assert(!ApiProviderEnumChoice(&g_editor, gen, 1, "missing", 0, &choice));
    assert(ApiProviderEnumChoice(&g_editor, gen, 1, "mode", 0, &choice));
    assert(choice.value == 0 && !strcmp(choice.title, "Normal"));
    assert(ApiProviderEnumChoice(&g_editor, gen, 1, "mode", 1, &choice));
    assert(choice.value == UINT64_MAX && !strcmp(choice.title, "High"));
    assert(!ApiProviderEnumChoice(&g_editor, gen, 1, "mode", 2, &choice));

    int before = g_calls;
    Poll(SubmitEnum(gen, 1, HF_PROVIDER_PRESENT, 1), HF_PROVIDER_REFUSED);
    Poll(SubmitEnum(gen, 1, HF_PROVIDER_AUTO | HF_PROVIDER_PRESENT, 0), HF_PROVIDER_REFUSED);
    assert(g_calls == before);
    uint64_t ticket = SubmitEnum(gen, 1, HF_PROVIDER_PRESENT, 0);
    ProviderTick();
    Poll(ticket, HF_PROVIDER_COMMITTED);
    HfProviderField field = { .size = sizeof field };
    assert(ApiProviderField(&g_editor, gen, 2, 0, &field));
    assert(field.configured.flags == HF_PROVIDER_PRESENT && field.configured.data.u64 == 0);
    Poll(SubmitEnum(gen, 1, HF_PROVIDER_PRESENT, 0), HF_PROVIDER_STALE);
    assert(!ApiProviderEnumChoice(&g_editor, gen, 1, "mode", 0, &choice));

    HfProviderEdit seen = {.key = "mode", .value = {HF_PROVIDER_ENUM, HF_PROVIDER_PRESENT, {.u64 = 1}}};
    assert(!ApiProviderReport(&g_owner, gen, 2, 1, &seen));
    seen.value.data.u64 = UINT64_MAX;
    assert(ApiProviderReport(&g_owner, gen, 2, 1, &seen));
    assert(ApiProviderField(&g_editor, gen, 2, 0, &field) && field.effective.data.u64 == UINT64_MAX);

    ticket = SubmitEnum(gen, 2, HF_PROVIDER_AUTO, 0);
    ProviderTick();
    Poll(ticket, HF_PROVIDER_COMMITTED);
    assert(ApiProviderField(&g_editor, gen, 3, 0, &field) && field.configured.flags == HF_PROVIDER_AUTO);
    assert(ApiProviderEnumChoice(&g_editor, gen, 3, "mode", 0, &choice) && choice.value == 0);
    ProviderRetire(&g_owner);
    uint64_t replacement = RegisterEnum(0);
    assert(replacement > gen);
    assert(!ApiProviderEnumChoice(&g_editor, gen, 3, "mode", 0, &choice));
    assert(!SubmitEnum(gen, 3, HF_PROVIDER_PRESENT, 0));
    assert(ApiProviderEnumChoice(&g_editor, replacement, 1, "mode", 0, &choice));
    ProviderRetire(&g_owner);
}

int main(void)
{
    assert(!hellforge_provider_api_v2());
    g_api.provider_report = ApiProviderReport;
    g_api.size = sizeof g_api;
    assert(hellforge_provider_api_v2() == &g_api);
    g_owner.staging = 1;
    uint64_t gen = Register("profile");
    assert(gen && !Register("profile"));
    HfProviderGroup group = { .size = sizeof group };
    assert(!ApiProviderGroup(&g_editor, 0, &group));
    g_owner.staging = 0;
    assert(!ApiProviderGroup(&g_editor, 0, &group));
    assert(ProviderBootResult(&g_owner, 0) == 0);
    assert(ApiProviderGroup(&g_editor, 0, &group) && group.generation == gen && group.revision == 1);
    assert(group.target_kind == HF_KIND_ENTITY && group.target == UINT64_C(0x12345678DEADBEEF));
    assert(!strcmp(group.target_section, "beam"));
    HfProviderGroup old_group;
    memset(&old_group, 0xa5, sizeof old_group);
    old_group.size = offsetof(HfProviderGroup, target_kind);
    assert(ApiProviderGroup(&g_editor, 0, &old_group));
    assert(old_group.generation == gen && old_group.target == UINT64_C(0xa5a5a5a5a5a5a5a5));
    assert(!Register("bad-target"));
    uint64_t legacy = Register("legacy");
    assert(legacy > gen);
    assert(ProviderBootResult(&g_owner, 0) == 0);
    assert(ApiProviderGroup(&g_editor, 1, &group) && group.generation == legacy && !group.target_kind);
    assert(!ApiProviderGroup(&g_other, 0, &group));
    uint64_t second = Register("backpack");
    ProviderActivate(&g_owner);
    assert(second > gen && ApiProviderGroup(&g_editor, 2, &group));
    HfProviderField field = { .size = sizeof field };
    assert(ApiProviderField(&g_editor, gen, 1, 0, &field) && !strcmp(field.title, "Power"));

    Poll(Submit(gen, 1, 2), HF_PROVIDER_REFUSED); /* both edits rejected; callback never runs */
    ProviderTick();
    assert(!g_calls && ApiProviderField(&g_editor, gen, 1, 0, &field) && field.configured.flags == HF_PROVIDER_AUTO);
    Poll(Submit(gen, 9, 1), HF_PROVIDER_STALE);
    uint64_t ticket = Submit(gen, 1, 1);
    Poll(ticket, HF_PROVIDER_QUEUED);
    g_accept = 0;
    ProviderTick();
    Poll(ticket, HF_PROVIDER_REFUSED);
    assert(g_calls == 1 && ApiProviderField(&g_editor, gen, 1, 1, &field) && !field.configured.data.u64);
    g_accept = 1;
    ticket = Submit(gen, 1, 1);
    ProviderTick();
    HfProviderReceipt ok = Poll(ticket, HF_PROVIDER_COMMITTED);
    assert(ok.revision == 2 && ok.effect == HF_PROVIDER_EFFECT_NEXT_USE && ok.persistence == HF_PROVIDER_PERSIST_FAILED);
    assert(!ApiProviderField(&g_editor, gen, 1, 0, &field));
    assert(ApiProviderField(&g_editor, gen, 2, 0, &field) && field.configured.data.u64 == UINT64_MAX - 1);
    HfProviderEdit observed = {.key = "power", .value = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 42}}};
    assert(!ApiProviderReport(&g_editor, gen, 2, 1, &observed));
    assert(!ApiProviderReport(&g_owner, gen, 1, 1, &observed));
    assert(ApiProviderReport(&g_owner, gen, 2, 1, &observed));
    assert(ApiProviderField(&g_editor, gen, 2, 0, &field) && field.effective.data.u64 == 42);

    ticket = Submit(gen, 2, 0);
    uint64_t other = Submit(second, 1, 1);
    g_wait = 1; g_entered = 0;
    pthread_t tick, retire;
    assert(!pthread_create(&tick, NULL, Tick, NULL));
    pthread_mutex_lock(&g_testLock);
    while (!g_entered) pthread_cond_wait(&g_testCondition, &g_testLock);
    pthread_mutex_unlock(&g_testLock);
    Poll(ticket, HF_PROVIDER_RUNNING);
    assert(!pthread_create(&retire, NULL, Retire, NULL));
    HfProviderReceipt retired = { .size = sizeof retired };
    do { assert(ApiProviderPoll(&g_editor, other, &retired)); sched_yield(); }
    while (retired.status == HF_PROVIDER_QUEUED);
    assert(retired.status == HF_PROVIDER_STALE);
    assert(!atomic_load(&g_retired));
    pthread_mutex_lock(&g_testLock); g_wait = 0; pthread_cond_broadcast(&g_testCondition); pthread_mutex_unlock(&g_testLock);
    assert(!pthread_join(tick, NULL) && !pthread_join(retire, NULL));
    Poll(ticket, HF_PROVIDER_STALE);
    assert(atomic_load(&g_retired) && !ApiProviderGroup(&g_editor, 0, &group));
    assert(Register("profile") > second);
    EnumCases();
    EnumLegacyGuard();
    puts("provider: scope, revision, exact u64, receipts, teardown, and bounded enum ownership passed");
}
