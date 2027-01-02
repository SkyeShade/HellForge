/* Attachment cap probe (in-game test only, never shipped; tests/in-game/attachment-cap*.json): room for 4,096 attachments.
 * Adds 4,096 (or HELLFORGE_CAP_PROBE_COUNT: 4,095, or 4,097 of which one must be refused) on 80 AR-23 Liberator copies,
 * 51 or 52 on each. All are copies of a Liberator magazine but the last, a copy of its drum, which looks unlike them on
 * the gun. hellforge-data.json builds the copies' models (a copy naming a unit no data provides has no model).
 * On the ship, the game's own item and delta lookups must find the 1st, 1,024th, 1,025th and last, and the game's package
 * map must give the 1st and the last their base's package. */
/* The probe then makes the last one's weapon the primary, as the armory leaves it, and picks the last one with
 * set_item_pick. Game build 25480438:
 *   - the profile [game + 0x347CDD8]: the primary's loadout id at +0x40 (native/mod-loader/loadout_scrub.c)
 *   - the customization records [game + 0x347CEF8] + 0x178A4EC (native/mod-loader/item_picks.c): a weapon with none gets
 *     one of kind 0, a primary, as the game sends only those picks to the other players
 *   - PlayerHistory [game + 0x347CE50]: one record a player, its loadout at +0x38 (the primary at +0, ten slot numbers at
 *     +4, their option ids at +0x2C; 0x1751632 fills them from the profile and the record) */
/* In co-op both machines run this probe. The one with the higher peer id changes to the magazine 80 before the last, on
 * the same weapon, so the two guns differ; each then reads the other player's loadout out of its own game.
 * In the mission, the Helldiver must hold the weapon, and the equipped sets the game builds (0x1366E50: {u32 count,
 * u64 add_path[]}) are logged by player. "PROBE <check> ok" or "PROBE <check> FAIL <why>" per check. */
#define WIN32_LEAN_AND_MEAN
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "hellforge_mod.h"

#define ROOM 4096u /* native/mod-loader/registry.c ATT_MAX */
#define MOST (ROOM + 1u)
#define WEAPONS 80u
#define MAGAZINE 0xDF7E8E38u /* a Liberator magazine (slot 5) */
#define DRUM 0xDF4F1322u     /* "Rifle 5,5x50mm. Drum", the Liberator's drum (slot 5) */
#define MAGAZINE_SLOT 5u

#define PROFILE 0x347CDD8u
#define PROGRESSION 0x347CEF8u
#define RECORDS 0x178A4ECu
#define RECORD 0x94u
#define RECORD_COUNT 512u
#define HISTORY 0x347CE50u
#define PEER 0x347CEF0u
#define HISTORY_RECORDS 0x2D200u
#define HISTORY_RECORD 0x1690u
#define HISTORY_LOADOUT 0x38u
#define EQUIPPED 0x1366E50u
#define ITEM_PACKAGES 0x3799810u /* hash_lookup: add_path -> package (native/mod-loader/patterns.c PAT_PACKAGES) */

#define LOOK_FRAMES 60 /* between two looks at the loadouts */
#define PICKS 10       /* tries before the pick counts as failed */

/* The bytes this probe reads its layout from (game.dll 25480438). */
static const struct { uint32_t rva; const char* code; } kPins[] = {
    {0x14939A1u, "48 8B 2D 50 95 FE 01 33 C0 4C 8D 85 EC A4 78 01 49 8B C8 39 11 74 20 FF C0 48 81 C1 94 00 00 00 3D 00 02 00 00"},
    {0x17516E1u, "49 63 50 08"},                            /* the record's template */
    {0x1751632u, "41 8B 4E 40 89 0B 41 8B 46 44 89 43 60"}, /* the profile's primary into the loadout's */
    {0x1366FA0u, "8B 4E 04 8D 41 FF 83 F8 08 77 28 C6 44 0D 37 01 8B 4E 2C 85 C9 74 1C E8"}, /* a slot at +4, its id at +0x2C */
    {EQUIPPED, "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 4C 89 74 24 20 55 48 8D 6C 24 A9 48 81 EC 90 00 00 00"},
};

static HfMod* g_mod;
static const HfApi* hf;
#define LOG(...) hf->log(g_mod, __VA_ARGS__)
static uint32_t g_count = ROOM, g_last, g_weapon; /* how many to add; the last one with room, by index; its weapon */
static uint32_t g_weapons[WEAPONS], g_ids[MOST];
static uint64_t g_paths[MOST], g_entity;
static int g_proven, g_found, g_picks, g_held, g_inMission, g_frame, g_otherOk;
static uint32_t g_shown;        /* the attachment the local loadout was last seen with */
static uint64_t g_otherLoadout; /* the other player's primary and magazine, as last logged */
static uint64_t g_me, g_other;  /* peer ids, 0 for none */
static volatile LONG g_builds, g_built, g_otherBuilt;

