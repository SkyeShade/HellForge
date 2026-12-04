/* Real loader provider queue with two independently registered synthetic mods. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-type"
#define main original_provider_test
#include "native/mod-loader/test/provider_test.c"
#undef main
#pragma GCC diagnostic pop

static unsigned intent[2], batches[2], receivedMask[2];
static int DemoApply(HfMod* mod, const HfProviderBatch* batch, HfProviderResult* result, void* user)
{
    unsigned which = (unsigned)(uintptr_t)user;
    assert(mod == (which ? &g_other : &g_owner));
    unsigned mask = 0;
    for (unsigned i = 0; i < batch->count; i++)
    {
        const HfProviderEdit* e = &batch->edits[i];
        if (!strcmp(e->key, which ? "active" : "limit"))
        {
            assert(e->value.type == (which ? HF_PROVIDER_BOOL : HF_PROVIDER_U64));
            intent[which] = (unsigned)e->value.data.u64;
            mask |= 1;
        }
        else
        {
            assert(!strcmp(e->key, "opacity") && e->value.type == HF_PROVIDER_F64 && e->value.data.f64 > 0.0);
            mask |= 2;
        }
    }
    receivedMask[which] = mask;
    batches[which]++;
    result->effect = HF_PROVIDER_EFFECT_NEXT_USE;
    return 1;
}

static uint64_t RegisterDemo(HfMod* mod, unsigned second, unsigned extension)
{
    const HfProviderField fields[] = {
        {.size = sizeof(HfProviderField), .type = second ? HF_PROVIDER_BOOL : HF_PROVIDER_U64, .flags = HF_PROVIDER_EDITABLE,
         .key = {0}, .title = "Authored value",
         .configured = {second ? HF_PROVIDER_BOOL : HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = second ? 0 : 500}}},
        {.size = sizeof(HfProviderField), .type = HF_PROVIDER_F64, .flags = HF_PROVIDER_EDITABLE,
         .key = "opacity", .title = "Opacity",
         .configured = {HF_PROVIDER_F64, HF_PROVIDER_PRESENT, {.f64 = .4}}}
    };
    HfProviderField writable[2];
    memcpy(writable, fields, sizeof writable);
    strcpy(writable[0].key, second ? "active" : "limit");
    HfProviderDef def = {.size = sizeof def, .field_count = 2, .title = "Demo group", .key = "tuning",
        .target_kind = HF_KIND_ENTITY, .target = 8, .target_section = "handling", .apply = DemoApply,
        .user = (void*)(uintptr_t)second, .fields = writable};
    HfProviderLayoutMember members[] = {
        {sizeof members[0], HF_PROVIDER_LAYOUT_FIELD, ""},
        {sizeof members[0], HF_PROVIDER_LAYOUT_NATIVE, "damage.standard"},
        {sizeof members[0], HF_PROVIDER_LAYOUT_FIELD, "opacity"}
    };
    strcpy(members[0].key, second ? "active" : "limit");
    if (second && extension == 1) strcpy(members[1].key, "absent.entry");
    HfProviderLayoutDef layout = {sizeof layout, 3, second ? 25 : -10, 0, members};
    if (extension)
    {
        def.layout = &layout;
        strcpy(def.title, second ? "Independent monitor" : "Author calibration");
    }
    g_callingMod = mod; g_modsSettingUp = 1;
    uint64_t generation = ApiProviderRegister(mod, &def);
    g_callingMod = NULL; g_modsSettingUp = 0;
    if (generation) ProviderActivate(mod);
    return generation;
}

static uint64_t RegisterPage(const char* category, const char* page, int kind, const char* section, unsigned variant)
{
    const HfProviderField field = {.size = sizeof field, .type = HF_PROVIDER_U64, .flags = HF_PROVIDER_EDITABLE,
        .key = "limit", .title = "Author limit", .configured = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 42}}};
    HfProviderDef def = {.size = sizeof def, .field_count = 1, .title = "Page-local tuning", .key = "page",
        .target_kind = kind, .apply = DemoApply, .fields = &field};
    if (kind == HF_PROVIDER_TARGET_EDITOR_PAGE)
    {
        snprintf(def.target_category, sizeof def.target_category, "%s", category);
        snprintf(def.target_page, sizeof def.target_page, "%s", page);
    }
    else def.target = 8;
    if (variant == 1) def.target = 8;
    if (variant == 2) def.size = offsetof(HfProviderDef, target_page);
    if (variant == 3) memset(def.target_page, 'x', sizeof def.target_page);
    const HfProviderLayoutMember members[] = {
        {sizeof members[0], HF_PROVIDER_LAYOUT_FIELD, "limit"},
        {sizeof members[0], HF_PROVIDER_LAYOUT_NATIVE, "damage.standard"},
        {sizeof members[0], HF_PROVIDER_LAYOUT_NATIVE, "damage.burst"}
    };
    const HfProviderLayoutDef layout = {sizeof layout, variant == 5 ? 3 : 2, 5, 0, members};
    if (section)
    {
        if (strlen(section) >= sizeof def.target_section) memset(def.target_section, 'x', sizeof def.target_section);
        else strcpy(def.target_section, section);
        def.layout = &layout;
    }
    g_callingMod = &g_owner; g_modsSettingUp = 1;
    uint64_t generation = ApiProviderRegister(&g_owner, &def);
    g_callingMod = NULL; g_modsSettingUp = 0;
    if (generation) ProviderActivate(&g_owner);
    return generation;
}

uint64_t FixtureRegisterPage(const char* category, const char* page, unsigned variant)
{
    return RegisterPage(category, page, HF_PROVIDER_TARGET_EDITOR_PAGE, variant == 4 ? "handling" : NULL, variant);
}

uint64_t FixtureRegisterSection(const char* category, const char* page, const char* section, int legacy)
{
    return RegisterPage(category, page, legacy ? HF_KIND_ENTITY : HF_PROVIDER_TARGET_EDITOR_PAGE, section, 5);
}

const HfApi* FixtureApi(void)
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
HfMod* FixtureEditor(void) { return &g_editor; }
int FixtureStart(void) { return RegisterDemo(&g_owner, 0, 0) && RegisterDemo(&g_other, 1, 0); }
int FixtureStartLayout(unsigned extension)
{
    return RegisterDemo(&g_owner, 0, extension) && RegisterDemo(&g_other, 1, extension);
}
const HfProviderLayoutApiV1* FixtureLayouts(void)
{
    g_api = *FixtureApi();
    return hellforge_provider_layout_api_v2();
}
void FixturePump(void) { ProviderTick(); }
void FixtureUnloadAuthor(void) { ProviderRetire(&g_owner); }
unsigned FixtureBatches(unsigned i) { return batches[i]; }
unsigned FixtureValue(unsigned i) { return intent[i]; }
unsigned FixtureMask(unsigned i) { return receivedMask[i]; }
