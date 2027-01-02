/* The weapon registry (SDK 2, docs/modding/content.md "Weapons"): new arsenal weapons copied from existing ones, added
 * to the game's entity data in memory right after game.dll loads it (generated_entities.dl_bin, loader 0xFDB440; the
 * file is never changed, so the game's resource check passes). Included by hellforge_modloader.c.
 *
 * game.dll keeps pointers into the loaded data in its entity state ([game.dll + 0x346BF98]):
 *   +0xF12EA0  entity map: 4096 rows of {u64 entity, u16* components, u64 component count, u32 short id, u32 0},
 *              open addressing from entity % 4096 (lookup 0x4F2E70);
 *   +0xF12EA8  short ids: sorted {u32 short id, u32 map row} (28-byte LDLD header before it, byte size at -12); an
 *              entity's index here identifies its type in the engine (0x7C83B0);
 *   +0xF12478 + 8*c  component table c: rows {u64 entity, u32 record, u32 0}, open addressing from entity % slots (the
 *              slot count is compiled into each lookup: kSlots), then the records.
 * A registered weapon is a new entity named after its unit resource (the mod ships that unit). It shares every
 * component record of its base weapon except its loadout entry (component 29, LoadoutEntryComponentData: {u32 id,
 * u32 type, u32, u32 traits[5]}) and its unit (component 88, UnitComponentData: u64 unit resource at +0, 136-byte
 * records), plus any components the mod names (HfWeapon.own_components), which get records of their own in HellForge's
 * larger copies of those tables (OwnRecord: the copy has room after every vanilla record, and the weapon's index row
 * names the new record; component_record finds them through RegisteredRecord); its short id is appended after
 * every vanilla one so no vanilla index moves. The armory's list (0x9F1CC0 builds it from component 29 into a fixed
 * 193-entry object; every reader uses its per-type starts at +0x1B24 and counts at +0x1B40) is rebuilt by HellForge into a
 * larger object whose entries start after those fields, and the game's pointer to it ([game.dll + 0x33269E8], set once
 * at 0x5683B5) is pointed there. The registered weapons are written to <session>/registered-items.json for the
 * backend's item catalogue and inventory. A weapon given text (HfWeapon.name) also gets its own record in component 76
 * (the encyclopedia: 56-byte records with text ids at +0 name, +0x08 upper-case name, +0x14 description, +0x24
 * designation; the armory shows designation + upper-case name, HD2Runtime game-text-api) naming text ids of its own, and
 * the engine's text function answers those ids with the mod's strings: its slot in the engine API table the game calls
 * ([[game.dll + 0x3326308] + 0x10] + 1000: const char* (u32 id), in helldivers2.exe's data) is pointed at HellForge's, which
 * passes every other id on. The slot, not game.dll's wrapper (0x17802E0), as the armory calls the engine directly.
 * The engine's network configuration ([[helldivers2.exe + 0x1A10268]], the plan's network_config) has the same entity
 * types, index-aligned with the short ids: arrays {u32 count, u32 capacity, data, allocator} at +0x28 (u32 own index),
 * +0x40 (a byte per type, zero) and +0x70 (80-byte entries {u32 short id, ...} sorted by short id, binary-searched by the engine,
 * exe 0x34B700: a missing type crashed the game when the weapon was equipped). Each registered weapon gets a copy of its
 * base's entry under its own short id, appended (RegisterNetworkTypes), with the two arrays an entry owns copied too
 * (CopyNetworkEntry). Short ids, and with them the network types, are given
 * in the order of the entities' resource ids, not the mods' load order (WeaponOrder): a joining machine builds the
 * entity type another names by number, so friends who load the same mods in another order must number them alike
 * (2026-10-18: a friend's Pelican arrived on the others' machines as another mod's entity, sitting on the ground).
 * The armory's customization screen (list builder 0x1493770) finds a weapon's mastery package through its
 * WeaponCustomizationComponentData record (component 271, 4872-byte records, package id32 at +0x12FC, read by
 * 0x11F4F00) and matches the package's unlocks to the weapon's attachments by WeaponChild(attachment, weapon id); with
 * the base's record no unlock matched the new id and the screen crashed sorting empty entries (0x1493700). So every
 * weapon gets its own record naming its own package, MasteryPackage(base package), the id the backend gives the copy of
 * the base's package it serves (src/HellForge.LocalBackend/RegisteredItems.cs, the same derivation).
 * A weapon given a projectile (HfWeapon.projectile) gets its own ProjectileWeaponComponentData record (component 321,
 * 616-byte records) naming it at +0 (ProjType), and its customization record loses its default ammunition (slot 6):
 * the record starts with up to 10 default {u32 slot, u32 option} pairs (+0x00..+0x4F; the slots the player may change
 * follow at +0x50, and ammunition is never one of them), and an ammunition option's entity delta sets ProjType again
 * when the weapon is assembled (the Liberator's "5,5x50mm Full Metal Jacket" sets 276; HD2Runtime
 * active-projectile-sources). Without it the weapon fires what its record names, as weapons without ammunition do.
 * A weapon given another weapon's sounds (HfWeapon.sound_from) takes that weapon's firing-sound members into its own
 * ProjectileWeapon record (HD2Runtime weapon-sounds: +237 MIDI flag, +240..+283 MIDI timing, loop start/stop, single
 * shot (+260), fire mode 4/7 and secondary events, +528..+539 silenced events, +556 silenced flag). The engine frees those arrays through their allocator
 * (a 64 KiB-page allocator that reads its page header to size a block: a VirtualAlloc block crashed it at shutdown,
 * exe 0x630146), so the larger ones come from that allocator (vtable slot 7, exe 0x58EC0: void* (size, align)). Values are build 25480438's (game.dll 2E2C3B7C...). */

#define REG_STATE_GLOBAL 0x346BF98u
#define REG_ENTITY_LOADER 0xFDB440u
#define REG_ARMORY_BUILDER 0x9F1CC0u
#define REG_ARMORY_GLOBAL 0x33269E8u
#define REG_TABLES 0xF12478u
#define REG_MAP 0xF12EA0u
#define REG_LIST 0xF12EA8u
/* A map row's short id for a type the engine gives none (no network type, nothing in the short ids: a vertical grip). */
#define REG_NO_SHORT_ID 0xFFFFFFFFu
#define REG_MAP_SLOTS 4096u
#define REG_LOADOUT 29u
#define REG_LOADOUT_SLOTS 386u
#define REG_LOADOUT_RECORDS 193u
#define REG_LOADOUT_STRIDE 32u
#define REG_ARMORY_FIRST 219u /* the first entry after the armory list's count fields (0x1B24..0x1B5C) */
#define REG_ARMORY_TYPES 7
/* Weapons and entities mods add, together. HellForge sets no number of its own: g_weapons and the arrays beside it grow
 * as mods add them (stable_array.c), and HellForge's copies of the game's tables have room for as many as the game's
 * entity map can hold (RegRoom). What refuses an entity is the game's, each wall on its own and logged by name: its
 * network type (build 25480438 has 1855, NET_VANILLA_TYPES; the game sends a type in 11 bits, 193 more at most, unless
 * HellForge widens it to 12 for a mod set with more: registry_load.c WidenNetworkTypes, 2,241 more), the entity map
 * (4096 rows, 2,187 free), a component table's compiled index slots where HellForge cannot grow it (ComponentsUnderstood,
 * table_growth.c), and for weapons the armory's 256 cards a list (registry_load.c ArmoryRoom) and the game's catalogue
 * (RegisteredItems.cs). REG_WEAPON_CEILING bounds the address space g_weapons reserves, far past every one of them. */
#define REG_WEAPON_CEILING 65536u
#define REG_UNIT 88u
#define REG_UNIT_STRIDE 136u
#define REG_MAX_OWNED 325 /* component tables HellForge keeps its own copies of (an own_all entity: every one it has): one each, every
                           * component index of build 25480438 (0..324); 192 could run out before the tables did */
#define REG_MAX_OWN 8     /* components a weapon may own beyond its unit, text and loadout entry */
#define REG_TEXT_COMPONENT 76u
#define REG_TEXT_STRIDE 56u
#define REG_ENGINE_API 0x3326308u
#define REG_CUSTOMIZATION 271u
#define REG_CUSTOMIZATION_STRIDE 4872u
#define REG_MASTERY_PACKAGE_AT 0x12FCu
#define REG_DEFAULT_PAIRS 10
#define REG_AMMUNITION_SLOT 6u
#define REG_PROJECTILE_WEAPON 321u
#define REG_PROJECTILE_WEAPON_STRIDE 616u
#define REG_BEHAVIOUR 284u
#define REG_BEHAVIOUR_STRIDE 12u /* BehaviorComponentData: +0 behaviour id, +4 task cooldown, +8 task user */
#define REG_VEHICLE_ELECTRICS 231u /* VehicleElectricsComponentData: only ground vehicles have one (FRVs, tanks, exosuits) */

static const uint8_t kLoaderPin[16] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};
static const uint8_t kBuilderPin[16] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x7c, 0x24, 0x10, 0x48, 0x8b, 0x05, 0xc7, 0xa2, 0xa7};