typedef uint32_t* (*EquippedFn)(void* system, int64_t peer, int64_t weapon);
static EquippedFn g_equipped;

static uintptr_t Pointer(uintptr_t at) { uintptr_t v = 0; return at != 0 && hf->read(at, &v, 8) == 0 ? v : 0; }
static uint32_t U32(uintptr_t at) { uint32_t v = 0; return at != 0 && hf->read(at, &v, 4) == 0 ? v : 0xFFFFFFFFu; }

/* Finds the local player's loadout in PlayerHistory and another player's (0: none); sets g_me and g_other. */
static void Loadouts(uintptr_t game, uintptr_t* mine, uintptr_t* others)
{
    uintptr_t history = Pointer(game + HISTORY), peer = Pointer(game + PEER);
    uint64_t other = 0;
    *mine = *others = 0;
    g_me = peer != 0 ? Pointer(peer + 0xB398) : 0;
    uint32_t records = history != 0 && g_me != 0 ? U32(history + HISTORY_RECORDS) : 0;
    for (uint32_t r = 0; r < records && r < 32; r++)
    {
        uintptr_t record = history + (uintptr_t)r * HISTORY_RECORD;
        uint64_t id = Pointer(record);
        if (id == g_me) *mine = record + HISTORY_LOADOUT;
        else if (id != 0) { other = id; *others = record + HISTORY_LOADOUT; }
    }
    g_other = other;
}

/* A loadout's magazine: the option id beside slot number 5, or 0. */
static uint32_t Magazine(uintptr_t loadout)
{
    for (uint32_t k = 0; loadout != 0 && k < 10; k++)
        if (U32(loadout + 4 + 4u * k) == MAGAZINE_SLOT) return U32(loadout + 0x2C + 4u * k);
    return 0;
}

/* The attachment a player carries, by index: the last, or in co-op the one 80 before it for the higher peer id. */
static uint32_t Carried(uint64_t peer, uint64_t other) { return other != 0 && peer > other ? g_last - WEAPONS : g_last; }

/* The package the game's hash_lookup map gives an add_path, or 0 (0xFD25A0's probe). */
static uint64_t PackageOf(uintptr_t game, uint64_t key)
{
    uintptr_t entries = Pointer(game + ITEM_PACKAGES);
    uint32_t count = U32(game + ITEM_PACKAGES + 8), multiplier = U32(game + ITEM_PACKAGES + 0x18);
    uint64_t empty = 0;
    if (entries == 0 || count == 0 || (count & (count - 1)) || hf->read(game + ITEM_PACKAGES + 0x10, &empty, 8)) return 0;
    for (uint32_t i = 0; i < count; i++)
    {
        uint64_t entry[2];
        if (hf->read(entries + 16u * ((i + (uint64_t)multiplier * key) & (count - 1)), entry, 16)) return 0;
        if (entry[0] == key) return entry[1];
        if (entry[0] == empty) return 0;
    }
    return 0;
}

/* The game's equipped set for a player's weapon, watched for the add_path of the attachment that player carries. */
static uint32_t* EquippedDetour(void* system, int64_t peer, int64_t weapon)
{
    uint32_t* set = g_equipped(system, peer, weapon);
    if (set == NULL || !g_inMission) return set;
    int mine = (uint64_t)peer == g_me, has = 0;
    uint32_t count = set[0], carried = Carried((uint64_t)peer, mine ? g_other : g_me);
    const char* who = mine ? "this player" : "another player";
    char line[256] = "";
    for (uint32_t i = 0; i < count && i < 10; i++)
    {
        uint64_t path;
        memcpy(&path, (const uint8_t*)set + 8 + 8u * i, 8);
        has |= path == g_paths[carried];
        snprintf(line + strlen(line), sizeof line - strlen(line), " %016llx", (unsigned long long)path);
    }
    if (InterlockedIncrement(&g_builds) <= 16) LOG("PROBE equipped set of %s's %016llx: %u path(s):%s", who, (unsigned long long)weapon, count, line);
    if (has && InterlockedExchange(mine ? &g_built : &g_otherBuilt, 1) == 0)
        LOG("PROBE built ok: %s's weapon %016llx is built with attachment %u (%08x)", who, (unsigned long long)weapon, carried + 1, g_ids[carried]);
    return set;
}

