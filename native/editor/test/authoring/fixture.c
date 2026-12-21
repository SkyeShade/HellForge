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

#ifndef HF_PROVIDER_TARGET_EDITOR_CATEGORY
#define HF_PROVIDER_TARGET_EDITOR_CATEGORY 0x10001u /* New wire kind, also exercised against an unchanged loader. */
#endif

uint64_t FixtureRegisterCategory(const char* category, const char* page, unsigned second, unsigned invalid)
{
    HfProviderField fields[] = {
        {.size = sizeof fields[0], .type = second ? HF_PROVIDER_BOOL : HF_PROVIDER_U64, .flags = HF_PROVIDER_EDITABLE,
         .title = "Author setting", .configured = {second ? HF_PROVIDER_BOOL : HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = second ? 0 : 42}}},
        {.size = sizeof fields[0], .type = HF_PROVIDER_F64, .flags = HF_PROVIDER_EDITABLE, .key = "opacity", .title = "Opacity"}
    };
    strcpy(fields[0].key, second ? "active" : "limit");
    HfProviderLayoutMember members[] = {
        {sizeof members[0], HF_PROVIDER_LAYOUT_FIELD, "opacity"},
        {sizeof members[0], HF_PROVIDER_LAYOUT_FIELD, ""},
        {sizeof members[0], HF_PROVIDER_LAYOUT_NATIVE, "damage.standard"}
    };
    strcpy(members[1].key, fields[0].key);
    HfProviderLayoutDef layout = {sizeof layout, 2, -10, 0, members};
    HfProviderDef def = {.size = sizeof def, .field_count = 2, .title = "Controls", .key = "item_top",
        .target_kind = HF_PROVIDER_TARGET_EDITOR_CATEGORY, .apply = DemoApply, .user = (void*)(uintptr_t)second,
        .fields = fields, .layout = second ? NULL : &layout};
    snprintf(def.target_category, sizeof def.target_category, "%s", category);
    snprintf(def.target_page, sizeof def.target_page, "%s", page);
#ifdef HF_PROVIDER_CATEGORY_POSITION_V1
    def.category_position = HF_PROVIDER_CATEGORY_LAST;
    if (invalid == 11) def.size = offsetof(HfProviderDef, category_position);
    if (invalid == 12) def.category_reserved = 1;
#endif
    if (invalid == 1) def.target = 8;
    if (invalid == 2) def.size = offsetof(HfProviderDef, target_page);
    if (invalid == 3) def.target_page[0] = 0;
    if (invalid == 4) strcpy(def.target_section, "handling");
    if (invalid == 5) layout.count = 3;
    if (invalid == 6) layout.count = 1;
    if (invalid == 7) members[1] = members[0];
    if (invalid == 8) def.target_reserved = 1;
    if (invalid == 10) def.size = offsetof(HfProviderDef, target_kind) + sizeof def.target_kind;
    if (invalid == 9) /* A different, valid route for the first-F8 null marker regression. */
    {
        def.target_kind = 0;
        def.target_category[0] = def.target_page[0] = 0;
        def.layout = NULL;
        strcpy(def.key, "untargeted_control");
    }
    HfMod* mod = second ? &g_other : &g_owner;
    g_callingMod = mod; g_modsSettingUp = 1;
    uint64_t generation = ApiProviderRegister(mod, &def);
    g_callingMod = NULL; g_modsSettingUp = 0;
    if (generation) ProviderActivate(mod);
    return generation;
}

void FixtureUnloadForeign(void) { ProviderRetire(&g_other); }

static unsigned placedCalls[8], placedValue[8];
static int placedRefuse = -1;
void FixtureRefusePlaced(int slot) { placedRefuse = slot; }
static int placedSaveFailure = -1;
void FixtureFailPlacedSave(int slot) { placedSaveFailure = slot; }

static int PlacedApply(HfMod* mod, const HfProviderBatch* batch, HfProviderResult* result, void* user)
{
    unsigned slot = (unsigned)(uintptr_t)user;
    assert((mod == &g_owner || mod == &g_other) && slot < 8 && batch->count == 1);
    assert(!strcmp(batch->edits[0].key, "limit") && batch->edits[0].value.type == HF_PROVIDER_U64);
    placedCalls[slot]++;
    placedValue[slot] = (unsigned)batch->edits[0].value.data.u64;
    if ((int)slot == placedRefuse) { strcpy(result->reason, "Rejected by fixture"); return 0; }
    if ((int)slot == placedSaveFailure) result->persistence = HF_PROVIDER_PERSIST_FAILED;
    result->effect = HF_PROVIDER_EFFECT_NOW;
    return 1;
}

uint64_t FixtureRegisterPlaced(const char* nav, const char* page, const char* key,
    unsigned owner, unsigned slot, unsigned position, const char* anchor)
{
    const HfProviderField field = {.size = sizeof field, .type = HF_PROVIDER_U64, .flags = HF_PROVIDER_EDITABLE,
        .key = "limit", .title = "Placement limit", .configured = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 42}},
        .default_value = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 42}}};
    const HfProviderLayoutMember member = {sizeof member, HF_PROVIDER_LAYOUT_FIELD, "limit"};
    const HfProviderLayoutDef order = {sizeof order, 1, 0, 0, &member};
    HfProviderDef def = {.size = sizeof def, .field_count = 1, .title = "Author Controls",
        .target_kind = HF_PROVIDER_TARGET_EDITOR_CATEGORY, .apply = PlacedApply, .fields = &field,
        .user = (void*)(uintptr_t)slot, .layout = &order};