/* Index slot counts of component tables, from the modulo constant in each table's inlined lookup (game.dll scan; 70
 * and 91 divide by multiply-shift, 0x4F7C70 and 0x4FA390, which the scan missed). The rest
 * (from {10, 6} on) from a scan of every table's lookup loop bound (`cmp reg, slots; jb` after the table's load; 2026-10-18),
 * which agrees with every count above and finds each one among the component catalogue's table sizes: the barrage's
 * bombardment (95) and the silo missile (219) were refused for want of theirs. 140 (ShipPropVisibility), 201 (Decoration)
 * and 215 (Encounter) have 2: every lookup masks with 1 and stops at 2 (game.dll+0x4FF151 `and r8d, 1`, +0x4FF199
 * `cmp r10d, 2`; +0x504B41, +0x504B89; +0x50676F, +0x5067AB; the entity-limit research's lookup-patch-manifest.md), where
 * the scan read 4, 20 and 4: a copy of an entity with one of them could take a row past the second, in the table's
 * records. */
typedef struct SlotCount { uint16_t component, slots; } SlotCount;
static const SlotCount kSlots[] = {
    {0, 152}, {1, 114}, {3, 1122}, {5, 540}, {8, 38}, {12, 598}, {15, 58}, {22, 30}, {23, 154}, {25, 14}, {28, 1080},
    {29, 386}, {32, 324}, {35, 258}, {44, 14}, {47, 26}, {50, 298}, {55, 22}, {59, 350}, {61, 26}, {62, 42}, {64, 68},
    {69, 332}, {70, 18}, {76, 1330}, {77, 316}, {79, 118}, {81, 26}, {84, 176}, {86, 38}, {87, 232}, {88, 3382}, {90, 1056},
    {91, 40}, {92, 434},
    {93, 26}, {94, 30}, {96, 44}, {101, 150}, {102, 34}, {103, 594}, {104, 1376}, {105, 948}, {106, 180}, {107, 712},
    {110, 224}, {111, 1010}, {113, 498}, {117, 50}, {120, 150}, {121, 44}, {122, 180}, {124, 60}, {125, 1386}, {129, 310},
    {132, 28}, {133, 22}, {137, 378}, {138, 52}, {146, 114}, {147, 52}, {149, 44}, {150, 42}, {152, 22}, {155, 140},
    {156, 146}, {157, 50}, {158, 1520}, {159, 388}, {160, 240}, {161, 30}, {164, 230}, {174, 14}, {175, 66}, {177, 58},
    {182, 66}, {183, 116}, {184, 90}, {185, 14}, {188, 572}, {191, 626}, {192, 370}, {193, 44}, {196, 58}, {197, 74},
    {198, 544}, {203, 14}, {206, 188}, {207, 494}, {210, 42}, {211, 34}, {212, 38}, {218, 494}, {223, 126}, {224, 1002},
    {225, 28}, {230, 418}, {231, 26}, {233, 688}, {234, 590}, {235, 438}, {236, 730}, {241, 172}, {244, 1114}, {247, 38},
    {248, 146}, {253, 22}, {255, 142}, {257, 182}, {259, 92}, {260, 34}, {261, 28}, {262, 1606}, {263, 54}, {266, 58},
    {268, 22}, {270, 46}, {271, 382}, {273, 386}, {275, 30}, {279, 28}, {280, 390}, {282, 638}, {283, 324}, {284, 2008},
    {285, 46}, {286, 112}, {288, 208}, {289, 22}, {290, 1968}, {296, 120}, {297, 76}, {298, 46}, {299, 54}, {302, 316},
    {303, 398}, {304, 42}, {305, 42}, {307, 648}, {309, 122}, {310, 448}, {311, 408}, {315, 46}, {318, 472}, {321, 542},
    {322, 454},
    {10, 6}, {11, 10}, {18, 8}, {24, 16}, {31, 8}, {36, 4}, {45, 4}, {60, 12}, {68, 12}, {73, 6}, {74, 6}, {75, 18},
    {80, 18}, {85, 24}, {89, 96}, {95, 32}, {97, 12}, {98, 6}, {99, 6}, {108, 72}, {109, 4}, {114, 6}, {123, 16},
    {127, 4}, {130, 16}, {131, 32}, {135, 10}, {139, 4}, {140, 2}, {143, 4}, {144, 4}, {145, 12}, {153, 6}, {154, 4},
    {166, 8}, {168, 8}, {169, 10}, {173, 10}, {176, 16}, {179, 8}, {186, 6}, {187, 4}, {190, 80}, {195, 8}, {199, 16},
    {201, 2}, {202, 6}, {204, 20}, {205, 16}, {215, 2}, {216, 4}, {219, 18}, {221, 12}, {222, 4}, {228, 4}, {229, 12},
    {242, 64}, {245, 18}, {246, 12}, {251, 6}, {252, 6}, {258, 10}, {264, 6}, {265, 20}, {267, 18}, {272, 6}, {281, 4},
    {291, 8}, {293, 4}, {300, 36}, {301, 16}, {308, 4}, {313, 10}, {314, 12}, {317, 6}, {320, 20}, {323, 20}};

#include "component_sizes.h" /* kComponentShapes: every table's slots, records and record size (ComponentStride) */

#define REG_MAX_PARTS 128
#define REG_COMPONENT_SLOTS 324u /* the game's per-component function tables (0x581320's walks do not check) */
typedef struct EntityPart { uint64_t from; uint32_t component; uint32_t unused; } EntityPart;

typedef struct Weapon
{
    HfMod* mod;
    uint32_t base, id;
    uint64_t entity;
    int plain;           /* an entity of add_entity: no loadout record, armory entry, catalogue item or text */
    uint64_t baseEntity; /* add_entity's base */
    uint64_t unit;       /* add_entity: a unit resource of its own, or 0 for the base's */
    uint32_t behaviour;  /* add_entity: the behaviour it runs, or 0 for the base's */
    uint64_t modelFrom;  /* add_entity: the entity whose model (and model-tied records) it takes, or 0 */
    char name[192];
    int state; /* 0 pending, 1 registered, -1 refused, 2 a live set-up's, registered when the change is made (live_registry.c) */
    uint32_t text[4]; /* text ids of its own: name, upper-case name, description, designation (0: the base's) */
    uint32_t shortId, baseShortId;
    uint32_t projectile, baseProjectile;   /* HfWeapon.projectile, and what its base fires */
    uint32_t soundFrom;                    /* HfWeapon.sound_from */
    uint32_t beam, arc;                    /* HfWeapon.beam, HfWeapon.arc */
    uint32_t sprayDamage;                  /* HfWeapon.spray_damage */
    uint32_t ammunition;                   /* HfWeapon.ammunition */
    uint8_t* projectileRecord;             /* its own ProjectileWeapon record, when it has a projectile */
    int ownCount;
    uint32_t own[REG_MAX_OWN], ownStride[REG_MAX_OWN]; /* components it owns records of (HfWeapon.own_components) */
    int ownAll;          /* a record of its own in every component of its base (HfEntity.own_all, HfWeapon.own_all) */
    uint64_t copies;     /* the entity it was registered as a copy of (its map row's components are that entity's) */
    char title[96];      /* add_entity: its title (HfEntity.title), or "" */
    char designation[64]; /* add_entity: its designation (HfEntity.designation), or "" */
    int tomb;            /* left by a mod a live change took out (live_content.c LiveTomb(LC_WEAPON, i)) */
    EntityPart* parts;   /* add_entity: its components one by one (HfEntity.parts), never freed; NULL: its base's */
    int partCount;
    uint16_t* list;      /* its own component list, once registered from parts: the game holds the pointer */
} Weapon;

/* Mod text by id, answered by the text lookup detour: four for each weapon or entity (name, upper-case name, description,
 * designation), three for each stratagem (stratagems.c asserts its STR_MAX_NEW fits), the attachments' and patterns'
 * and two for the difficulty. Weapons once shared a fixed 4 * 512 with the others, so a full pack left a stratagem with
 * its base's name. They grow as they are added (stable_array.c: TextDetour reads them on the game thread while a live
 * change adds more). */
#define REG_STRATAGEM_TEXTS (1024 * 3)
/* Mods' attachments and weapon patterns together (attachments.c says what the game bears), and their unit patterns
 * (patterns.c). Every size that depends on them follows from here: their texts' room, HellForge's item block, the
 * customize screen's frame (customize_list.c). */
#define ATT_MAX 1024
#define PAT_MAX 128
#define REG_ATTACHMENT_TEXTS (ATT_MAX * 3 + PAT_MAX) /* three for each attachment or weapon pattern, one for each unit pattern */
typedef struct ModText { uint32_t id; uint32_t older; char* text; } ModText; /* older: the text before it in its bucket (g_textBuckets) */
/* + four for each mod warbond (warbonds.c: its name and the line above it, each in two cases), 99 at most, and two for
 * each booster (boosters.c: its title and description), 10 at most */
#define REG_TEXT_CEILING ((size_t)REG_WEAPON_CEILING * 4 + REG_STRATAGEM_TEXTS + REG_ATTACHMENT_TEXTS + 2 + 4 * 99 + 2 * 10)
static ModText* g_texts;
static StableArray g_textStore = {NULL, sizeof(ModText), REG_TEXT_CEILING, 0};
static int g_textCount;
/* The texts the engine is answered from: the first g_textsServed. A live change's set-ups add theirs while it is staged
 * (g_textsHeld): they are served once it is made (TextsPublish), and a refused change's are never served. A text is never
 * freed: the engine and ApiContent's callers may keep its pointer, as they keep the game's own. */
static volatile LONG g_textsServed;
static int g_textsHeld;
/* The served texts by id, as the engine asks for every text it draws: each bucket's newest text as its place in g_texts
 * plus one (0: none), which names the one before it. Only added to, so TextDetour reads it without a lock. */
