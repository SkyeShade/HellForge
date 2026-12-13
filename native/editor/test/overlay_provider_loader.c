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
static HfMod g_owner = {&g_api, "overlay.author", 1, 0, 0, 0};
static HfMod* g_callingMod;
static int g_modsSettingUp, g_tickState = 1;
static int ModGone(const HfMod* mod) { return mod && mod->removing; }
#include "../../mod-loader/provider.c"

static unsigned g_calls, g_bad, g_enabled;

static int Apply(HfMod* mod, const HfProviderBatch* batch, HfProviderResult* result, void* user)
{
    ++g_calls;
    if (mod != &g_owner || user != &g_enabled || batch->count != 1 ||
        strcmp(batch->edits[0].key, "enabled") || batch->edits[0].value.type != HF_PROVIDER_BOOL ||
        batch->edits[0].value.flags != HF_PROVIDER_PRESENT)
    { ++g_bad; return 0; }
    g_enabled = (unsigned)batch->edits[0].value.data.u64;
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
    const HfProviderField field = {
        .size = sizeof field, .type = HF_PROVIDER_BOOL, .flags = HF_PROVIDER_EDITABLE,
        .key = "enabled", .title = "Custom test toggle",
        .configured = {HF_PROVIDER_BOOL, HF_PROVIDER_PRESENT, {.u64 = 0}}
    };
    const HfProviderLayoutMember members[] = {{sizeof members[0], HF_PROVIDER_LAYOUT_FIELD, "enabled"}};
    const HfProviderLayoutDef layout = {sizeof layout, 1, 0, 0, members};
    const HfProviderDef def = {
        .size = sizeof def, .field_count = 1, .key = "tuning", .title = "Provider overlay probe",
        .fields = &field, .apply = Apply, .user = &g_enabled, .target_kind = HF_PROVIDER_TARGET_EDITOR_PAGE,
        .layout = &layout, .target_category = "primary", .target_page = HF_OVERLAY_PROVIDER_PAGE
    };
    g_callingMod = &g_owner;
    g_modsSettingUp = 1;
    const uint64_t generation = g_api.provider_register(&g_owner, &def);
    g_callingMod = NULL;
    g_modsSettingUp = 0;
    if (ProviderBootResult(&g_owner, generation ? 0 : 1) != 0) return NULL;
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
