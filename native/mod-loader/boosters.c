/* New boosters (SDK 21, docs/modding/content.md "Boosters"): rows of their own in the game's BoosterSettings table, under
 * Booster values 22 to 31. Included by hellforge_modloader.c, after stats.c (the table, stats-tables.c) and before
 * fields.c (content and find).
 *
 * The table (build 25480438; research custom-boosters): static data at game.dll + 0x32FDA90, 21 rows of 0x38 bytes by
 * value (0 None .. 20). The next object starts right after it, so HellForge moves it to a 32-row copy:
 *   +0x00 id: the booster's catalogue item (itemId = mixId, progressionCategory 5); every id -> value lookup searches it
 *   +0x04 the StratagemType it grants, +0x08 tuning (read from the vanilla rows by fixed address), +0x0C enabled
 *   (0 hides it from the picker), +0x10 / +0x14 name text ids, +0x18 description text id, +0x20 icon sprite,
 *   +0x30 how the description shows the tuning (0 not at all), +0x34 a package loaded while a player holds it.
 *   117 instructions address it (booster_sites.h), 82 bounds of 21 (one of 19) grow to 32 (30). 21 stays the game's
 *   "no booster" and its host's refusal, so value 21 is an empty row and mods' values start at 22.
 *   A player's pick travels as its value in 5 bits (rpc_request_booster, the loadout record): 32 values in all.
 * The host checks a pick (no value past the table, none another player holds) and every machine evaluates
 * IsBoosterActive (0x856D40) on the replicated records, so all players need the same mods (the modlist gate). */

typedef struct BoosterSite { uint32_t rva; uint8_t dispAt, size, rip; uint16_t offset; } BoosterSite;
#include "booster_sites.h"

#define BST_SENTINEL 21u /* the game's "no booster"; its row stays empty */
#define BST_FIRST 22u
#define BST_ROWS 32u     /* what 5 bits carry */
#define BST_MAX_NEW (BST_ROWS - BST_FIRST)
#define BST_ENABLED 0x0Cu
#define BST_TITLE 0x10u
#define BST_NAME 0x14u
#define BST_DESCRIPTION 0x18u
#define BST_ICON 0x20u
#define BST_NUMBER 0x30u
#define BST_GRANTS 0x04u
#define BST_PACKAGE 0x34u
#define BST_ACTIVE 0x856D40u

typedef struct Booster
{
    HfMod* mod;
    char name[192], title[96];
    uint32_t base, value, id, flags;
    uint32_t text[2]; /* title, description (0: the base's) */
    uint64_t icon;
} Booster;

static Booster g_boosters[BST_MAX_NEW];
static uint32_t g_boosterCount;
static int g_boosterState; /* 0 waiting, 1 installed, -1 refused */
static uint8_t (*g_boosterActive)(uint64_t unused, uint32_t booster);

/* 1 (logged) when the booster cannot be added: too late, too many, no vanilla base, a taken name or id. */
static int BoosterRefused(HfMod* mod, const HfBooster* def, const char* name, uint32_t id)
{
    if (g_boosterState != 0 || g_fired[HF_EVENT_GAME_LOADED]) { ApiLog(mod, "add_booster(%s): too late; call it from hellforge_mod_init", name); return 1; }
    if (g_boosterCount >= BST_MAX_NEW) { ApiLog(mod, "add_booster(%s): mods added %u boosters already (the game sends a booster in 5 bits)", name, BST_MAX_NEW); return 1; }
    if (def->base == 0 || def->base >= BOOSTER_ROWS) { ApiLog(mod, "add_booster(%s): base %u is not a vanilla booster (1 .. 20)", name, def->base); return 1; }
    if (def->flags & ~HF_BOOSTER_BASE_EFFECT) { ApiLog(mod, "add_booster(%s): flags take HF_BOOSTER_... only", name); return 1; }
    for (uint32_t i = 0; i < BOOSTER_ROWS; i++)
        if (kBoosterIds[i] == id) { ApiLog(mod, "add_booster(%s): its name hashes to a game booster's id; choose another", name); return 1; }
    for (uint32_t i = 0; i < g_boosterCount; i++)
        if (g_boosters[i].id == id || strcmp(g_boosters[i].name, name) == 0) { ApiLog(mod, "add_booster(%s): already added by %s", name, g_boosters[i].mod->id); return 1; }
    return 0;
}