static void GameLoaded(HfMod* mod, HfEvent event, void* user)
{
    (void)event; (void)user;
    uintptr_t game = hf->module_base("game.dll", NULL);
    if (game == 0) { LOG("PROBE pins FAIL no game.dll"); return; }
    for (size_t i = 0; i < sizeof kPins / sizeof kPins[0]; i++)
        if (!hf->code_matches(game + kPins[i].rva, kPins[i].code)) { LOG("PROBE pins FAIL game.dll+0x%X is not the reviewed code", kPins[i].rva); return; }
    if (hf->hook(mod, game + EQUIPPED, (void*)EquippedDetour, (void**)&g_equipped) != 0) { LOG("PROBE hook FAIL the equipped set builder is not hooked"); return; }
    g_proven = 1;
    LOG("PROBE pins ok: the loadout, the customization records and the equipped set builder read as reviewed");
}

/* An item's add_path through the game's own lookup, or 0 while the game has no such item. */
static uint64_t ItemPath(HfFn_AttachmentItemById item, uint32_t wanted)
{
    const uint8_t* row = item(wanted);
    uint32_t id = 0;
    uint64_t path = 0;
    return row != NULL && !hf->read((uintptr_t)row + 8, &id, 4) && id == wanted && !hf->read((uintptr_t)row + 0x20, &path, 8) ? path : 0;
}

/* The 1st's and the last's package against their bases', in the game's package map. */
static void Packages(uintptr_t game, HfFn_AttachmentItemById item)
{
    uint64_t magazine = PackageOf(game, ItemPath(item, MAGAZINE)), drum = PackageOf(game, ItemPath(item, DRUM));
    uint64_t first = PackageOf(game, g_paths[0]), last = PackageOf(game, g_paths[g_last]);
    LOG("PROBE packages %s: the magazine's %016llx, the 1st attachment's %016llx; the drum's %016llx, the last one's %016llx",
        magazine != 0 && first == magazine && drum != 0 && last == drum ? "ok" : "FAIL", (unsigned long long)magazine,
        (unsigned long long)first, (unsigned long long)drum, (unsigned long long)last);
}

/* The 1st, 1,024th, 1,025th and last through the game's own lookups: 1 all found, 0 not in yet, -1 failed (logged). */
static int Lookups(uintptr_t game)
{
    HfFn_AttachmentItemById item = hf_fn_AttachmentItemById(g_mod);
    HfFn_EntityDelta delta = hf_fn_EntityDelta(g_mod);
    if (item == NULL || delta == NULL) { LOG("PROBE lookup FAIL the game's lookups are not mapped"); return -1; }
    const uint32_t probes[] = {0, 1023, 1024, g_last};
    for (size_t k = 0; k < sizeof probes / sizeof probes[0]; k++)
    {
        uint32_t i = probes[k];
        uint64_t path = ItemPath(item, g_ids[i]);
        if (path == 0) return 0;
        if (path != g_paths[i]) { LOG("PROBE lookup FAIL attachment %u (%08x) has add_path %016llx", i + 1, g_ids[i], (unsigned long long)path); return -1; }
        if (delta(path) == NULL) { LOG("PROBE lookup FAIL attachment %u (%08x) has no entity deltas", i + 1, g_ids[i]); return -1; }
    }
    LOG("PROBE lookup ok: attachments 1, 1024, 1025 and %u (%08x) are the game's items, with entity deltas", g_last + 1, g_ids[g_last]);
    Packages(game, item);
    return 1;
}

/* The weapon's customization record, a new one of kind 0 (a primary) when it has none; 0 when none is free. */
static uintptr_t CustomizationRecord(uintptr_t progression)
{
    uintptr_t records = progression + RECORDS, unused = 0;
    for (uint32_t r = 0; r < RECORD_COUNT; r++)
    {
        uint32_t id = U32(records + (uintptr_t)r * RECORD);
        if (id == g_weapon) return records + (uintptr_t)r * RECORD;
        if (id == 0 && unused == 0) unused = records + (uintptr_t)r * RECORD;
    }
    uint32_t made[3] = {g_weapon, 0, 0}; /* the weapon, its kind and its template */
    return unused != 0 && hf->write(unused, made, sizeof made) == 0 ? unused : 0;
}

/* Makes the weapon the primary and asks for the attachment in its magazine slot; the game stores and sends it a frame
 * later. */
