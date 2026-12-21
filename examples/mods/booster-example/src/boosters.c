#include "hellforge_mod.h"
#include "hellforge_content.h"

/* Two boosters (SDK 21). Field Surgeon has no effect of the game's: this code is its effect. Quartermaster Drill takes
 * its base's effect, with its own name and icon. A booster is the squad's: when one player brings Field Surgeon, every
 * player's game runs the check below for its own Helldiver. */

static uint32_t g_surgeon;      /* Field Surgeon's Booster value */
static uint32_t g_helldiver;    /* this machine's Helldiver, once it is on the ground */
static float g_sinceMend;

static void Spawned(HfMod* mod, const HfPlayerEvent* player, void* user)
{
    if (player->local) g_helldiver = player->entity;
}

static void Down(HfMod* mod, const HfPlayerEvent* player, void* user)
{
    if (player->local) g_helldiver = 0;
}

static void MissionEnded(HfMod* mod, const HfStateEvent* state, void* user) { g_helldiver = 0; }

/* Every 20 seconds while the mission has Field Surgeon: the first injured limb is mended. */
static void Tick(HfMod* mod, float dt, void* user)
{
    const HfApi* hf = HF_API(mod);
    if (g_helldiver == 0 || (g_sinceMend += dt) < 20.0f) return;
    g_sinceMend = 0.0f;
    if (!hf->booster_active(mod, g_surgeon)) return;
    for (uint32_t limb = HF_LIMB_HEAD; limb <= HF_LIMB_RIGHT_LEG; limb++)
    {
        HfLimbState state;
        if (hf->limb_state(mod, g_helldiver, limb, &state) != HF_ACT_DONE) return;
        if (state.injured) { hf->heal_limb(mod, limb); return; }
    }
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* hf, HfMod* mod)
{
    if (hf->version < 21 || hf->size < offsetof(HfApi, booster_active) + sizeof hf->booster_active) return 1;

    HfBooster surgeon = {sizeof surgeon};
    surgeon.base = HF_BOOSTER_VITALITY_ENHANCEMENT;
    surgeon.name = "field_surgeon";
    surgeon.title = "Field Surgeon";
    surgeon.description = "Every 20 seconds, one injured limb of each Helldiver is mended.";
    surgeon.icon = 0xE91AC7A0F72AC1FDull; /* the B-1 Supply Pack's sprite (mappings/hud-icons.json) */
    g_surgeon = hf->add_booster(mod, &surgeon);

    HfBooster drill = {sizeof drill};
    drill.base = HF_BOOSTER_HELLPOD_SPACE_OPTIMIZATION;
    drill.name = "quartermaster_drill";
    drill.title = "Quartermaster Drill";
    drill.icon = 0x89FB769B9CF03E58ull; /* the Resupply stratagem's sprite */
    drill.flags = HF_BOOSTER_BASE_EFFECT;
    if (g_surgeon == 0 || hf->add_booster(mod, &drill) == 0) return 1;

    hf_on_player_spawn(mod, Spawned, NULL, 0);
    hf_on_player_down(mod, Down, NULL, 0);
    hf_on_mission_end(mod, MissionEnded, NULL, 0);
    return hf_on_game_thread(mod, Tick, NULL);
}
