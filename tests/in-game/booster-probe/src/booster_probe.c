/* Booster probe (in-game test only, never shipped; tests/in-game/boosters21.json): SDK 21's add_booster in the real game.
 * "Probe Medic" copies Vitality Enhancement with a title, description and icon of its own; "Probe Drill" copies Hellpod
 * Space Optimization with its effect. In the mission it logs what booster_active answers for both and their bases.
 * Picking a booster in the loadout is by hand: then the mission's line names it. "PROBE <check> ok" or "FAIL <why>". */
#include <string.h>
#include "hellforge_mod.h"
#include "hellforge_content.h"

static HfMod* g_mod;
static const HfApi* hf;
#define LOG(...) hf->log(g_mod, __VA_ARGS__)

static uint32_t g_medic, g_drill;

static void Loaded(HfMod* mod, HfEvent event, void* user)
{
    uint64_t medic = hf->find(HF_KIND_BOOSTER, "hellforge.booster-probe:medic");
    if (medic == g_medic) LOG("PROBE find ok");
    else LOG("PROBE find FAIL: %llu, not %u", (unsigned long long)medic, g_medic);
    int listed = 0;
    for (uint32_t i = 0; i < 4096; i++)
    {
        HfContent c = {sizeof c};
        if (!hf->content(mod, i, &c)) break;
        if (c.kind == HF_KIND_BOOSTER && (c.id == g_medic || c.id == g_drill)) listed++;
    }
    if (listed == 2) LOG("PROBE content ok");
    else LOG("PROBE content FAIL: %d of 2 listed (the table may not have moved yet)", listed);
}

static void MissionStarted(HfMod* mod, const HfStateEvent* state, void* user)
{
    LOG("PROBE mission booster_active: medic %d, drill %d, vitality %d, hellpod space %d", hf->booster_active(mod, g_medic),
        hf->booster_active(mod, g_drill), hf->booster_active(mod, HF_BOOSTER_VITALITY_ENHANCEMENT),
        hf->booster_active(mod, HF_BOOSTER_HELLPOD_SPACE_OPTIMIZATION));
    if (hf->booster_active(mod, g_drill) && !hf->booster_active(mod, HF_BOOSTER_HELLPOD_SPACE_OPTIMIZATION))
        LOG("PROBE base effect FAIL: the drill is active and its base is not");
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    hf = api;
    g_mod = mod;
    if (hf->version < 21 || hf->size < offsetof(HfApi, booster_active) + sizeof hf->booster_active) { LOG("PROBE sdk FAIL: %u", hf->version); return 0; }
    LOG("PROBE sdk ok");
    HfBooster medic = {sizeof medic};
    medic.base = HF_BOOSTER_VITALITY_ENHANCEMENT;
    medic.name = "medic";
    medic.title = "Probe Medic";
    medic.description = "A probe's booster: it does nothing of the game's.";
    medic.icon = 0xE91AC7A0F72AC1FDull; /* the B-1 Supply Pack's sprite */
    HfBooster drill = {sizeof drill};
    drill.base = HF_BOOSTER_HELLPOD_SPACE_OPTIMIZATION;
    drill.name = "drill";
    drill.title = "Probe Drill";
    drill.flags = HF_BOOSTER_BASE_EFFECT;
    g_medic = hf->add_booster(mod, &medic);
    g_drill = hf->add_booster(mod, &drill);
    if (g_medic >= 22 && g_drill == g_medic + 1) LOG("PROBE added ok");
    else LOG("PROBE added FAIL: %u and %u", g_medic, g_drill);
    HfBooster wrong = {sizeof wrong};
    wrong.name = "wrong";
    int refused = hf->add_booster(mod, &wrong) == 0;
    wrong.base = HF_BOOSTER_STUN_PODS; wrong.flags = 0x80;
    refused &= hf->add_booster(mod, &wrong) == 0;
    refused &= hf->add_booster(mod, &medic) == 0;
    if (refused) LOG("PROBE refusals ok");
    else LOG("PROBE refusals FAIL");
    hf_on_entities_ready(mod, Loaded, NULL);
    hf_on_mission_start(mod, MissionStarted, NULL, 0);
    return 0;
}
