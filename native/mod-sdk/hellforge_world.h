/* HellForge mod SDK 21: effects on entities (play_effect, stop_effect), entities near a point (find_entities) and the
 * weapon the armory shows (armory_weapon); docs/modding/world.md. It also holds the spawn director's enemy constants
 * (SDK 17, add_enemy) and the beam and arc types (SDK 17, add_beam and add_arc). Included by hellforge_mod.h. */
#pragma once
#include <stdint.h>

/* A new beam type (SDK 17, add_beam): a copy of a vanilla BeamSettings row under a type of its own, with its own damage,
 * radius and length; set the rest through beam_row. HfWeapon.beam fires it. Zero-initialize it and set `size`. */
typedef struct HfBeam
{
    uint32_t size;      /* sizeof(HfBeam) */
    uint32_t base;      /* the vanilla beam type it copies (1 .. 30; HF_WEAPON_BEAM_...) */
    const char* name;   /* names it in the logs; unique, prefixed with your name and mod */
    uint32_t damage;    /* the damage id it deals (vanilla, or one add_damage returned; 0: the base's) */
    float radius;       /* metres; 0 keeps the base's */
    float length;
} HfBeam;

/* A new arc type (SDK 17, add_arc): a copy of a vanilla ArcSettings row under a type of its own, with its own damage; set
 * the rest through arc_row. HfWeapon.arc and HfExplosion.arc use it. Zero-initialize it and set `size`. */
typedef struct HfArc
{
    uint32_t size;      /* sizeof(HfArc) */
    uint32_t base;      /* the vanilla arc type it copies (1 .. 16; HF_ARC_...) */
    const char* name;   /* names it in the logs; unique, prefixed with your name and mod */
    uint32_t damage;    /* the damage id it deals (vanilla, or one add_damage returned; 0: the base's) */
} HfArc;

/* The faction rosters of the enemy spawn director, for HfEnemy and HfEnemySwap (SDK 17). */
#define HF_ENEMY_TERMINIDS 1u
#define HF_ENEMY_AUTOMATONS 2u
#define HF_ENEMY_ILLUMINATE 4u

#define HF_ENEMY_LEVELS 10
/* HfEnemy flags */
#define HF_ENEMY_ALWAYS_LOADED 1u /* a mission loads its packages though no squad names its group (it spawns by other means) */

/* HfEffect.flags */
#define HF_EFFECT_SHARED 0x1u /* every machine of the lobby plays it too, on its own copy of the entity */

/* stop_effect's how */
#define HF_EFFECT_STOP 0u    /* it stops spawning particles; those already out live their life */
#define HF_EFFECT_DESTROY 1u /* it is gone at once */

/* A particle effect (play_effect): attached to an entity's unit, or placed in the world. Zero-initialize it and set
 * `size`. The particles must be loaded: from a package the mod loads (load_package, its data's session package) or one
 * the entity's own packages hold. */
typedef struct HfEffect
{
    uint32_t size;      /* sizeof(HfEffect) */
    uint32_t flags;     /* HF_EFFECT_... */
    uint64_t particles; /* the particles resource: resource_hash of its name ("content/fx/.../steam_vent") */
    /* The entity it follows (its unit carries it, and it goes when the unit goes), or 0: it stays at `position`. */
    uint32_t entity;
    uint32_t reserved;
    const char* node;   /* the unit's node it hangs from ("" or NULL: the root) */
    /* With an entity: its offset from the node, in the node's own axes (metres). Without: where it plays in the world. */
    float position[3];
} HfEffect;

/* find_entities' question. Zero-initialize it and set `size`, `centre` and `radius`. */
typedef struct HfEntityQuery
{
    uint32_t size;       /* sizeof(HfEntityQuery) */
    uint32_t sides;      /* HF_FIND_... sides seen from the Helldivers; 0: HF_FIND_HOSTILE */
    float centre[3];
    float radius;        /* metres, above 0 */
    uint64_t resource;   /* only entities of this type (HF_ENTITY_..., or the entity a mod added); 0: any */
    uint32_t faction;    /* only entities whose faction mask shares a bit with this one; 0: any */
    uint32_t flags;      /* HF_FIND_NO_DOWNED */
} HfEntityQuery;

/* HfEntityQuery.sides: an entity with a faction mask is friendly when it holds the Helldivers' bit (bit 0), else
 * hostile; one with none is hostile when its type is an enemy type, else neutral. */
#define HF_FIND_HOSTILE 0x1u
#define HF_FIND_FRIENDLY 0x2u
#define HF_FIND_NEUTRAL 0x4u
#define HF_FIND_ANY 0x7u
/* HfEntityQuery.flags */
#define HF_FIND_NO_DOWNED 0x1u /* leave out the downed */