static void Pick(uintptr_t game, uintptr_t loadout, uint32_t attachment)
{
    uintptr_t profile = Pointer(game + PROFILE), record = CustomizationRecord(Pointer(game + PROGRESSION));
    if (record == 0 || profile == 0 || hf->write(profile + 0x40, &g_weapon, 4) || hf->write(loadout, &g_weapon, 4))
    { LOG("PROBE pick FAIL no customization record is free, or the primary could not be written"); g_picks = PICKS + 1; return; }
    int refused = hf->set_item_pick(g_mod, g_weapon, MAGAZINE_SLOT, g_ids[attachment]);
    LOG("PROBE pick %s: attachment %u on %08x, its record of kind %u (the game sends kinds 0 and 1 to the other players)", refused ? "refused" : "asked",
        attachment + 1, g_weapon, U32(record + 4));
}

/* The local player's loadout: the wanted attachment in it, or picked again (joining a friend's ship may rewrite it). */
static void Mine(uintptr_t game, uintptr_t loadout)
{
    uint32_t wanted = Carried(g_me, g_other), id = g_ids[wanted];
    if (U32(loadout) == g_weapon && Magazine(loadout) == id && hf->item_pick(g_mod, g_weapon, MAGAZINE_SLOT) == id)
    {
        if (g_shown != id) LOG("PROBE loadout ok: primary %08x with attachment %u (%08x)", g_weapon, wanted + 1, id);
        g_shown = id;
        g_picks = 0;
    }
    else if (g_picks < PICKS) { g_picks++; Pick(game, loadout, wanted); }
    else if (g_picks == PICKS)
    {
        g_picks++;
        LOG("PROBE loadout FAIL primary %08x with magazine %08x, wanted attachment %u (%08x) on %08x", U32(loadout), Magazine(loadout), wanted + 1, id, g_weapon);
    }
}

/* The other player's loadout, as this machine's game has it; logged when it changes. */
static void Others(uintptr_t loadout)
{
    uint32_t wanted = Carried(g_other, g_me), primary = U32(loadout), magazine = Magazine(loadout);
    uint64_t now = (uint64_t)primary << 32 | magazine;
    if (now == g_otherLoadout) return;
    g_otherLoadout = now;
    g_otherOk = primary == g_weapon && magazine == g_ids[wanted];
    LOG("PROBE other player %s: primary %08x with magazine %08x (wanted: attachment %u, %08x, on %08x)", g_otherOk ? "ok" : "not yet", primary, magazine,
        wanted + 1, g_ids[wanted], g_weapon);
}

/* On the ship, logged in: the lookups (again each frame until the loader's block is in), then the loadouts. */
static void Tick(HfMod* mod, float dt, void* user)
{
    (void)mod; (void)dt; (void)user;
    if (!g_proven || g_found < 0 || hf->game_state(g_mod) != HF_STATE_SHIP) return;
    uintptr_t game = hf->module_base("game.dll", NULL), manager = Pointer(game + PROGRESSION), mine, others;
    if (manager == 0 || U32(manager + 0xDDCF8) != 12) return; /* the login (loadout_scrub.c) */
    if (g_found == 0) g_found = Lookups(game);
    if (g_found <= 0 || g_frame++ % LOOK_FRAMES != 0) return;
    Loadouts(game, &mine, &others);
    if (mine != 0) Mine(game, mine);
    if (others != 0) Others(others);
}

static void MissionStarted(HfMod* mod, const HfStateEvent* state, void* user)
{
    (void)mod; (void)state; (void)user;
    uintptr_t game = hf->module_base("game.dll", NULL), mine, others;
    if (g_found == 0) LOG("PROBE lookup FAIL the attachments were not found before the mission");
    Loadouts(game, &mine, &others);
    LOG("PROBE mission started: primary %08x, magazine %08x%s", U32(mine), Magazine(mine), g_shown ? "" : " FAIL without the loadout set");
    if (others != 0) Others(others);
    if (others != 0 && !g_otherOk) LOG("PROBE other player FAIL this game does not have the attachment they carry");
    g_inMission = 1;
}

static void MissionEnded(HfMod* mod, const HfStateEvent* state, void* user)
{
    (void)mod; (void)state; (void)user;
    if (!g_inMission) return;
    g_inMission = 0;
    LOG("PROBE mission ended: %ld equipped set(s) built; this player's attachment in one: %s; another player's: %s; the weapon held: %s", (long)g_builds,
        g_built ? "yes" : "no (check by hand)", g_otherBuilt ? "yes" : "no", g_held ? "yes" : "FAIL no");
}

static void Weapon(HfMod* mod, const HfWeaponEvent* w, void* user)
{
    (void)mod; (void)user;
    if (!g_inMission || w->resource == 0) return;
    if (w->resource == g_entity && !g_held) { g_held = 1; LOG("PROBE holds ok: the weapon of attachment %u (%016llx)", g_last + 1, (unsigned long long)w->resource); }
    else if (w->resource != g_entity) LOG("PROBE holds %016llx (selection %u)", (unsigned long long)w->resource, w->selection);
}