#ifdef HF_PROVIDER_CATEGORY_POSITION_V1
    def.category_position = position;
#else
    (void)position; /* The held prototype has no position member. */
#endif
    snprintf(def.key, sizeof def.key, "%s", key);
    snprintf(def.target_category, sizeof def.target_category, "%s", nav);
    snprintf(def.target_page, sizeof def.target_page, "%s", page);
    snprintf(def.target_section, sizeof def.target_section, "%s", anchor);
    HfMod* mod = owner ? &g_other : &g_owner;
    g_callingMod = mod; g_modsSettingUp = 1;
    uint64_t generation = ApiProviderRegister(mod, &def);
    g_callingMod = NULL; g_modsSettingUp = 0;
    if (generation) ProviderActivate(mod);
    return generation;
}

uint64_t FixtureRegisterLegacyRestore(int visible, int other)
{
    const HfProviderField field = {.size = sizeof field, .type = HF_PROVIDER_U64, .flags = HF_PROVIDER_EDITABLE,
        .key = "limit", .title = "Legacy limit", .configured = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 70}},
        .default_value = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 42}}};
    HfProviderDef def = {.size = sizeof def, .field_count = 1, .title = "Legacy Controls",
        .target_kind = HF_KIND_ENTITY, .target = 8, .apply = PlacedApply, .fields = &field,
        .user = (void*)(uintptr_t)(other ? 2 : visible ? 0 : 1)};
    strcpy(def.key, visible ? "legacy_reset" : "unplaced_reset");
    strcpy(def.target_section, visible ? "handling" : "nonexistent");
    HfMod* mod = other ? &g_other : &g_owner;
    g_callingMod = mod; g_modsSettingUp = 1;
    uint64_t generation = ApiProviderRegister(mod, &def);
    g_callingMod = NULL; g_modsSettingUp = 0;
    if (generation) ProviderActivate(mod);
    return generation;
}

uint64_t FixtureRegisterLegacyReset(int visible)
{
    return FixtureRegisterLegacyRestore(visible, 0);
}

unsigned FixturePlacedCalls(unsigned slot) { return placedCalls[slot]; }
unsigned FixturePlacedValue(unsigned slot) { return placedValue[slot]; }

static unsigned resetFlags[2], resetValues[2], resetCalls[2];

static int EnumResetApply(HfMod* mod, const HfProviderBatch* batch, HfProviderResult* result, void* user)
{
    unsigned slot = (unsigned)(uintptr_t)user;
    assert(mod == &g_owner && slot < 2 && batch->count == 1);
    assert(!strcmp(batch->edits[0].key, "mode") && batch->edits[0].value.type == HF_PROVIDER_ENUM);
    resetFlags[slot] = batch->edits[0].value.flags;
    resetValues[slot] = (unsigned)batch->edits[0].value.data.u64;
    ++resetCalls[slot];
    result->effect = HF_PROVIDER_EFFECT_NOW;
    return 1;
}

uint64_t FixtureRegisterResetEnum(const char* nav, const char* page, unsigned automatic)
{
    const HfProviderChoice choices[] = {
        {sizeof(HfProviderChoice), 0, 0, "Author choice"},
        {sizeof(HfProviderChoice), 0, 9, "Other choice"}
    };
    const HfProviderEnumDef choicesDef = {sizeof choicesDef, 2, "mode", choices};
    const HfProviderField field = {.size = sizeof field, .type = HF_PROVIDER_ENUM,
        .flags = HF_PROVIDER_EDITABLE | (automatic ? HF_PROVIDER_ALLOW_AUTO : 0), .key = "mode", .title = "Mode",
        .default_value = {HF_PROVIDER_ENUM, HF_PROVIDER_PRESENT, {.u64 = 0}},
        .configured = {HF_PROVIDER_ENUM, HF_PROVIDER_PRESENT, {.u64 = 9}}};
    HfProviderDef def = {.size = sizeof def, .field_count = 1, .title = "Defaults", .fields = &field,
        .apply = EnumResetApply, .user = (void*)(uintptr_t)automatic, .enum_count = 1, .enums = &choicesDef,
        .target_kind = HF_PROVIDER_TARGET_EDITOR_CATEGORY, .category_position = HF_PROVIDER_CATEGORY_FIRST};
    snprintf(def.key, sizeof def.key, "%s", automatic ? "enum_auto" : "enum_concrete");
    snprintf(def.target_category, sizeof def.target_category, "%s", nav);
    snprintf(def.target_page, sizeof def.target_page, "%s", page);
    g_callingMod = &g_owner; g_modsSettingUp = 1;
    uint64_t generation = ApiProviderRegister(&g_owner, &def);
    g_callingMod = NULL; g_modsSettingUp = 0;
    if (generation) ProviderActivate(&g_owner);
    return generation;
}

unsigned FixtureResetFlags(unsigned slot) { return resetFlags[slot]; }
unsigned FixtureResetValue(unsigned slot) { return resetValues[slot]; }
unsigned FixtureResetCalls(unsigned slot) { return resetCalls[slot]; }