static uint32_t ApiAddBooster(HfMod* mod, const HfBooster* def)
{
    if (mod == NULL || def == NULL || def->size < offsetof(HfBooster, flags) + sizeof def->flags) { ApiLog(mod, "add_booster: no booster, or its size is not set (HfBooster b = {sizeof b})"); return 0; }
    char identity[256];
    const char* name = Identity(mod, def->name, identity, sizeof identity);
    if (name == NULL || name[0] == 0 || strlen(name) >= sizeof g_boosters[0].name) { ApiLog(mod, "add_booster: it needs a name (under 192 bytes)"); return 0; }
    uint32_t id = (uint32_t)(Murmur64A(name, strlen(name)) >> 32);
    if (id == 0) { ApiLog(mod, "add_booster(%s): its name hashes to 0; choose another", name); return 0; }
    if (BoosterRefused(mod, def, name, id)) return 0;
    Booster b = {0};
    b.mod = mod;
    snprintf(b.name, sizeof b.name, "%s", name);
    if (def->title != NULL) snprintf(b.title, sizeof b.title, "%s", def->title);
    b.base = def->base;
    b.id = id;
    b.flags = def->flags;
    b.icon = def->icon;
    char key[256];
    snprintf(key, sizeof key, "%s#text", name);
    b.text[0] = AddText(def->title, key, 0x15);
    b.text[1] = AddText(def->description, key, 0x16);
    b.value = BST_FIRST + g_boosterCount;
    g_boosters[g_boosterCount] = b;
    MemoryBarrier(); /* the entry is whole before the count shows it */
    g_boosterCount++;
    ApiLog(mod, "adding booster %s as value %u (item %08x): a copy of booster %u%s", b.name, b.value, b.id, b.base,
        b.flags & HF_BOOSTER_BASE_EFFECT ? " with its effect" : "");
    WriteRegisteredItems();
    return b.value;
}

/* A new booster's row: its base's, with its own id, text and icon. Without HF_BOOSTER_BASE_EFFECT it grants no stratagem
 * and loads no package, which are the base's effect as much as its code is. */
static void BoosterNewRow(const Booster* b, uint8_t* row, const uint8_t* base)
{
    memcpy(row, base, BOOSTER_ROW);
    memcpy(row, &b->id, 4);
    row[BST_ENABLED] = 1;
    if (b->text[0] != 0) { memcpy(row + BST_TITLE, &b->text[0], 4); memcpy(row + BST_NAME, &b->text[0], 4); }
    if (b->text[1] != 0) { uint32_t none = 0; memcpy(row + BST_DESCRIPTION, &b->text[1], 4); memcpy(row + BST_NUMBER, &none, 4); }
    if (b->icon != 0) memcpy(row + BST_ICON, &b->icon, 8);
    if (!(b->flags & HF_BOOSTER_BASE_EFFECT)) memset(row + BST_GRANTS, 0, 4), memset(row + BST_PACKAGE, 0, 4);
}

/* Whether IsBoosterActive's code is the reviewed one (mappings/functions.json). */
static int BoosterActiveReviewed(uintptr_t game)
{
    for (size_t i = 0; i < sizeof kSdkFunctions / sizeof kSdkFunctions[0]; i++)
        if (!strcmp(kSdkFunctions[i].name, "IsBoosterActive")) return ApiCodeMatches(game + kSdkFunctions[i].rva, kSdkFunctions[i].code);
    return 0;
}

static int32_t BoosterDisplacement(uintptr_t table, uintptr_t game, const BoosterSite* s)
{
    uintptr_t target = table + s->offset;
    return (int32_t)(int64_t)(target - (s->rip ? game + s->rva + s->size : game));
}

/* NULL when every instruction and bound reads as reviewed, else why not. */
static const char* BoosterSitesFailed(uintptr_t game)
{
    for (size_t i = 0; i < sizeof kBoosterSites / sizeof kBoosterSites[0]; i++)
    {
        int32_t disp;
        if (SafeRead(game + kBoosterSites[i].rva + kBoosterSites[i].dispAt, &disp, 4) ||
            disp != BoosterDisplacement(game + BOOSTER_TABLE, game, &kBoosterSites[i]))
            return "an instruction addressing the booster table is not the reviewed one";
    }
    for (size_t i = 0; i < sizeof kBoosterBounds / sizeof kBoosterBounds[0]; i++)
    {
        uint8_t bound;
        if (kBoosterBounds[i].width != 1 || SafeRead(game + kBoosterBounds[i].rva + kBoosterBounds[i].immAt, &bound, 1) ||
            bound != kBoosterBounds[i].value)
            return "a bound of the booster table is not the reviewed one";
    }
    return NULL;
}