#define REG_TEXT_BUCKETS 16384u
static volatile uint32_t g_textBuckets[REG_TEXT_BUCKETS];
/* add_text's texts, in a table of their own: REG_TEXT_CEILING counts no room for them, they come from any thread, and
 * a live change's rollback of g_texts must not drop one a mod already holds the id of. Entries are only added (under
 * g_apiTextLock) and a text only replaced whole, so TextDetour reads the first g_apiTextCount without the lock. */
#define REG_API_TEXTS 1024
#define REG_API_TEXTS_A_MOD 128
typedef struct ApiText { uint32_t id; const HfMod* mod; char* text; } ApiText;
static ApiText g_apiTexts[REG_API_TEXTS];
static volatile LONG g_apiTextCount;
static SRWLOCK g_apiTextLock = SRWLOCK_INIT;
static int g_textHooked;
static volatile LONG g_networkTypesAdded; /* 0, 1 being added, 2 done */
/* The network types RegisterNetworkTypes added, as the configuration numbered them, with the vanilla type each copies
 * and the two entities (netapply.c gives each its base's case in the network apply switch). */
typedef struct NetworkType { uint32_t index, base; uint64_t entity, baseEntity; const char* name; HfMod* mod; } NetworkType;
static NetworkType* g_networkTypes; /* grown as types are added (stable_array.c: netapply.c reads them) */
static StableArray g_networkTypeStore = {NULL, sizeof(NetworkType), REG_WEAPON_CEILING, 0};
static uint32_t g_networkTypeCount, g_networkVanillaTypes;
static uint8_t *g_netEntries, *g_netOwn, *g_netValues; /* the arrays it made (g_netCapacity entries each), once it has */
static uint32_t g_netCapacity;

/* Room for one more network type in g_networkTypes: 1, or 0 (out of memory). */
static int NetworkTypeRoom(void)
{
    if (!StableRoom(&g_networkTypeStore, (size_t)g_networkTypeCount + 1)) return 0;
    g_networkTypes = (NetworkType*)g_networkTypeStore.base;
    return 1;
}

typedef void (*EntityLoaderFn)(void* state);
typedef void (*ArmoryBuilderFn)(void* list);

/* Every weapon and entity mods added, in the order added: grown as they are (stable_array.c), so an entry other threads
 * read stays where it is. */
static Weapon* g_weapons;
static StableArray g_weaponStore = {NULL, sizeof(Weapon), REG_WEAPON_CEILING, 0};
static int g_weaponCount;

/* Room for entries [0, count) of g_weapons: 1, or 0 past REG_WEAPON_CEILING or out of memory. */
static int WeaponRoom(int count)
{
    if (count < 0 || !StableRoom(&g_weaponStore, (size_t)count)) return 0;
    g_weapons = (Weapon*)g_weaponStore.base;
    return 1;
}

/* The new records or entries HellForge's copies of the game's tables (the loadout table, the short-id list, the armory,
 * component tables) are made with room for. Every one belongs to an entity with a row of the game's entity map
 * (RegisterWeapon takes one for each, a tombstone keeps its own, and each entity has at most one record in a table), so
 * none needs more than the map's rows: a copy made once, at boot or by a live change, never runs out before the map
 * does. Its pages are committed as it fills where that matters (OwnedCopy), so the room costs address space. */
static uint32_t RegRoom(void) { return REG_MAP_SLOTS; }

/* Whether one more weapon or entity may be added: g_weapons has room for it (REG_WEAPON_CEILING, memory). */
static int WeaponSlotFree(void) { return WeaponRoom(g_weaponCount + 1); }

static int WeaponOrderCompare(const void* a, const void* b)
{
    uint64_t x = g_weapons[*(const int*)a].entity, y = g_weapons[*(const int*)b].entity;
    return x < y ? -1 : x > y ? 1 : *(const int*)a - *(const int*)b;
}

/* The registered weapons and entities by resource id (hashed from their unit names): an order every machine with the
 * same mods shares, whatever order it loads them in. A new array of g_weaponCount indices (at least one) for the caller
 * to free, or NULL out of memory (logged). */
static int* WeaponOrder(void)
{
    int* order = (int*)malloc(sizeof(int) * (size_t)(g_weaponCount > 0 ? g_weaponCount : 1));
    if (order == NULL) { Note("registry: out of memory ordering %d weapons and entities", g_weaponCount); return NULL; }
    for (int i = 0; i < g_weaponCount; i++) order[i] = i;
    qsort(order, (size_t)g_weaponCount, sizeof order[0], WeaponOrderCompare);
    return order;
}

static uintptr_t g_game;
static uint8_t* g_loadoutTable; /* HellForge's copy of component 29 (pointer to its index, as the game's) */
static uint32_t g_loadoutRecords;
static uint32_t g_loadoutCapacity; /* the records its copy has room for */
static uint8_t* g_regList;      /* HellForge's copy of the short-id list (its 32-byte header first: room for RegRoom() more) */
static uint32_t g_regListCount; /* its entries */
static uint32_t g_regListCapacity; /* the entries it has room for */
static uint8_t* g_armory;
/* HellForge's copies of component tables that registered weapons have records of their own in (besides component 29). */
/* from: the table the copy was made of (fromBytes after its header), which HellForge's addresses in it follow out of
 * (live_own.c HeldFollow). */
typedef struct OwnedTable { uint32_t component, stride, first, next, end; uint8_t* index; uint8_t* from; uint32_t fromBytes; } OwnedTable;
static OwnedTable g_owned[REG_MAX_OWNED];
static int g_ownedCount;
static EntityLoaderFn g_entityLoader;
static ArmoryBuilderFn g_armoryBuilder;
static int g_registryHooked;
static int g_registryActive; /* the hooks are in: weapons get added when the entity data loads */
static int g_armoryReplaced; /* HellForge's armory builder runs instead of the game's (table 29 may grow) */
static int ProjectileUsable(uint32_t type), ProjectileReadable(uint32_t type); /* projectiles.c */
static int BeamTypeKnown(uint32_t type), ArcTypeKnown(uint32_t type), BeamTypeUsable(uint32_t type), ArcTypeUsable(uint32_t type); /* beam_arc.c */
static int DamageKnown(uint32_t id), DamageUsable(uint32_t id); /* damage.c */
static int BehaviourUsable(uint32_t id);    /* behaviours.c */
static void RememberUnitCopy(HfMod* mod, const char* name, uint64_t base, uint64_t copy); /* registry_load.c: unit copies */
static uint32_t GrownSlots(uint32_t component); /* table_growth.c: a table grown this session */

static uint32_t SlotsOf(uint32_t component)
{
    uint32_t grown = GrownSlots(component);
    if (grown != 0) return grown;
    for (size_t i = 0; i < sizeof kSlots / sizeof kSlots[0]; i++)
        if (kSlots[i].component == component) return kSlots[i].slots;
    for (int i = 0; i < g_componentCount; i++)
        if (g_components[i].index == component) return g_components[i].indices;
    return 0;
}

/* Open-addressing tables keyed by a u64 at the start of each row. */
static uint8_t* FindRow(uint8_t* rows, uint32_t slots, uint32_t stride, uint64_t key)
{
    uint32_t at = (uint32_t)(key % slots);
    for (uint32_t i = 0; i < slots; i++)
    {
        uint64_t value;
        memcpy(&value, rows + (size_t)at * stride, 8);
        if (value == key) return rows + (size_t)at * stride;
        if (value == 0) return NULL;
        at = at + 1 == slots ? 0 : at + 1;
    }
    return NULL;
}

static uint8_t* FreeRow(uint8_t* rows, uint32_t slots, uint32_t stride, uint64_t key)
{
    uint32_t at = (uint32_t)(key % slots);
    for (uint32_t i = 0; i < slots; i++)
    {
        uint64_t value;
        memcpy(&value, rows + (size_t)at * stride, 8);
        if (value == 0) return rows + (size_t)at * stride;
        if (value == key) return NULL;
        at = at + 1 == slots ? 0 : at + 1;
    }
    return NULL;
}

static uint8_t* EntityState(void)
{
    uintptr_t state = 0;
    if (g_game == 0 || SafeRead(g_game + REG_STATE_GLOBAL, &state, 8)) return NULL;
    return (uint8_t*)state;
}

static uint8_t* StatePointer(uint8_t* state, uint32_t offset)
{
    uintptr_t value = 0;
    return state != NULL && !SafeRead((uintptr_t)state + offset, &value, 8) ? (uint8_t*)value : NULL;
}

/* Whether a copy's model_from is ignored (TakeModel): ground vehicles name their model's parts in far more records than
 * it takes (damage zones, seats, mounts, wheels, tracks, legs), and half a model hangs the game at spawn, so a ground
 * vehicle, as the base or as the donor, keeps its base's model. */
static int KeepsGroundModel(uint8_t* state, const Weapon* w, uint64_t baseEntity)
{
    uint8_t* electrics = StatePointer(state, REG_TABLES + 8 * REG_VEHICLE_ELECTRICS);
    uint32_t slots = SlotsOf(REG_VEHICLE_ELECTRICS);
    if (electrics == NULL || slots == 0) return 0;
    if (FindRow(electrics, slots, 16, baseEntity) == NULL && FindRow(electrics, slots, 16, w->modelFrom) == NULL) return 0;
    ApiLog(w->mod, "%s: model_from ignored: a ground vehicle keeps its base's model", w->name);
    return 1;
}

static int SetStatePointer(uint8_t* state, uint32_t offset, const void* value)
{
    uintptr_t v = (uintptr_t)value;
    return ApiWrite((uintptr_t)state + offset, &v, 8);
}

