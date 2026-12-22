/* Content records and Armory presentation. Included by hellforge_mod.h. */
#ifndef HELLFORGE_ARMORY_H
#define HELLFORGE_ARMORY_H

/* Content mods added (SDK 7, content), for tools: the in-game editor gives each stratagem and arsenal weapon a page.
 * Strings live as long as the session. */
typedef struct HfContent
{
    uint32_t size;          /* sizeof(HfContent): set by the caller */
    /* HF_KIND_STRATAGEM, HF_KIND_ENTITY, HF_KIND_PROJECTILE, HF_KIND_DAMAGE, (HellForge 2026-10-31) HF_KIND_ITEM: an
     * arsenal weapon of add_weapon, once it is registered, or (SDK 17) HF_KIND_EXPLOSION, HF_KIND_WEAPON_BEAM or
     * HF_KIND_ARC, or (SDK 21) HF_KIND_BOOSTER (its Booster value), once they are installed, or (HellForge 2026-11-20)
     * HF_KIND_WEAPON_PATTERN: a weapon pattern of add_pattern, id its paint item, base the paint it copies, title its
     * name_text */
    uint32_t kind;
    uint64_t id;            /* its stratagem type, entity resource, projectile type, damage id or loadout id */
    uint64_t base;          /* the vanilla one of its kind it copies */
    uint64_t link;          /* a projectile, explosion, beam or arc: the damage it deals (0: its base's) */
    const char* mod;        /* the id of the mod that added it, and that mod's folder (UTF-8) */
    const char* folder;
    const char* name;       /* its identity */
    const char* title;      /* player-facing title when supplied; a projectile's title does not replace its name */
    const char* icon;       /* a stratagem's icon resource name, or NULL for its base's */
    uint64_t editor_like;   /* a stratagem: the stratagem whose editor page it takes */
    const HfEditorEntity* editor_entities; /* a stratagem: the entities its page shows, ending in {0} */
    const char* designation; /* an entity's or weapon's designation, or NULL for its base's */
    uint32_t category;       /* a stratagem's HF_CATEGORY_... (HfStratagem.category), or 0 for its base's */
    /* HellForge 2026-10-31, a weapon (HF_KIND_ITEM; older ones leave these 0): its entity resource and its base's */
    uint64_t entity;
    uint64_t base_entity;
    /* SDK 17, a weapon: the beam and arc it fires of a mod's (0: its base's) */
    uint32_t beam, arc;
    /* SDK 20, a weapon: the damage its spray deals of a mod's (0: its base's) */
    uint32_t spray_damage;
    /* HellForge 2026-11-20, a weapon pattern: its swatch (HfPattern.colours, linear RGB), or NULL */
    const float (*colours)[3]; uint32_t colour_count;
    /* A registered weapon's Armory group (HF_CONTENT_ARMORY_...); 0 if not reported. */
    uint64_t armory_group;
} HfContent;

#define HF_CONTENT_ARMORY_MODDED UINT64_C(1)
#define HF_CONTENT_ARMORY_BACKPORT UINT64_C(2)

#define HF_ARMORY_SLOT_PRIMARY 1u
#define HF_ARMORY_SLOT_SECONDARY 2u
#define HF_ARMORY_SLOT_THROWABLE 3u
#define HF_ARMORY_VIEW_ALL 0u
#define HF_ARMORY_VIEW_VANILLA 1u
#define HF_ARMORY_VIEW_MODDED 2u
#define HF_ARMORY_PROJECT_OK 0u
#define HF_ARMORY_PROJECT_INVALID 1u
#define HF_ARMORY_PROJECT_UNRESOLVED 2u
#define HF_ARMORY_PROJECT_NO_ROOM 3u
#define HF_ARMORY_MAX_ROWS 256u
#define HF_ARMORY_MAX_COPIES (HF_ARMORY_MAX_ROWS * 3u)

typedef struct HfArmoryListRow {
    uint64_t entity;
    uint32_t loadout_id;
    uint32_t slot;          /* HF_ARMORY_SLOT_..., not a game slot number */
    uint32_t stock;         /* 1 only when the list provider confirms this exact row is stock */
} HfArmoryListRow;

typedef struct HfArmoryProjection {
    uint32_t size;          /* sizeof(HfArmoryProjection) */
    uint32_t slot;          /* one HF_ARMORY_SLOT_... */
    uint32_t view;          /* HF_ARMORY_VIEW_... */
    uint32_t row_count;
    const HfArmoryListRow* rows;
    const HfContent* copies; /* admitted weapon records from content(), not inferred from the list */
    uint32_t copy_count;
} HfArmoryProjection;

#endif