/* IsBoosterActive with each base whose copy brings its effect: a base counts as active while such a copy is. The copy's
 * own check runs through the game's, so its rules (the game modes without boosters) stay. */
static uint8_t BoosterActiveDetour(uint64_t unused, uint32_t booster)
{
    uint8_t on = g_boosterActive(unused, booster);
    if (on || booster == 0 || booster >= BOOSTER_ROWS) return on;
    for (uint32_t i = 0; i < g_boosterCount; i++)
        if (g_boosters[i].base == booster && (g_boosters[i].flags & HF_BOOSTER_BASE_EFFECT) && g_boosterActive(unused, g_boosters[i].value)) return 1;
    return 0;
}

static int RefuseBoosters(const char* why)
{
    g_boosterState = -1;
    Note("boosters: no booster added (%s)", why);
    for (uint32_t i = 0; i < g_boosterCount; i++) ApiLog(g_boosters[i].mod, "booster %s not added: %s", g_boosters[i].name, why);
    return 1;
}

/* The moved table: the vanilla rows, the empty sentinel row and the mods' rows. NULL, and why not. */
static uint8_t* BoosterList(uintptr_t game, uintptr_t vanilla, const char** why)
{
    uint8_t* table = AllocateNearGame(game, (size_t)BST_ROWS * BOOSTER_ROW);
    *why = "no memory within 2 GB of game.dll for the moved table";
    if (table == NULL) return NULL;
    memset(table, 0, (size_t)BST_ROWS * BOOSTER_ROW);
    *why = "the booster table is unreadable";
    if (SafeRead(vanilla, table, (size_t)BOOSTER_ROWS * BOOSTER_ROW)) return NULL;
    for (uint32_t i = 0; i < g_boosterCount; i++)
        BoosterNewRow(&g_boosters[i], table + (size_t)g_boosters[i].value * BOOSTER_ROW, table + (size_t)g_boosters[i].base * BOOSTER_ROW);
    return table;
}

/* The game onto the moved table: the instructions, then the bounds (no code reads a new value before its instructions
 * read the new table), then the base effects. NULL, or why not. */
static const char* BoosterSwitch(uintptr_t game, uint8_t* table)
{
    for (size_t i = 0; i < sizeof kBoosterSites / sizeof kBoosterSites[0]; i++)
    {
        int32_t disp = BoosterDisplacement((uintptr_t)table, game, &kBoosterSites[i]);
        if (ApiWrite(game + kBoosterSites[i].rva + kBoosterSites[i].dispAt, &disp, 4))
        {
            /* the vanilla rows read the same through both copies, so a half-moved table only lacks the new rows */
            Note("boosters: could not rewrite the instruction at 0x%x; %zu of %zu moved", kBoosterSites[i].rva, i, sizeof kBoosterSites / sizeof kBoosterSites[0]);
            return "an instruction could not be rewritten";
        }
    }
    g_boosterRowsUsed = BST_FIRST + g_boosterCount;
    MemoryBarrier(); /* the rows in use before the table that has them */
    g_boosterMoved = table;
    for (size_t i = 0; i < sizeof kBoosterBounds / sizeof kBoosterBounds[0]; i++)
    {
        uint8_t bound = (uint8_t)(kBoosterBounds[i].value + BST_ROWS - BOOSTER_ROWS);
        if (ApiWrite(game + kBoosterBounds[i].rva + kBoosterBounds[i].immAt, &bound, 1)) return "could not raise the bounds";
    }
    int effects = 0;
    for (uint32_t i = 0; i < g_boosterCount; i++) effects |= (g_boosters[i].flags & HF_BOOSTER_BASE_EFFECT) != 0;
    if (effects && (!BoosterActiveReviewed(game) ||
        LoaderHook("IsBoosterActive", game + BST_ACTIVE, (void*)BoosterActiveDetour, (void**)&g_boosterActive)))
        Note("boosters: IsBoosterActive is not the reviewed one; copies bring no base effect");
    return NULL;
}