/* The loadout table in use and its record count. */
static uint8_t* LoadoutTable(uint8_t* state, uint32_t* records)
{
    uint8_t* table = StatePointer(state, REG_TABLES + 8 * REG_LOADOUT);
    *records = table != NULL && table == g_loadoutTable ? g_loadoutRecords : REG_LOADOUT_RECORDS;
    return table;
}

/* An entity a mod added that was not registered (its base had a component HellForge could not copy): nothing may name
 * it, or the game looks it up when it spawns it and reads a missing row (a hellpod rack's slot, a payload, a mount). */
static int RefusedEntity(uint64_t entity)
{
    for (int i = 0; i < g_weaponCount; i++) if (g_weapons[i].entity == entity && g_weapons[i].state == -1) return 1;
    return 0;
}

static int PlainCopy(uint64_t entity)
{
    for (int i = 0; i < g_weaponCount; i++) if (g_weapons[i].plain && g_weapons[i].entity == entity) return 1;
    return 0;
}

/* The entity owning a loadout record (its only index row besides entity copies of it), or 0. */
static uint64_t LoadoutOwner(uint8_t* table, uint32_t record)
{
    uint64_t owner = 0;
    for (uint32_t i = 0, slots = SlotsOf(REG_LOADOUT); i < slots; i++)
    {
        uint64_t entity;
        uint32_t r;
        memcpy(&entity, table + 16 * i, 8);
        memcpy(&r, table + 16 * i + 8, 4);
        if (entity != 0 && r == record && !PlainCopy(entity)) { if (owner != 0) return 0; owner = entity; }
    }
    return owner;
}

/* The entity an armory entry of a loadout record names: its owner (LoadoutOwner), or, for a record no other entity names,
 * the one entity copy whose own record it is (an entity of add_entity: PlainLoadoutRecord). The game asks the armory
 * which list an item's entity is in (game.dll 0x11E7AE0: 1 primary, 2 support, 3 secondary...), and a hellpod rack that
 * breaks (0x936530) turns on the dropped item's pickup by that answer: with no entry naming it, a mod's EAT copy got the
 * pickup of "in no list" (interaction 7), which a support weapon does not have, and could never be picked up again
 * (Discord, 2026-11-15). EquipmentComponent's spawn (0x8BF260) and taking the item in hand (0x9AA3F1) ask the same. */
static uint64_t ArmoryEntity(uint8_t* table, uint32_t record)
{
    uint64_t owner = LoadoutOwner(table, record), copy = 0;
    if (owner != 0) return owner;
    for (uint32_t i = 0, slots = SlotsOf(REG_LOADOUT); i < slots; i++)
    {
        uint64_t entity;
        uint32_t r;
        memcpy(&entity, table + 16 * i, 8);
        memcpy(&r, table + 16 * i + 8, 4);
        if (entity == 0 || r != record) continue;
        if (!PlainCopy(entity) || copy != 0) return 0; /* two entities name it: no one owner */
        copy = entity;
    }
    return copy;
}

/* What the game keeps once state_moves.c has moved its arrays (0: what it compiled, as far as the backend need know). */
static uint32_t g_gameItems, g_gamePackages;

static int StratagemItems(char* text, int n, int size, int first);
static int DifficultyItems(char* text, int n, int size, int first);
static int BoosterItems(char* text, int n, int size, int first); /* boosters.c */

