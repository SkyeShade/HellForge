/* Offline registry/queue test for a synthetic weapon identifier. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-type"
#define main hellforge_provider_test_main
#include "native/mod-loader/test/provider_test.c"
#undef main
#pragma GCC diagnostic pop

static HfProviderValue last;

static int ModeApply(HfMod* mod, const HfProviderBatch* batch, HfProviderResult* result, void* user)
{
    assert(mod == &g_owner && batch->count == 1 && !user);
    last = batch->edits[0].value;
    result->effect = HF_PROVIDER_EFFECT_NEXT_USE;
    assert(last.type == HF_PROVIDER_ENUM);
    return 1;
}

const HfApi* EnumFixtureApi(void)
{
    static HfApi api;
    api.size = sizeof api;
    api.provider_group = ApiProviderGroup;
    api.provider_field = ApiProviderField;
    api.provider_submit = ApiProviderSubmit;
    api.provider_poll = ApiProviderPoll;
    api.provider_enum_choice = ApiProviderEnumChoice;
    return &api;
}
HfMod* EnumFixtureEditor(void) { return &g_editor; }
uint64_t EnumFixtureWeapon(void) { return UINT64_C(0xF816A3A10A48B57E); }
int EnumFixtureStart(void)
{
    HfProviderField field = {.size = sizeof field, .type = HF_PROVIDER_ENUM, .flags = HF_PROVIDER_EDITABLE | HF_PROVIDER_ALLOW_AUTO,
        .key = "synthetic_mode", .title = "Synthetic mode", .configured = {HF_PROVIDER_ENUM, HF_PROVIDER_AUTO}};
    HfProviderChoice choices[] = {
        {.size = sizeof(HfProviderChoice), .value = 0, .title = "First choice"},
        {.size = sizeof(HfProviderChoice), .value = UINT64_MAX, .title = "Second choice"}
    };
    HfProviderEnumDef options = {.size = sizeof options, .choice_count = 2, .field = "synthetic_mode", .choices = choices};
    HfProviderDef def = {.size = sizeof def, .field_count = 1, .key = "synthetic_choices", .title = "Synthetic choices", .fields = &field, .apply = ModeApply,
        .target_kind = HF_KIND_ENTITY, .target = EnumFixtureWeapon(), .target_section = "heat",
        .enum_count = 1, .enums = &options};
    g_callingMod = &g_owner;
    g_modsSettingUp = 1;
    const uint64_t generation = ApiProviderRegister(&g_owner, &def);
    g_modsSettingUp = 0;
    g_callingMod = NULL;
    if (generation) ProviderActivate(&g_owner);
    return generation != 0;
}
void EnumFixtureTick(void) { ProviderTick(); }
void EnumFixtureRetire(void) { ProviderRetire(&g_owner); }
uint64_t EnumFixtureApplied(void) { return last.data.u64; }
unsigned EnumFixtureFlags(void) { return last.flags; }