/* The move on game.dll at game (the native fixture's image too); 1 once done or refused. */
static int InstallBoostersAt(uintptr_t game)
{
    if (strcmp(g_build, "25480438")) return RefuseBoosters("the game build is not the reviewed one");
    uintptr_t vanilla = game + BOOSTER_TABLE;
    const char* why = BoosterSitesFailed(game);
    if (why != NULL) return RefuseBoosters(why);
    uint8_t* table = BoosterList(game, vanilla, &why);
    if (table == NULL || (why = BoosterSwitch(game, table)) != NULL) return RefuseBoosters(why);
    g_boosterState = 1;
    Note("boosters: the table moved to 0x%llx (%zu instructions, %zu bounds raised) with %u new booster(s)", (unsigned long long)(uintptr_t)table,
        sizeof kBoosterSites / sizeof kBoosterSites[0], sizeof kBoosterBounds / sizeof kBoosterBounds[0], g_boosterCount);
    for (uint32_t i = 0; i < g_boosterCount; i++)
        ApiLog(g_boosters[i].mod, "booster %s is value %u (item %08x)", g_boosters[i].name, g_boosters[i].value, g_boosters[i].id);
    return 1;
}

/* Polled with the stats passes from HF_EVENT_GAME_LOADED until it returns 1: moves the table once its vanilla rows read
 * as reviewed, before the item catalogue arrives (the catalogue keeps a booster item only when a row has its id). */
static int InstallBoosters(void)
{
    if (g_boosterState != 0) return 1;
    if (g_boosterCount == 0) { g_boosterState = 1; return 1; }
    uintptr_t vanilla = BoosterTable();
    return vanilla == 0 ? 0 : InstallBoostersAt(vanilla - BOOSTER_TABLE);
}

/* HfApi.booster_active (SDK 21): the game's IsBoosterActive, once the managers it reads exist. */
static int ApiBoosterActive(HfMod* mod, uint32_t booster)
{
    (void)mod;
    uintptr_t game = g_fired[HF_EVENT_GAME_LOADED] ? ApiModuleBase("game.dll", NULL) : 0;
    if (game == 0 || booster == 0 || booster >= BST_ROWS || !BoosterActiveReviewed(game)) return 0;
    static const uint32_t globals[] = {0x33266A0u, 0x3326938u, 0x33264F8u}; /* GameMode, the war's boosters, CustomizationManager */
    for (size_t i = 0; i < sizeof globals / sizeof globals[0]; i++)
    {
        uint64_t at = 0;
        if (SafeRead(game + globals[i], &at, 8) || at == 0) return 0;
    }
    return ((uint8_t (*)(uint64_t, uint32_t))(game + BST_ACTIVE))(0, booster) != 0;
}

/* Each booster's entry in registered-items.json: its catalogue item and its base's (RegisteredItems.cs copies the base's).
 * A refused set is left out: no row would carry the item. */
static int BoosterItems(char* text, int n, int size, int first)
{
    char mod[6 * 80 + 1], name[6 * 192 + 1];
    for (uint32_t i = 0; g_boosterState != -1 && i < g_boosterCount && n < size - REG_ITEM_ROOM; i++)
    {
        const Booster* b = &g_boosters[i];
        n += snprintf(text + n, size - n, "%s{\"kind\":\"booster\",\"mixId\":%u,\"copyOf\":%u,\"copyOfValue\":%u,\"mod\":\"%s\",\"name\":\"%s\"}",
            first ? "" : ",", b->id, kBoosterIds[b->base], b->base, JsonText(b->mod->id, mod, sizeof mod), JsonText(b->name, name, sizeof name));
        first = 0;
    }
    return n;
}

/* The booster a mod added under this name (its value), or 0. */
static uint64_t BoosterNamed(const char* name)
{
    for (uint32_t i = 0; i < g_boosterCount; i++) if (!strcmp(g_boosters[i].name, name)) return g_boosters[i].value;
    return 0;
}

/* The index-th installed booster a mod added, into *c; 0 past the last, with index taken off for the next kind. */
static int BoosterContent(uint32_t* index, uint32_t size, HfContent* c)
{
    if (g_boosterState != 1) return 0;
    if (*index < g_boosterCount)
    {
        const Booster* b = &g_boosters[*index];
        *c = (HfContent){size, HF_KIND_BOOSTER, b->value, b->base, 0, b->mod->id, b->mod->folder, b->name, b->title[0] ? b->title : NULL, NULL, 0, NULL};
        return 1;
    }
    *index -= g_boosterCount;
    return 0;
}