/* <session>/<name>, created anew for writing. */
static HANDLE CreateSessionFile(const wchar_t* name)
{
    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%ls\\%ls", g_logs, name);
    return CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

/* Room one entry of registered-items.json may take: a mod id (79 bytes) and a name (191), each escaped (JsonText: at most 6
 * bytes a byte), and the numbers. A text is complete only while this much stays free. */
#define REG_ITEM_ROOM 4096

/* text as a JSON string's contents into out (size bytes, at least 6 * strlen + 1 to hold all of it): '"', '\' and control
 * bytes escaped. A mod's names are its own text, and one quote left as it is lost the backend every registered item. */
static const char* JsonText(const char* text, char* out, size_t size)
{
    size_t n = 0;
    for (const unsigned char* c = (const unsigned char*)text; *c && n + 7 < size; c++)
        if (*c == '"' || *c == '\\') { out[n++] = '\\'; out[n++] = (char)*c; }
        else if (*c < 0x20) n += (size_t)snprintf(out + n, size - n, "\\u%04x", *c);
        else out[n++] = (char)*c;
    out[n] = 0;
    return out;
}

/* registered-items.json's text into text (size bytes); its length. Complete only when it is below size - REG_ITEM_ROOM. */
static int AttachmentItems(char* text, int n, int size); /* attachments.c */
static int PatternItems(char* text, int n, int size);    /* patterns.c */
static int PaintItems(char* text, int n, int size);      /* registry_paints.c */
static int CustomizeCards(void);                         /* customize_list.c */
static int RegisteredItemsText(char* text, int size)
{
    char mod[6 * 80 + 1], name[6 * 192 + 1];
    int n = snprintf(text, size, "{\"format\":1,");
    if (g_gameItems != 0) n += snprintf(text + n, size - n, "\"capacity\":{\"items\":%u,\"packages\":%u},", g_gameItems, g_gamePackages);
    if (CustomizeCards()) n += snprintf(text + n, size - n, "\"customizeCards\":%d,", CustomizeCards());
    n += snprintf(text + n, size - n, "\"items\":[");
    int listed = 0;
    for (int i = 0; i < g_weaponCount && n < size - REG_ITEM_ROOM; i++)
        if (!g_weapons[i].plain && g_weapons[i].state != 2 && g_weapons[i].state != -1 && !LiveTomb(LC_WEAPON, (uint32_t)i))
            n += snprintf(text + n, size - n, "%s{\"mixId\":%u,\"copyOf\":%u,\"mod\":\"%s\",\"unit\":\"%s\"}", listed++ ? "," : "",
                g_weapons[i].id, g_weapons[i].base, JsonText(g_weapons[i].mod->id, mod, sizeof mod), JsonText(g_weapons[i].name, name, sizeof name));
    int before = n;
    n = StratagemItems(text, n, size, listed == 0);
    n = DifficultyItems(text, n, size, listed == 0 && n == before);
    n = BoosterItems(text, n, size, listed == 0 && n == before);
    n += snprintf(text + n, size - n, "]");
    n = PaintItems(text, n, size);
    n = AttachmentItems(text, n, size);
    n = PatternItems(text, n, size);
    return n + snprintf(text + n, size - n, "}\n");
}

/* Every weapon, stratagem, difficulty and booster mods registered, for the backend (RegisteredItems.cs). The text grows until all
 * of it fits: a fixed 16 KiB stopped, unsaid, at about 150 weapons, and the backend never heard of the rest or of any
 * stratagem. While the mods set up it waits for the last of them (RegisteredItemsReady): each write takes some
 * milliseconds, and mods may add thousands of items. */
static int g_registeredItemsWait;
static void WriteRegisteredItems(void)
{
    if (g_modsSettingUp) { g_registeredItemsWait = 1; return; }
    g_registeredItemsWait = 0;
    if (g_logs[0] == 0) return;
    for (int size = 16384; size <= (1 << 24); size *= 2)
    {
        char* text = (char*)malloc((size_t)size);
        if (text == NULL) return;
        int n = RegisteredItemsText(text, size);
        if (n < size - REG_ITEM_ROOM)
        {
            HANDLE file = CreateSessionFile(L"registered-items.json");
            if (file != INVALID_HANDLE_VALUE)
            {
                DWORD written;
                WriteFile(file, text, (DWORD)n, &written, NULL);
                CloseHandle(file);
            }
            free(text);
            return;
        }
        free(text);
    }
}

/* Every mod is set up, or refused: what they added is written once. The game has not started, so nobody has read the file. */
static void RegisteredItemsReady(void)
{
    if (g_registeredItemsWait) WriteRegisteredItems();
}

/* The client's id of a weapon's child item (an attachment for that weapon), and its inverse (RegisteredItems.cs). */
#define REG_CHILD_M 0x5BD1E995u
static uint32_t WeaponChild(uint32_t attachment, uint32_t weapon)
{
    uint32_t k = attachment * REG_CHILD_M;
    k ^= k >> 24;
    return k * REG_CHILD_M ^ weapon * REG_CHILD_M;
}

static uint32_t Rehome(uint32_t child, uint32_t from, uint32_t to)
{
    uint32_t inverse = REG_CHILD_M;
    for (int i = 0; i < 5; i++) inverse *= 2 - REG_CHILD_M * inverse;
    uint32_t k = (child ^ from * REG_CHILD_M) * inverse;
    k ^= k >> 24;
    return WeaponChild(k * inverse, to);
}

static const Component* ComponentNamed(const char* name)
{
    for (int i = 0; i < g_componentCount && name != NULL; i++)
        if (strcmp(g_components[i].name, name) == 0) return &g_components[i];
    return NULL;
}

static uint32_t AddText(const char* text, const char* key, uint32_t salt);

/* An upper-case copy of text (its ASCII letters; the game's names are capitals), cut to fit. */
static void UpperCopy(const char* text, char* out, size_t size)
{
    size_t n = 0;
    for (; text[n] && n + 1 < size; n++) out[n] = (text[n] >= 'a' && text[n] <= 'z') ? (char)(text[n] - 32) : text[n];
    out[n] = 0;
}

/* The components a weapon or entity owns records of (its own_components) into w; 1 if refused (logged as `what`). */
static int OwnComponents(HfMod* mod, const char* what, const char* name, const char* const* own, Weapon* w)
{
    for (; own != NULL && *own != NULL; own++)
    {
        const Component* c = ComponentNamed(*own);
        if (c == NULL || SlotsOf(c->index) == 0 || w->ownCount >= REG_MAX_OWN)
        {
            ApiLog(mod, "%s(%s): can't give it a record of its own in %s (%s)", what, name, *own,
                c == NULL ? "HellForge does not know that component; see docs/sdk-reference.md" : "too many components");
            return 1;
        }
        w->own[w->ownCount] = c->index;
        w->ownStride[w->ownCount++] = c->stride;
    }
    return 0;
}

static void LiveRefuseRoom(HfMod* mod, const char* what, const char* name, const char* why); /* live_content.c */

/* Why WeaponSlotFree refused (logged). In a live change the whole change is refused (live_content.c LiveRefuseRoom), never
 * made with part of a mod's content. */
static void WeaponsFull(HfMod* mod, const char* what, const char* name, int live)
{
    char why[192];
    snprintf(why, sizeof why, "mods added %d weapons and entities already, or there is no memory for more", g_weaponCount);
    if (live) LiveRefuseRoom(mod, what, name, why);
    else ApiLog(mod, "%s(%s): %s", what, name, why);
}

/* Whether a weapon of this unit can be added now; logged when not. */
static int WeaponAddable(HfMod* mod, const char* unit, int live)
{
    if (unit == NULL || unit[0] == 0 || strlen(unit) >= sizeof g_weapons[0].name) { ApiLog(mod, "add_weapon: it needs a unit name (under 192 bytes)"); return 0; }
    if (g_fired[HF_EVENT_ENTITIES_READY] && !live) { ApiLog(mod, "add_weapon(%s): too late; call it from hellforge_mod_init", unit); return 0; }
    if (!WeaponSlotFree()) { WeaponsFull(mod, "add_weapon", unit, live); return 0; }
    return 1;
}

/* Its own projectile (HfWeapon.projectile), when the mod's HfWeapon names one; 1 if refused (logged). */
static int WeaponProjectile(HfMod* mod, const char* unit, const HfWeapon* def, Weapon* w)
{
    if (def->size < offsetof(HfWeapon, projectile) + sizeof def->projectile || def->projectile == 0) return 0;
    if (!ProjectileUsable(def->projectile))
    {
        ApiLog(mod, "add_weapon(%s): projectile %u is neither a vanilla type (1 .. 350) nor one a mod added", unit, def->projectile);
        return 1;
    }
    w->projectile = def->projectile;
    return 0;
}

/* Its own beam or arc (HfWeapon.beam, HfWeapon.arc), when the mod's HfWeapon names one; 1 if refused (logged). */
static int WeaponBeamArc(HfMod* mod, const char* unit, const HfWeapon* def, Weapon* w)
{
    if (def->size < offsetof(HfWeapon, arc) + sizeof def->arc) return 0;
    if (!BeamTypeKnown(def->beam) || !ArcTypeKnown(def->arc))
    {
        ApiLog(mod, "add_weapon(%s): beam %u or arc %u is neither a vanilla type nor one a mod added", unit, def->beam, def->arc);
        return 1;
    }
    w->beam = def->beam;
    w->arc = def->arc;
    return 0;
}

/* The damage its spray deals (HfWeapon.spray_damage), when the mod's HfWeapon names one; 1 if refused (logged). */
static int WeaponSpray(HfMod* mod, const char* unit, const HfWeapon* def, Weapon* w)
{
    if (def->size < offsetof(HfWeapon, spray_damage) + sizeof def->spray_damage || def->spray_damage == 0) return 0;
    if (!DamageKnown(def->spray_damage))
    {
        ApiLog(mod, "add_weapon(%s): spray damage %u is neither a vanilla damage id nor one a mod added", unit, def->spray_damage);
        return 1;
    }
    w->sprayDamage = def->spray_damage;
    return 0;
}

/* The members a mod built with an older SDK may not have: its sounds, own_all and ammunition. */
static void WeaponOptions(const HfWeapon* def, Weapon* w)
{
    if (def->size >= offsetof(HfWeapon, sound_from) + sizeof def->sound_from) w->soundFrom = def->sound_from;
    if (def->size >= offsetof(HfWeapon, own_all) + sizeof def->own_all) w->ownAll = def->own_all != 0;
    if (def->size >= offsetof(HfWeapon, ammunition) + sizeof def->ammunition) w->ammunition = def->ammunition;
}

/* Its own text ids (HfWeapon.name and the rest), when the mod names it. */
static void WeaponText(const HfWeapon* def, const char* unit, Weapon* w)
{
    if (def->name == NULL || def->name[0] == 0) return;
    char upper[192];
    UpperCopy(def->name, upper, sizeof upper);
    char key[256];
    snprintf(key, sizeof key, "%s#text", unit);
    w->text[0] = AddText(def->name, key, 0x01);
    w->text[1] = AddText(upper, key, 0x02);
    w->text[2] = AddText(def->description, key, 0x03);
    w->text[3] = AddText(def->designation, key, 0x04);
}

/* The mod's log line for a weapon add_weapon accepted: its text, entity and ids, and the records it owns. */
static void LogWeaponAdded(HfMod* mod, const HfWeapon* def, const Weapon* w)
{
    char own[48];
    if (w->ownAll) snprintf(own, sizeof own, "records of its own in every component");
    else snprintf(own, sizeof own, "%d record(s) of its own", w->ownCount);
    ApiLog(mod, "adding weapon %s \"%s%s%s\" (entity %016llx, loadout id %08x) as a copy of loadout item %08x, %s",
        w->name, def->designation ? def->designation : "", def->designation ? " " : "", def->name ? def->name : "(the base's name)",
        (unsigned long long)w->entity, w->id, def->base, own);
}

static uint32_t ApiAddWeapon(HfMod* mod, const HfWeapon* def)
{
    if (mod == NULL || def == NULL || def->size < offsetof(HfWeapon, own_components) + sizeof def->own_components)
    {
        ApiLog(mod, "add_weapon: no weapon, or its size is not set (HfWeapon w = {sizeof w})");
        return 0;
    }
    const char* unit = def->unit;
    int live = g_liveSetup != NULL && g_liveSetup == mod; /* a mod set up while the game runs (live_registry.c) */
    if (!WeaponAddable(mod, unit, live)) return 0;
    uint64_t entity = Murmur64A(unit, strlen(unit));
    uint32_t id = (uint32_t)(entity >> 32);
    if (id == 0) id = 1;
    for (int i = 0; i < g_weaponCount; i++)
        if (!LiveGone(LC_WEAPON, (uint32_t)i) && (g_weapons[i].entity == entity || g_weapons[i].id == id))
        {
            ApiLog(mod, "add_weapon(%s): already added by %s", unit, g_weapons[i].mod->id);
            return 0;
        }
    Weapon w = {0};
    w.mod = mod;
    w.base = def->base;
    w.id = id;
    w.entity = entity;
    snprintf(w.name, sizeof w.name, "%s", unit);
    if (OwnComponents(mod, "add_weapon", unit, def->own_components, &w) || WeaponProjectile(mod, unit, def, &w) || WeaponBeamArc(mod, unit, def, &w) ||
        WeaponSpray(mod, unit, def, &w)) return 0;
    WeaponOptions(def, &w);
    WeaponText(def, unit, &w);
    w.state = live ? 2 : 0;
    g_weapons[g_weaponCount] = w;
    MemoryBarrier(); /* the entry is whole before the count shows it */
    g_weaponCount++;
    LogWeaponAdded(mod, def, &w);
    if (!live) WriteRegisteredItems(); /* a live change writes it once made */
    return id;
}

/* Whether an entity of this name can be added now; logged when not. */
static int EntityAddable(HfMod* mod, const HfEntity* def, const char* name, int live)
{
    if (name == NULL || name[0] == 0 || strlen(name) >= sizeof g_weapons[0].name) { ApiLog(mod, "add_entity: it needs a name (under 192 bytes)"); return 0; }
    if (g_fired[HF_EVENT_ENTITIES_READY] && !live) { ApiLog(mod, "add_entity(%s): too late; call it from hellforge_mod_init", name); return 0; }
    if (!WeaponSlotFree()) { WeaponsFull(mod, "add_entity", name, live); return 0; }
    int parts = def->size >= offsetof(HfEntity, parts) + sizeof def->parts && def->parts != NULL;
    if (def->base == 0 && !parts) { ApiLog(mod, "add_entity(%s): it needs a base entity or parts", name); return 0; }
    if (parts && live) { ApiLog(mod, "add_entity(%s): an entity from parts is added when the game starts, not while it runs", name); return 0; }
    return 1;
}

/* A part's component: by name, or "#52" for one HellForge has no name for (a component with no records). */
static uint32_t PartComponent(const char* name)
{
    const Component* c = name[0] == '#' ? NULL : ComponentNamed(name);
    if (name[0] != '#') return c != NULL ? c->index : UINT32_MAX;
    char* end;
    unsigned long index = strtoul(name + 1, &end, 10);
    return end != name + 1 && *end == 0 ? (uint32_t)index : UINT32_MAX;
}

static const char* PartRefused(const char* name, uint32_t c, uint64_t from)
{
    if (c == UINT32_MAX) return "HellForge does not know that component; see docs/sdk-reference.md";
    if (c >= REG_COMPONENT_SLOTS) return "not a component an entity can list";
    return from == 0 && name[0] != '#' ? "it names no entity to take the record from" : NULL;
}

/* The mod's parts into w: 1 if refused (logged). A part of a component twice counts once, the later one. */
static int EntityParts(HfMod* mod, const char* name, const HfEntity* def, Weapon* w)
{
    const HfEntityPart* p = def->size >= offsetof(HfEntity, parts) + sizeof def->parts ? def->parts : NULL;
    int count = 0;
    while (p != NULL && p[count].component != NULL) count++;
    if (count == 0) return 0;
    if (count > REG_MAX_PARTS || (w->parts = calloc((size_t)count, sizeof w->parts[0])) == NULL)
    { ApiLog(mod, "add_entity(%s): too many parts (%d, at most %d)", name, count, REG_MAX_PARTS); return 1; }
    for (int i = 0; i < count; i++)
    {
        uint32_t c = PartComponent(p[i].component);
        const char* why = PartRefused(p[i].component, c, p[i].from);
        if (why != NULL) { ApiLog(mod, "add_entity(%s): part %s: %s", name, p[i].component, why); return 1; }
        int at = 0;
        while (at < w->partCount && w->parts[at].component != c) at++;
        w->parts[at] = (EntityPart){p[i].from, c, 0};
        w->partCount += at == w->partCount;
    }
    return 0;
}

/* The entity whose record of component c the weapon takes: a part's (HfEntity.parts), else its base. */
static uint64_t Donor(const Weapon* w, uint32_t c, uint64_t baseEntity)
{
    for (int i = 0; i < w->partCount; i++) if (w->parts[i].component == c) return w->parts[i].from;
    return baseEntity;
}

static void EntityAdding(HfMod* mod, const Weapon* w, const char* name, uint64_t base)
{
    if (w->partCount) ApiLog(mod, "adding entity %s (%016llx) from %d part(s)%s", name, (unsigned long long)w->entity, w->partCount, base ? " over its base" : "");
    else if (w->ownAll) ApiLog(mod, "adding entity %s (%016llx) as a copy of %016llx with records of its own in every component", name,
        (unsigned long long)w->entity, (unsigned long long)base);
    else ApiLog(mod, "adding entity %s (%016llx) as a copy of %016llx, %d record(s) of its own", name, (unsigned long long)w->entity,
        (unsigned long long)base, w->ownCount);
}

/* What the mod's HfEntity gives it besides its base: a unit, a behaviour, another entity's model, own_all. */
static void EntityOptions(const HfEntity* def, Weapon* w)
{
    if (def->unit != NULL && def->unit[0] != 0) w->unit = Murmur64A(def->unit, strlen(def->unit));
    if (def->size >= offsetof(HfEntity, behaviour) + sizeof def->behaviour) w->behaviour = def->behaviour;
    if (def->size >= offsetof(HfEntity, model_from) + sizeof def->model_from) w->modelFrom = def->model_from;
    if (def->size >= offsetof(HfEntity, own_all) + sizeof def->own_all) w->ownAll = def->own_all != 0;
}

/* Its own text ids, title and designation, when the mod's HfEntity has them. */
static void EntityText(const HfEntity* def, const char* name, Weapon* w)
{
    if (def->size < offsetof(HfEntity, description) + sizeof def->description) return;
    char key[256];
    snprintf(key, sizeof key, "%s#text", name);
    if (def->title != NULL && def->title[0])
    {
        char upper[192];
        UpperCopy(def->title, upper, sizeof upper);
        w->text[0] = AddText(def->title, key, 0x01);
        w->text[1] = AddText(upper, key, 0x02);
        snprintf(w->title, sizeof w->title, "%s", def->title);
    }
    w->text[2] = AddText(def->description, key, 0x03);
    w->text[3] = AddText(def->designation, key, 0x04);
    if (def->designation != NULL) snprintf(w->designation, sizeof w->designation, "%s", def->designation);
}

/* A new entity of any kind (SDK 4, HfEntity): a copy of a vanilla entity under the mod's name, sharing its component
 * records except the ones it owns (own_components) and, given a unit, its unit record. No loadout, armory or catalogue
 * entry: a Pelican, a turret... It is added with the weapons when the entity data loads (RegisterWeapons). */
static uint64_t ApiAddEntity(HfMod* mod, const HfEntity* def)
{
    if (mod == NULL || def == NULL || def->size < offsetof(HfEntity, own_components) + sizeof def->own_components)
    {
        ApiLog(mod, "add_entity: no entity, or its size is not set (HfEntity e = {sizeof e})");
        return 0;
    }
    char identity[256];
    const char* name = Identity(mod, def->name, identity, sizeof identity);
    int live = g_liveSetup != NULL && g_liveSetup == mod; /* a mod set up while the game runs (live_registry.c) */
    if (!EntityAddable(mod, def, name, live)) return 0;
    uint64_t entity = Murmur64A(name, strlen(name));
    for (int i = 0; i < g_weaponCount; i++)
        if (!LiveGone(LC_WEAPON, (uint32_t)i) && g_weapons[i].entity == entity) { ApiLog(mod, "add_entity(%s): already added by %s", name, g_weapons[i].mod->id); return 0; }
    Weapon w = {0};
    w.mod = mod;
    w.plain = 1;
    w.baseEntity = def->base;
    w.entity = entity;
    w.id = (uint32_t)(entity >> 32);
    snprintf(w.name, sizeof w.name, "%s", name);
    EntityOptions(def, &w);
    EntityText(def, name, &w);
    if (OwnComponents(mod, "add_entity", name, def->own_components, &w) || EntityParts(mod, name, def, &w)) return 0;
    w.state = live ? 2 : 0;
    g_weapons[g_weaponCount] = w;
    MemoryBarrier(); /* the entry is whole before the count shows it */
    g_weaponCount++;
    EntityAdding(mod, &w, name, def->base);
    return entity;
}

static uint64_t ApiWeaponEntity(uint32_t weapon)
{
    for (int i = 0; i < g_weaponCount; i++)
        if (!g_weapons[i].plain && g_weapons[i].id == weapon && g_weapons[i].state != -1) return g_weapons[i].entity;
    return 0;
}

static int WeaponRegistered(uint64_t resource)
{
    for (int i = 0; i < g_weaponCount; i++) if (g_weapons[i].entity == resource && g_weapons[i].state == 1) return 1;
    return 0;
}

/* HellForge's copy of component table c that `index` is (the table the game reads now), or NULL. */
static OwnedTable* OwnedTableOf(uint32_t c, const uint8_t* index)
{
    OwnedTable* owned = NULL;
    for (int i = 0; i < g_ownedCount; i++) if (g_owned[i].component == c && g_owned[i].index == index) owned = &g_owned[i];
    return owned;
}

/* A registered weapon's own loadout record. Table 29 is copied by CopyLoadoutAndList, not OwnedCopy, so it is in no
 * OwnedTable: without this, component_record, hf_record and hf_set found no record past the vanilla ones. */
static uintptr_t OwnLoadoutRecordOf(uint8_t* table, uint32_t slots, uint64_t resource, uint32_t* stride)
{
    if (table == NULL || table != g_loadoutTable) return 0;
    uint8_t* row = FindRow(table, slots, 16, resource);
    uint32_t record;
    if (row == NULL) return 0;
    memcpy(&record, row + 8, 4);
    if (record < REG_LOADOUT_RECORDS || record >= g_loadoutRecords) return 0; /* a vanilla record: its base's, shared */
    if (stride != NULL) *stride = REG_LOADOUT_STRIDE;
    return (uintptr_t)(table + (size_t)slots * 16 + (size_t)record * REG_LOADOUT_STRIDE);
}

/* component_record for a registered weapon: its own record of the component, or 0 when it shares the base's. */
static uintptr_t RegisteredRecord(const Component* c, uint64_t resource, uint32_t* stride)
{
    if (!WeaponRegistered(resource)) return 0;
    uint8_t* table = StatePointer(EntityState(), REG_TABLES + 8 * c->index);
    uint32_t slots = SlotsOf(c->index);
    if (c->index == REG_LOADOUT) return OwnLoadoutRecordOf(table, slots, resource, stride);
    for (int i = 0; i < g_ownedCount; i++)
    {
        OwnedTable* owned = &g_owned[i];
        if (owned->component != c->index || owned->index != table) continue;
        uint8_t* row = FindRow(owned->index, slots, 16, resource);
        uint32_t record;
        if (row == NULL) return 0;
        memcpy(&record, row + 8, 4);
        if (record < owned->first || record >= owned->next) return 0;
        if (stride != NULL) *stride = owned->stride;
        return (uintptr_t)(owned->index + (size_t)slots * 16 + (size_t)record * owned->stride);
    }
    return 0;
}

/* An entity a mod added that shares its base's records: it is meant to behave like its base, so its sharing a record
 * does not make the record shared for an edit of the base (the copy changes with it). */
static int CopiesBase(uint64_t entity)
{
    for (int i = 0; i < g_weaponCount; i++) if (g_weapons[i].entity == entity && g_weapons[i].state != -1) return 1;
    return 0;
}

/* Whether the game's own table of component c has the profile's header (its index, then the reviewed 28 bytes). */
static int TableHeaderMatches(const Component* c, const uint8_t* table)
{
    uint8_t header[32];
    return !SafeRead((uintptr_t)table - 32, header, 32) && !memcmp(header, &c->index, 4) && !memcmp(header + 4, c->header, 28);
}

/* The record the entity's one index row names, or -1 when it has none, several or a flagged one. rows: the table's
 * index rows (ReadIndexRows). */
static int64_t OnlyRecordOf(const Component* c, const uint8_t* rows, uint64_t resource)
{
    int64_t selected = -1;
    int owners = 0;
    for (uint32_t row = 0; row < c->indices; row++)
    {
        uint64_t id;
        uint32_t record, flags;
        IndexRowAt(rows, row, &id, &record, &flags); /* hellforge_modloader.c */
        if (id == resource) { if (flags) return -1; owners++; selected = record; }
    }
    return owners == 1 ? selected : -1;
}

/* Whether another entity (not a copy of its base) names the record too. */
static int RecordShared(const Component* c, const uint8_t* rows, uint64_t resource, uint32_t selected)
{
    for (uint32_t row = 0, sharers = 0; row < c->indices; row++)
    {
        const uint8_t* entry = rows + (size_t)row * 16;
        uint64_t id;
        uint32_t record;
        memcpy(&id, entry, 8); memcpy(&record, entry + 8, 4);
        if (id != 0 && id != resource && record == selected && !CopiesBase(id) && ++sharers > 0) return 1;
    }
    return 0;
}

/* An entity's record in the component table the game reads now: HellForge's copy when the registry moved the table
 * (so a vanilla entity's record there is the one the game uses, not the original in the loaded region), else the game's
 * own. Only the entity's one index row counts, and a record other entities share only with `shared`. *used 0 when the
 * entity state is not there (no game.dll: the caller falls back to the profile's region). */
static uintptr_t CurrentTableRecord(const Component* c, uint64_t resource, uint32_t* stride, int shared, int* used)
{
    *used = 0;
    uint8_t* table = StatePointer(EntityState(), REG_TABLES + 8 * c->index);
    if (table == NULL || c->indices == 0 || c->recordOffset != c->indices * 16u) return 0;
    *used = 1;
    const OwnedTable* owned = OwnedTableOf(c->index, table);
    if (owned == NULL && !TableHeaderMatches(c, table)) return 0;
    uint32_t limit = owned != NULL ? owned->next : c->records;
    const uint8_t* rows = ReadIndexRows((uintptr_t)table, c->indices); /* an unreadable row: no record */
    if (rows == NULL) return 0;
    int64_t selected = OnlyRecordOf(c, rows, resource);
    if (selected < 0 || selected >= limit) return 0;
    if (!shared && RecordShared(c, rows, resource, (uint32_t)selected)) return 0;
    if (stride != NULL) *stride = c->stride;
    return (uintptr_t)table + (uintptr_t)c->indices * 16u + (uintptr_t)selected * c->stride;
}

/* Whether `records` records of `size` bytes, padded to 16, are the table's record bytes. */
static int RecordsFit(uint32_t records, uint32_t size, uint64_t recordBytes)
{
    return (uint64_t)records * size <= recordBytes && recordBytes - (uint64_t)records * size < 16;
}

/* The record size the profile's component gives table c, or 0 when its layout or size disagree; *known 0 without one. */
static uint32_t ProfileStride(uint32_t c, uint32_t slots, uint64_t recordBytes, int* known)
{
    *known = 1;
    for (int i = 0; i < g_componentCount; i++)
        if (g_components[i].index == c && g_components[i].stride > 0)
            return g_components[i].recordOffset == slots * 16u && RecordsFit(g_components[i].records, g_components[i].stride, recordBytes) ? g_components[i].stride : 0;
    *known = 0;
    return 0;
}

/* The table's own size by its index (the build's component catalogue), when its slots and bytes agree, or 0; *known 0
 * when the catalogue has none. */
static uint32_t CatalogueStride(uint32_t c, uint32_t slots, uint64_t recordBytes, int* known)
{
    *known = 1;
    for (size_t i = 0; i < sizeof kComponentSizes / sizeof kComponentSizes[0]; i++)
        if (kComponentSizes[i].component == c)
            return (kComponentSizes[i].slots == slots || GrownSlots(c) == slots) && RecordsFit(kComponentSizes[i].records, kComponentSizes[i].size, recordBytes) ? kComponentSizes[i].size : 0;
    *known = 0;
    return 0;
}

/* The records a table's index rows reach: one past the highest they name. */
static uint32_t ReachedRecords(const uint8_t* table, uint32_t slots)
{
    uint32_t reached = 0;
    for (uint32_t row = 0; row < slots; row++)
    {
        uint64_t id;
        uint32_t record;
        memcpy(&id, table + 16 * row, 8);
        memcpy(&record, table + 16 * row + 8, 4);
        if (id != 0 && record + 1 > reached) reached = record + 1;
    }
    return reached;
}

/* `size` when it is the only size seen (`seen` 0: none yet), else UINT32_MAX (several). */
static uint32_t OneSize(uint32_t seen, uint32_t size)
{
    return seen == 0 || seen == size ? size : UINT32_MAX;
}

/* The record size by the table's shape. Not exact: a table whose last records no row names fits a larger size
 * (WeaponLinker, four 12-byte records, three named, fits three of 16). */
static uint32_t ShapeStride(const uint8_t* table, uint32_t slots, uint64_t recordBytes)
{
    uint32_t reached = ReachedRecords(table, slots);
    uint32_t fits = 0, reaches = 0; /* the size that fits (UINT32_MAX: several), and among those the records reach */
    for (size_t i = 0; i < sizeof kComponentShapes / sizeof kComponentShapes[0]; i++)
    {
        const ComponentShape* s = &kComponentShapes[i];
        if (s->slots != slots || !RecordsFit(s->records, s->size, recordBytes)) continue;
        fits = OneSize(fits, s->size);
        if (s->records == reached) reaches = OneSize(reaches, s->size);
    }
    if (fits != UINT32_MAX) return fits;
    return reaches != UINT32_MAX ? reaches : 0;
}

/* The record size of component table c, for a copy that owns all its base's records (HfEntity.own_all), or 0 when it
 * is not known for certain: the profile's component, else the table's shape among every table of the build's entity data
 * (component_sizes.h), its index slots and its size (index rows, then whole records padded to 16 bytes; a table with
 * more after its records matches none). When several record sizes fit, the one whose record count is the number of
 * records the index rows reach. */
static uint32_t ComponentStride(uint8_t* state, uint32_t c)
{
    for (int i = 0; i < g_ownedCount; i++) if (g_owned[i].component == c) return g_owned[i].stride;
    uint32_t slots = SlotsOf(c), bytes = 0;
    uint8_t* table = StatePointer(state, REG_TABLES + 8 * c);
    if (slots == 0 || table == NULL || SafeRead((uintptr_t)table - 12, &bytes, 4) || bytes < slots * 16u) return 0;
    uint64_t recordBytes = bytes - slots * 16u;
    int known = 0;
    uint32_t stride = ProfileStride(c, slots, recordBytes, &known);
    if (!known) stride = CatalogueStride(c, slots, recordBytes, &known);
    return known ? stride : ShapeStride(table, slots, recordBytes); /* else by shape */
}

/* HellForge's copy of component table c, made at its first own record (the game's table is pointed at it), or NULL. */
static OwnedTable* OwnedCopy(uint8_t* state, uint32_t c, uint32_t stride, uint32_t slots, uint8_t* table)
{
    OwnedTable* owned = OwnedTableOf(c, table);
    if (owned != NULL) return owned;
    if (g_ownedCount >= REG_MAX_OWNED) return NULL;
    uint32_t bytes;
    memcpy(&bytes, table - 12, 4); /* the table's size after its 28-byte header */
    uint32_t recordBytes = bytes > slots * 16u ? bytes - slots * 16u : 0;
    uint32_t first = (recordBytes + stride - 1) / stride; /* the first record index after every vanilla byte */
    /* address space for RegRoom() records after the vanilla ones; pages committed as records are added (OwnRecord): an
     * own_all entity copies every table, and the room committed at once would take about 216 KB for each record of it.
     * One record more is reserved for the space committed after the last one (OwnRecord). */
    uint32_t room = RegRoom();
    size_t vanillaBytes = 32 + (size_t)slots * 16 + (size_t)first * stride;
    size_t size = vanillaBytes + ((size_t)room + 1) * stride;
    uint8_t* copy = (uint8_t*)VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_READWRITE);
    if (copy == NULL) return NULL;
    if (VirtualAlloc(copy, vanillaBytes, MEM_COMMIT, PAGE_READWRITE) == NULL) { VirtualFree(copy, 0, MEM_RELEASE); return NULL; }
    memcpy(copy, table - 32, 32 + (size_t)bytes);
    owned = &g_owned[g_ownedCount++];
    *owned = (OwnedTable){c, stride, first, first, first + room, copy + 32, table, bytes};
    SetStatePointer(state, REG_TABLES + 8 * c, owned->index);
    Note("registry: component %u copied (%u slots, %u-byte records, new records from %u)", c, slots, stride, first);
    return owned;
}