/* find_entities' answers, nearest first. */
typedef struct HfFoundEntity
{
    uint32_t entity;
    uint32_t unit;       /* its unit's handle */
    uint64_t resource;   /* its type (HF_ENTITY_..., or the entity a mod added) */
    float position[3];   /* its unit's root in the world */
    float distance;      /* from the centre asked about (metres) */
    int32_t health;      /* its health pool now */
    int32_t max_health;  /* -1 when it does not read */
    uint32_t faction;    /* its faction mask (bit 0 is the Helldivers' side); 0 when it has none */
    uint32_t flags;      /* HF_FOUND_... */
} HfFoundEntity;

/* HfFoundEntity.flags */
#define HF_FOUND_DOWNED 0x1u    /* downed, not dead */
#define HF_FOUND_AUTHORITY 0x2u /* this machine simulates it (is_authority) */
#define HF_FOUND_HOSTILE 0x4u   /* its side, as HfEntityQuery.sides sorts it: one of these three */
#define HF_FOUND_FRIENDLY 0x8u
#define HF_FOUND_NEUTRAL 0x10u

/* armory_weapon's menu: the menu state the game shows. */
#define HF_MENU_ARMORY 2u     /* the Armory: its weapon tabs' grids, with CUSTOMIZE and EQUIP */
#define HF_MENU_CUSTOMIZE 33u /* the armory's customize screen of one weapon */

/* add_menu_tab's bars (SDK 22). Each bar holds 8 labels; the Armory's one bar shows one of its four lists at a time. */
#define HF_MENU_TABS_ARMORY_CATEGORIES 0u /* the Armory's overview categories (5 vanilla labels): weapons first */
#define HF_MENU_TABS_ARMORY_WEAPONS 1u    /* the Armory's weapons page: PRIMARY, SECONDARY, THROWABLE */
#define HF_MENU_TABS_ARMORY_ARMOUR 2u     /* the Armory's second category's page (3 vanilla labels): helmet, armour, cape */
#define HF_MENU_TABS_ARMORY_COSMETICS 3u  /* the Armory's third category's page (6 vanilla labels) */
#define HF_MENU_TABS_LOADOUT 4u           /* the mission loadout screen (1 or 2 vanilla labels) */
#define HF_MENU_TABS_SPACE_STATION 5u     /* the Democracy Space Station (3 vanilla labels) */
#define HF_MENU_TABS_CUSTOMIZE 6u         /* the armory's customize screen of one weapon (2 vanilla labels) */
#define HF_MENU_TABS_INFO_TERMINAL 7u     /* the ship's Info Terminal (1 vanilla label) */
#define HF_MENU_TABS_ARMORY_SKINS 8u      /* SDK 23: the Armory's SKINS page, HellForge's own (no vanilla labels; older: refused) */
typedef void (*HfMenuTabCallback)(HfMod* mod, uint32_t tab, int selected, void* user);

/* A new ability (SDK 7, add_ability), moved here from hellforge_mod.h: a vanilla ability HellForge holds hold_seconds
 * before it runs, with sounds of its own (Wwise events heard near the entity; package holds their bank), under an id of
 * its own (2868 and up). An entity runs it where its data names an ability (HF_FIELD(Explosive, armed_ability),
 * HF_FIELD(AbilityWeapon, mode0_ability)). HF_ABILITY_HOLDS_LINKED_LAUNCH makes it a silo countdown for a copy of a
 * silo's targeting remote: firing it holds the linked missile's launch, then launches it at the laser's last mark, and
 * the missile follows the laser while it stays on. No base. Example: docs/modding/runtime.md "add_ability". */
#define HF_ABILITY_SILO_LAUNCH 2088u /* the MS-11 Solo Silo missile's armed ability: its flight, once launched */
#define HF_ABILITY_HOLDS_LINKED_LAUNCH 0x1u /* HfAbility.flags: a targeting remote's countdown before its missile launches */
typedef struct HfAbility
{
    uint32_t size;          /* sizeof(HfAbility) */
    uint32_t base;          /* the vanilla ability it runs after its hold (HF_ABILITY_...), or 0: done when the hold ends */
    float hold_seconds;     /* 0 .. 600 */
    uint32_t start_event;   /* posted when it is set off */
    uint32_t second_event;  /* posted every whole second of the hold after the first */
    uint32_t final_event;   /* posted when the hold ends and the base starts */
    uint64_t package;       /* the package holding the sounds' bank, loaded for the session (a catalogue package), or 0 */
    uint32_t flags;         /* HF_ABILITY_... flags (HellForge 2026-10-18; older mods leave it out) */
} HfAbility;
