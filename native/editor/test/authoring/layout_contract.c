/* Test the actual optional loader export and immutable metadata copy. */
#define main base_provider_tests
#include "native/mod-loader/test/provider_test.c"
#undef main

_Static_assert(offsetof(HfApi, provider_register) == offsetof(HfApi, booster_active) + sizeof(((HfApi*)0)->booster_active),
    "The provider table must follow the stock SDK booster slots.");

int main(void)
{
    const HfProviderLayoutApiV1* layouts = hellforge_provider_layout_api_v2();
    assert(layouts != NULL && layouts->core == &g_api && layouts->size >= sizeof *layouts);
    const HfProviderField field = {.size = sizeof field, .type = HF_PROVIDER_F64, .flags = HF_PROVIDER_EDITABLE,
        .key = "ratio", .title = "Ratio"};
    HfProviderLayoutMember entries[] = {
        {sizeof entries[0], HF_PROVIDER_LAYOUT_NATIVE, "damage.standard"},
        {sizeof entries[0], HF_PROVIDER_LAYOUT_FIELD, "ratio"}};
    const HfProviderLayoutDef definition = {sizeof definition, 2, -8, 0, entries};
    HfProviderDef def = {.size = sizeof def, .field_count = 1, .fields = &field, .key = "first",
        .title = "First tuning", .target_kind = HF_KIND_ENTITY, .target = 8, .target_section = "projectile",
        .apply = Apply, .user = &g_calls, .layout = &definition};
    g_modsSettingUp = 1; g_callingMod = &g_owner;
    uint64_t gen = ApiProviderRegister(&g_owner, &def);
    assert(gen);
    strcpy(def.key, "repeated");
    entries[1] = entries[0];
    assert(!ApiProviderRegister(&g_owner, &def));
    strcpy(def.key, "old_layout");
    def.size = (uint32_t)offsetof(HfProviderDef, layout);
    uint64_t legacy = ApiProviderRegister(&g_owner, &def);
    assert(legacy);
    HfProviderDef copyTarget = { .size = sizeof copyTarget, .target_kind = HF_PROVIDER_TARGET_EDITOR_PAGE,
        .target_category = "projectiles", .target_page = "mod/projectile/example.mod/example.mod:round",
        .target_section = "projectile:projectile" };
    assert(ProviderTargetValid(&copyTarget));
    strcpy(copyTarget.target_section, "damage:damage");
    assert(ProviderTargetValid(&copyTarget));
    strcpy(copyTarget.target_section, "projectile|projectiles/14|c|projectile");
    assert(!ProviderTargetValid(&copyTarget));
    g_modsSettingUp = 0; g_callingMod = NULL;
    ProviderActivate(&g_owner);

    HfProviderLayoutView read = { .size = sizeof read };
    HfProviderLayoutMember output[2];
    assert(!layouts->get(&g_other, gen, 1, &read, output, 2));
    assert(!layouts->get(&g_editor, gen, 2, &read, output, 2));
    assert(!layouts->get(&g_editor, gen, 1, &read, output, 1));
    assert(!layouts->get(&g_editor, legacy, 1, &read, output, 2));
    assert(layouts->get(&g_editor, gen, 1, &read, output, 2));
    assert(read.count == 2 && read.order == -8 && read.generation == gen && read.revision == 1);
    assert(output[0].kind == HF_PROVIDER_LAYOUT_NATIVE && !strcmp(output[0].key, "damage.standard"));
    assert(output[1].kind == HF_PROVIDER_LAYOUT_FIELD && !strcmp(output[1].key, "ratio"));
    ProviderRetire(&g_owner);
    assert(!layouts->get(&g_editor, gen, 1, &read, output, 2));
    puts("Loader layout ABI: legacy definitions, owned copies, validation and retirement pass");
    return 0;
}