/* A record of the weapon's own in component table c: HellForge's copy of the table (made once per load: the vanilla table,
 * then room for RegRoom() records after every vanilla byte), a copy of the base's record placed after the vanilla
 * records, and the weapon's index row naming it. Returns the new record (or the one it has already), or NULL. */
static uint8_t* OwnRecord(uint8_t* state, uint32_t c, uint32_t stride, uint64_t baseEntity, uint64_t entity)
{
    uint32_t slots = SlotsOf(c);
    uint8_t* table = StatePointer(state, REG_TABLES + 8 * c);
    if (slots == 0 || table == NULL) return NULL;
    OwnedTable* owned = OwnedCopy(state, c, stride, slots, table);
    if (owned == NULL) return NULL;
    uint8_t* records = owned->index + (size_t)slots * 16;
    uint8_t* baseRow = baseEntity != 0 ? FindRow(owned->index, slots, 16, baseEntity) : NULL; /* key 0 is a free row */
    uint8_t* row = FindRow(owned->index, slots, 16, entity);
    if (baseRow == NULL || row == NULL || owned->stride != stride) return NULL;
    uint32_t mine, baseRecord;
    memcpy(&mine, row + 8, 4);
    memcpy(&baseRecord, baseRow + 8, 4);
    /* a copy's row names its base's record, which is past the vanilla ones when the base has its own (PaintWeapons) */
    if (baseEntity != entity && mine != baseRecord && mine >= owned->first && mine < owned->next) return records + (size_t)mine * stride;
    if (owned->next >= owned->end) return NULL;
    /* its pages committed before the record is written or named (the copy reserves the room, OwnedCopy), and a record's
     * worth after it: the game reads past a record into the next one, which every record of its own tables has (Health,
     * component 224: SyncedHealthComponent's spawn at game.dll 0x6B1A8D reads 0x6848 bytes of a 0x5650-byte record, so a
     * called-in vehicle whose record was the last one committed ran into reserved memory) */
    if (VirtualAlloc(records + (size_t)owned->next * stride, 2 * (size_t)stride, MEM_COMMIT, PAGE_READWRITE) == NULL) return NULL;
    uint32_t record = owned->next++;
    memcpy(records + (size_t)record * stride, records + (size_t)baseRecord * stride, stride);
    memcpy(row + 8, &record, 4);
    return records + (size_t)record * stride;
}

