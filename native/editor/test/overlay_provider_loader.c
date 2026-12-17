/* Standalone test DLL only. The production editor attests the same exports and pointer as in a game session. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define HF_MOD_LOADER
#include "hellforge_mod.h"
#include "overlay_provider_probe.h"

#define EDITOR_ID "hellforge.editor"
struct HfMod { const HfApi* api; char id[80]; int loaded, staging, removed, removing; };
static HfApi g_api;
static HfMod g_editor = {&g_api, EDITOR_ID, 1, 0, 0, 0};
static HfMod g_owner = {&g_api, HF_OVERLAY_PROVIDER_OWNER, 1, 0, 0, 0};
static HfMod* g_callingMod;
static int g_modsSettingUp, g_tickState = 1;
static int ModGone(const HfMod* mod) { return mod && mod->removing; }
#include "../../mod-loader/provider.c"

static unsigned g_calls, g_bad, g_enabled, g_amount_calls, g_amount_flags;
static uint64_t g_amount;
static unsigned g_wide_calls, g_wide_enabled;

static int Apply(HfMod* mod, const HfProviderBatch* batch, HfProviderResult* result, void* user)
{
    if (mod != &g_owner || user != &g_enabled || batch->count != 1)
    { ++g_bad; return 0; }
    const HfProviderEdit* edit = &batch->edits[0];
    if (!strcmp(edit->key, "enabled") && edit->value.type == HF_PROVIDER_BOOL && edit->value.flags == HF_PROVIDER_PRESENT)
    {
        ++g_calls;
        g_enabled = (unsigned)edit->value.data.u64;
    }
    else if (!strcmp(edit->key, "amount") && edit->value.type == HF_PROVIDER_U64)
    {
        ++g_amount_calls;
        g_amount_flags = edit->value.flags;
        g_amount = edit->value.data.u64;
    }
    else if (!strcmp(edit->key, "wide_enabled") && edit->value.type == HF_PROVIDER_BOOL &&
        edit->value.flags == HF_PROVIDER_PRESENT)
    {
        ++g_wide_calls;
        g_wide_enabled = (unsigned)edit->value.data.u64;
    }
    else { ++g_bad; return 0; }
    result->effect = HF_PROVIDER_EFFECT_NOW;
    return 1;
}

HF_MOD_EXPORT const HfApi* hf_overlay_provider_start(const HfApi* host, HfMod** editor)
{
    if (!host || !editor || host->size != sizeof g_api) return NULL;
    g_api = *host;
    g_api.provider_register = ApiProviderRegister;
    g_api.provider_group = ApiProviderGroup;
    g_api.provider_field = ApiProviderField;
    g_api.provider_submit = ApiProviderSubmit;
    g_api.provider_poll = ApiProviderPoll;
    g_api.provider_report = ApiProviderReport;
    g_api.provider_enum_choice = ApiProviderEnumChoice;
    const HfProviderField fields[] = {
        {
            .size = sizeof fields[0], .type = HF_PROVIDER_BOOL, .flags = HF_PROVIDER_EDITABLE,
            .key = "enabled", .title = "Custom test toggle",
            .default_value = {HF_PROVIDER_BOOL, HF_PROVIDER_PRESENT, {.u64 = 0}},
            .configured = {HF_PROVIDER_BOOL, HF_PROVIDER_PRESENT, {.u64 = 0}}
        },
        {
            .size = sizeof fields[0], .type = HF_PROVIDER_U64,
            .flags = HF_PROVIDER_EDITABLE | HF_PROVIDER_ALLOW_AUTO | HF_PROVIDER_BOUNDED,
            .key = "amount", .title = "Custom test amount",
            .minimum = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 0}},
            .maximum = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 9007199254740993ULL}},
            .default_value = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 1500}},
            .configured = {HF_PROVIDER_U64, HF_PROVIDER_AUTO, {0}},
            .effective = {HF_PROVIDER_U64, HF_PROVIDER_PRESENT, {.u64 = 1500}}
        }
    };
    const HfProviderLayoutMember members[] = {
        {sizeof members[0], HF_PROVIDER_LAYOUT_FIELD, "enabled"},
        {sizeof members[0], HF_PROVIDER_LAYOUT_FIELD, "amount"}
    };
    const HfProviderLayoutDef layout = {sizeof layout, 2, 0, 0, members};
    const HfProviderDef def = {
        .size = sizeof def, .field_count = 2, .key = "tuning", .title = "Provider overlay probe",
        .fields = fields, .apply = Apply, .user = &g_enabled, .target_kind = HF_PROVIDER_TARGET_EDITOR_PAGE,
        .layout = &layout, .target_category = "primary", .target_page = HF_OVERLAY_PROVIDER_PAGE
    };
    const HfProviderField wide = {
        .size = sizeof wide, .type = HF_PROVIDER_BOOL, .flags = HF_PROVIDER_EDITABLE,
        .key = "wide_enabled", .title = "Mod-wide test toggle",
        .configured = {HF_PROVIDER_BOOL, HF_PROVIDER_PRESENT, {.u64 = 0}}
    };
    const HfProviderDef untargeted = {
        .size = sizeof untargeted, .field_count = 1, .key = "general", .title = "Global test settings",
        .fields = &wide, .apply = Apply, .user = &g_enabled
    };
    g_callingMod = &g_owner;
    g_modsSettingUp = 1;
    const uint64_t generation = g_api.provider_register(&g_owner, &def);
    const uint64_t wide_generation = g_api.provider_register(&g_owner, &untargeted);
    g_callingMod = NULL;
    g_modsSettingUp = 0;
    if (ProviderBootResult(&g_owner, generation && wide_generation ? 0 : 1) != 0) return NULL;
    *editor = &g_editor;
    return &g_api;
}

HF_MOD_EXPORT void hf_overlay_provider_tick(void) { ProviderTick(); }
HF_MOD_EXPORT void hf_overlay_provider_retire(void) { ProviderRetire(&g_owner); }

HF_MOD_EXPORT void hf_overlay_provider_read(unsigned* calls, unsigned* bad, unsigned* enabled)
{
    *calls = g_calls;
    *bad = g_bad;
    *enabled = g_enabled;
}

HF_MOD_EXPORT void hf_overlay_provider_read_amount(unsigned* calls, unsigned* flags, uint64_t* amount)
{
    *calls = g_amount_calls;
    *flags = g_amount_flags;
    *amount = g_amount;
}

HF_MOD_EXPORT void hf_overlay_provider_read_wide(unsigned* calls, unsigned* enabled)
{
    *calls = g_wide_calls;
    *enabled = g_wide_enabled;
}