static void EntitiesReady(HfMod* mod, HfEvent event, void* user)
{
    (void)mod; (void)event; (void)user;
    g_entity = hf->weapon_entity(g_weapon);
}

/* The 80 Liberator copies; returns how many went in. */
static uint32_t AddWeapons(HfMod* mod)
{
    static char units[WEAPONS][64], names[WEAPONS][32];
    uint32_t added = 0;
    for (uint32_t w = 0; w < WEAPONS; w++)
    {
        snprintf(units[w], sizeof units[w], "hellforge/attachment_cap_probe/liberator_%u", w);
        snprintf(names[w], sizeof names[w], "Cap Liberator %u", w + 1);
        HfWeapon copy = {.size = sizeof copy};
        copy.base = HF_ITEM_AR23_LIBERATOR;
        copy.unit = units[w];
        copy.designation = "AR-23C";
        copy.name = names[w];
        g_weapons[w] = hf->add_weapon(mod, &copy);
        added += g_weapons[w] != 0;
    }
    return added;
}

static uint32_t AddAttachment(HfMod* mod, uint32_t i)
{
    char name[64], text[32], key[96];
    snprintf(name, sizeof name, "hellforge/attachment_cap_probe/magazine_%04u", i + 1);
    snprintf(text, sizeof text, "Cap %s %u", i == g_last ? "Drum" : "Magazine", i + 1);
    snprintf(key, sizeof key, "hellforge/attachment/%s", name);
    HfAttachment made = {.size = sizeof made};
    made.base = i == g_last ? DRUM : MAGAZINE;
    made.name = name;
    made.name_text = text;
    made.weapons = &g_weapons[i % WEAPONS];
    made.weapon_count = 1;
    g_ids[i] = hf->add_attachment(mod, &made);
    g_paths[i] = hf->resource_hash(key); /* the loader's add_path for an attachment without a unit of its own */
    return g_ids[i] != 0;
}

/* All the attachments, timed: what they add to the game's start. */
static void AddAttachments(HfMod* mod)
{
    LARGE_INTEGER from, to, second;
    uint32_t added = 0;
    QueryPerformanceFrequency(&second);
    QueryPerformanceCounter(&from);
    for (uint32_t i = 0; i < g_count; i++) added += AddAttachment(mod, i);
    QueryPerformanceCounter(&to);
    int whole = added == g_last + 1 && g_ids[g_last] != 0; /* only what is past the room was refused */
    LOG("PROBE added %s: %u attachments on %u weapons, %u refused, in %.1f ms", whole ? "ok" : "FAIL", added, WEAPONS, g_count - added,
        (double)(to.QuadPart - from.QuadPart) * 1000.0 / (double)second.QuadPart);
}

HF_MOD_EXPORT int hellforge_mod_init(const HfApi* api, HfMod* mod)
{
    hf = api;
    g_mod = mod;
    if (api->version < 23 || api->size < offsetof(HfApi, set_item_pick) + sizeof(void*))
    { api->log(mod, "PROBE sdk FAIL the loader is SDK %u", api->version); return 1; }
    LOG("PROBE sdk ok (SDK %u)", api->version);
    char asked[16];
    if (GetEnvironmentVariableA("HELLFORGE_CAP_PROBE_COUNT", asked, sizeof asked)) g_count = strtoul(asked, NULL, 10);
    if (g_count <= 1024 || g_count > MOST) { LOG("PROBE count FAIL %u: it takes 1025 to %u", g_count, MOST); return 0; }
    g_last = (g_count < ROOM ? g_count : ROOM) - 1;
    uint32_t weapons = AddWeapons(mod);
    if (weapons != WEAPONS) { LOG("PROBE weapons FAIL %u of %u (%s)", weapons, WEAPONS, api->last_log(mod)); return 0; }
    g_weapon = g_weapons[g_last % WEAPONS];
    AddAttachments(mod);
    api->on(mod, HF_EVENT_GAME_LOADED, GameLoaded, NULL);
    api->on(mod, HF_EVENT_ENTITIES_READY, EntitiesReady, NULL);
    LOG(hf_on_game_thread(mod, Tick, NULL) == 0 ? "PROBE game_thread ok" : "PROBE game_thread FAIL refused"); /* the hf_ wrapper: 0 on success */
    hf_on_mission_start(mod, MissionStarted, NULL, 0);
    hf_on_mission_end(mod, MissionEnded, NULL, 0);
    hf_on_weapon(mod, Weapon, NULL, 0);
    return 0;
}