/* The engine's text function; any further register arguments are passed on untouched. */
typedef const char* (*EngineTextFn)(uint32_t id, void* a, void* b, void* c);
static EngineTextFn g_engineText;

/* The newest served text with the id, or the oldest, as its place in g_texts plus one; 0 for none. */
static uint32_t TextAt(uint32_t id, int oldest)
{
    uint32_t served = (uint32_t)g_textsServed, found = 0;
    for (uint32_t at = g_textBuckets[id % REG_TEXT_BUCKETS]; at != 0; at = g_texts[at - 1].older)
    {
        if (at > served || g_texts[at - 1].id != id) continue;
        found = at;
        if (!oldest) break;
    }
    return found;
}

/* A mod text's text (AddText's id), the first added, or NULL for none. */
static const char* ModTextOf(uint32_t id)
{
    if (id == 0) return NULL;
    uint32_t at = TextAt(id, 1);
    if (at != 0) return g_texts[at - 1].text;
    for (int i = (int)g_textsServed; i < g_textCount; i++) if (g_texts[i].id == id) return g_texts[i].text; /* a live change's, not served yet */
    return NULL;
}

/* The engine's text function with the mods' text first (the served ones: not a live change's still staged). */
static const char* TextDetour(uint32_t id, void* a, void* b, void* c)
{
    uint32_t at = TextAt(id, 0); /* the newest: a live change's new version */
    if (at != 0) return g_texts[at - 1].text;
    for (LONG i = 0, count = g_apiTextCount; i < count; i++) if (g_apiTexts[i].id == id) return g_apiTexts[i].text;
    return g_engineText != NULL ? g_engineText(id, a, b, c) : "";
}

/* The texts added so far are served (a live change was made, or none is staged). */
static void TextsPublish(void)
{
    g_textsHeld = 0;
    for (uint32_t i = (uint32_t)g_textsServed; i < (uint32_t)g_textCount; i++)
    {
        volatile uint32_t* bucket = &g_textBuckets[g_texts[i].id % REG_TEXT_BUCKETS];
        g_texts[i].older = *bucket;
        MemoryBarrier(); /* every entry whole before TextDetour reads it */
        *bucket = i + 1;
    }
    InterlockedExchange(&g_textsServed, g_textCount); /* all of them together: TextAt passes over the ones past it */
}

/* Points the engine API's text slot at TextDetour once the API is set up (retried until then). */
static void HookText(void)
{
    if (g_textHooked || (g_textCount == 0 && g_apiTextCount == 0) || g_game == 0) return;
    uintptr_t api = 0, table = 0, current = 0;
    if (SafeRead(g_game + REG_ENGINE_API, &api, 8) || api == 0 || SafeRead(api + 0x10, &table, 8) || table == 0 ||
        SafeRead(table + 1000, &current, 8) || current == 0) return;
    uintptr_t exe = (uintptr_t)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)(exe + ((IMAGE_DOS_HEADER*)exe)->e_lfanew);
    size_t exeSize = nt->OptionalHeader.SizeOfImage;
    g_textHooked = 1;
    if (current == (uintptr_t)TextDetour) return;
    if (current < exe || current >= exe + exeSize) { Note("registry: the engine's text function is not the reviewed one; mod text not shown (%d)", g_textCount); return; }
    g_engineText = (EngineTextFn)current;
    void* detour = (void*)TextDetour;
    if (ApiWrite(table + 1000, &detour, 8)) { g_textHooked = 0; return; }
    Note("registry: engine text function hooked (%d mod text(s), exe+0x%llx)", g_textCount, (unsigned long long)(current - exe));
}

static uint32_t AddText(const char* text, const char* key, uint32_t salt)
{
    if (text == NULL || text[0] == 0 || !StableRoom(&g_textStore, (size_t)g_textCount + 1)) return 0;
    g_texts = (ModText*)g_textStore.base;
    size_t length = strlen(text);
    char* copy = (char*)malloc(length + 1);
    if (copy == NULL) return 0;
    memcpy(copy, text, length + 1);
    uint32_t id = (uint32_t)(Murmur64A(key, strlen(key)) >> 32) ^ salt;
    if (id == 0) id = salt;
    g_texts[g_textCount] = (ModText){id, 0, copy};
    MemoryBarrier(); /* the game thread looks texts up while a live change adds them (TextDetour) */
    g_textCount++;
    if (!g_textsHeld) TextsPublish();
    return id;
}

/* The key's text into its entry, or a new entry; NULL, or why not. Under g_apiTextLock. */
static const char* ApiTextSet(const HfMod* mod, uint32_t id, const char* text)
{
    LONG count = g_apiTextCount, at = 0, own = 0;
    while (at < count && g_apiTexts[at].id != id) own += g_apiTexts[at++].mod == mod;
    if (at < count && !strcmp(g_apiTexts[at].text, text)) return NULL;
    if (at == count && count == REG_API_TEXTS) return "no room for more mod texts";
    if (at == count && own == REG_API_TEXTS_A_MOD) return "the mod has as many texts as one mod may add";
    char* copy = (char*)malloc(strlen(text) + 1);
    if (copy == NULL) return "out of memory";
    strcpy(copy, text);
    MemoryBarrier(); /* whole before TextDetour can read it */
    /* the key's text again: replaced in its entry, so a mod that refreshes a label takes no more room. The old string
     * is not freed: the engine may still hold it, as it holds the game's own. */
    if (at < count) { g_apiTexts[at].text = copy; g_apiTexts[at].mod = mod; return NULL; }
    g_apiTexts[at] = (ApiText){id, mod, copy};
    MemoryBarrier();
    InterlockedExchange(&g_apiTextCount, count + 1);
    return NULL;
}

/* SDK 23, add_text: a mod's own text under its key, for the game's UI where it takes a text id (a tab bar's labels). */
static uint32_t ApiAddText(HfMod* mod, const char* key, const char* text)
{
    if (mod == NULL || key == NULL || key[0] == 0 || text == NULL || text[0] == 0) { ApiLog(mod, "add_text: it needs a key and a text"); return 0; }
    char full[256];
    if (snprintf(full, sizeof full, "%s/text/%s", mod->id, key) >= (int)sizeof full) { ApiLog(mod, "add_text(%s): the key is too long", key); return 0; }
    uint32_t id = (uint32_t)(Murmur64A(full, strlen(full)) >> 32) ^ 0x31;
    if (id == 0) id = 0x31;
    AcquireSRWLockExclusive(&g_apiTextLock);
    const char* why = ApiTextSet(mod, id, text);
    ReleaseSRWLockExclusive(&g_apiTextLock);
    if (why) { ApiLog(mod, "add_text(%s): refused: %s", key, why); return 0; }
    return id;
}

/* SDK 23, set_text: the game's own text id answered with the mod's text from now on, in every language (a label, a
 * tip, a description the game already shows). The same table as add_text's, so the same room. 0 done, 1 refused. */
static int ApiSetText(HfMod* mod, uint32_t id, const char* text)
{
    if (mod == NULL || id == 0 || text == NULL || text[0] == 0) { ApiLog(mod, "set_text: it needs a text id and a text"); return 1; }
    AcquireSRWLockExclusive(&g_apiTextLock);
    const char* why = ApiTextSet(mod, id, text);
    ReleaseSRWLockExclusive(&g_apiTextLock);
    if (why) { ApiLog(mod, "set_text(%08x): refused: %s", id, why); return 1; }
    return 0;
}

/* add_text's texts need the engine's text slot too, also in a session where no weapon, stratagem, warbond or
 * difficulty placed it. From the watch thread once the game is loaded, until the slot is placed. */
static void ApiTextsInstall(void)
{
    if (g_textHooked || g_apiTextCount == 0) return;
    if (g_game == 0) g_game = ApiModuleBase("game.dll", NULL);
    HookText();
}
