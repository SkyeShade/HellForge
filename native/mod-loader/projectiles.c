/* New projectile types (SDK 3, docs/modding/content.md "Projectiles and damage"): copies of vanilla projectile settings under type
 * numbers of their own, so a weapon can fire a projectile no vanilla weapon shares. Data only: the game reads the new
 * row like any other, a weapon fires it because its own record names it (HfWeapon.projectile, registry.c), and its
 * damage is the DamageInfo its row names (+0x3C; damage.c adds new ones). Included by hellforge_modloader.c.
 *
 * The game's projectile list (build 25480438, game.dll 2E2C3B7C...):
 *   game.dll + 0x37C7670  ProjectileType -> settings row: 8-byte pointers, slot 0 empty (type 0 uses a static default
 *              row, +0x37C7560), slots 1..350 pointing at the 272-byte rows of the loaded settings file. Every reader
 *              indexes it with the type and no bound ([game + 0x37C7670 + type*8], or a lea of the base + index).
 *   loader 0x11EC5A0 / unloader 0x11EC760: clear exactly 0xAF8 bytes (351 slots) and fill slots 1..350.
 *   slots 351..353 (+0x37C8168): padding before the next table (slot 354), so the list has room for 3 more types in
 *              place; HellForge moves it instead, as it does the damage and stratagem lists, for up to 512.
 *   66 instructions address the list (projectile_sites.h): 37
 *              indexed loads [image base + type*8 + 0x37C7670] and 29 rip-relative (slot 0, the loader's slot 1 check,
 *              one read of slot 216), among them the leaf GetProjectileInfo 0x11EC7C0 (no .pdata entry; a raw scan of
 *              the code found it). No data in game.dll points into the list.
 *   Two lookups bound the type, cmp type, 351; jae: 0x75A376 (in 0x75A0D0; above it, the function returns null) and
 *              0x1829374 (in 0x1829110; above it, another branch). HellForge raises both to 351 + the new types.
 * Moving it: a block within 2 GB above game.dll (the indexed loads add their displacement to the image base) gets the
 * 351 vanilla pointers and the new rows' pointers, then every site's displacement is rewritten to the block, then the
 * bounds rise. Each site is checked first; any difference moves nothing. The loader clears 351 slots of whichever list
 * its instructions name, so a reload keeps the new slots.
 * The row's +0 is the type: SpawnProjectile stores it in the pool's per-slot type array and every later lookup of the
 * flying shot indexes the list with it, so the new row names its own type and those lookups read it.
 * game.dll's code is decoded in parts after GAME_LOADED, so the pins are checked once the list has loaded, with a grace
 * period for bytes still being decoded (one session saw the bounds undecoded at GAME_LOADED, the next did not). */

#define PRJ_TABLE 0x37C7670u
#define PRJ_VANILLA 351u
#define PRJ_MAX_NEW 1024u /* what 1,024 weapons could each fire: the list is HellForge's own once moved */
/* Co-op: the type travels in network field type 0xCDE01BFB (rpc_fire_single_round_advanced, rpc_add_projectile_to_manager,
 * rpc_sync_reload_state; mappings/rpcs.json), 9 bits from 0. A set past 161 new types widens it to 11 bits (its row's +13,
 * as explosions widen field 248) on every machine, which all run the same mods; a row not as reviewed takes 161. */
#define PRJ_FIELD_HASH 0xCDE01BFBu /* the projectile type's network field type (its name's hash) */
#define PRJ_FIELD_BITS 9u
#define PRJ_FIELD_WIDE 11u
#define PRJ_NARROW_MAX ((1u << PRJ_FIELD_BITS) - PRJ_VANILLA) /* 161: the new types the game's 9 bits carry */
_Static_assert(PRJ_VANILLA + PRJ_MAX_NEW <= 1u << PRJ_FIELD_WIDE, "the types the wide field carries");
#define PRJ_ROW 272u
#define PRJ_DAMAGE_AT 0x3Cu
#define PRJ_VISUAL_AT 0x48u
#define PRJ_IMPACT_AT 0x90u    /* the explosion type of a hit */
#define PRJ_EXPIRY_AT 0x9Cu    /* and of the end of its flight */
#define PRJ_VISUAL_SIZE 0x28u /* +0x48 .. +0x6F: spawn effects and their parameters */
#define PRJ_FLIGHT_AT 0x70u    /* the effect drawing it in flight (the Talon's bolt; the Liberator has none) */
#define PRJ_BOUND_A 0x75A376u  /* 48 3D imm32: cmp rax, 351 */
#define PRJ_BOUND_B 0x1829374u /* 49 81 FE imm32: cmp r14, 351 */
#define PRJ_CLEAR_A 0x11EC61Eu /* 41 B8 F8 0A 00 00: mov r8d, 0xAF8 (the loader's clear) */
#define PRJ_CLEAR_B 0x11EC79Eu /* the unloader's */
#define PRJ_PIN_GRACE_MS 20000u

static const uint8_t kBoundAPin[12] = {0x48, 0x3d, 0x5f, 0x01, 0x00, 0x00, 0x0f, 0x83, 0x1f, 0x01, 0x00, 0x00};
static const uint8_t kBoundBPin[13] = {0x49, 0x81, 0xfe, 0x5f, 0x01, 0x00, 0x00, 0x0f, 0x83, 0xe4, 0x00, 0x00, 0x00};
static const uint8_t kClearPin[6] = {0x41, 0xb8, 0xf8, 0x0a, 0x00, 0x00};

#include "copied_projectile_damage.h"
_Static_assert(PRJ_MAX_NEW == DMG_COPIES, "one private damage row per copied projectile");
typedef struct Projectile
{
    HfMod* mod;
    char name[128];
    uint32_t type, base, damage, visualFrom, impact, expiry;
    uint64_t spawnEffect, flightEffect;
    uint8_t* row; /* HellForge's row, once installed */
    const char* title;
    uint32_t damageSource, damageDefault;
    CopyDamage damageEdit;
    uint32_t damageView[DMG_ROW / 4];
    uint8_t linkView[PRJ_DAMAGE_AT + 4];
} Projectile;

#include "projectile_sites.h"

static Projectile g_projectiles[PRJ_MAX_NEW];
static uint32_t g_projectilesIn; /* the new types that went in (all, or PRJ_NARROW_MAX when the co-op field could not widen) */
static uint32_t g_projectileCount;
static int g_projectileState; /* 0 waiting, 1 installed, -1 refused (the build is not as reviewed) */
static uint8_t* g_projectileTable; /* HellForge's moved list, once installed */

/* The projectile list the game reads now: HellForge's moved copy, else the game's. */
static uintptr_t ProjectileTable(uintptr_t game) { return g_projectileTable != NULL ? (uintptr_t)g_projectileTable : game + PRJ_TABLE; }

/* The first added type of that name a live change does not take out (live_content.c); NULL none. */
static const Projectile* ProjectileNamed(const char* name)
{
    for (uint32_t i = 0; i < g_projectileCount; i++) if (!LiveGone(LC_PROJECTILE, i) && strcmp(g_projectiles[i].name, name) == 0) return &g_projectiles[i];
    return NULL;
}

#define PRJ_TITLE_BYTES 128u
#define PRJ_MAX_TITLES (4u * PRJ_MAX_NEW)
static const char* g_projectileTitles[PRJ_MAX_TITLES];
static uint32_t g_projectileTitleCount;

static uint32_t ProjectileTitleTail(uint32_t lead)
{
    if (lead < 0xC2u) return 0;
    if (lead < 0xE0u) return 1;
    if (lead < 0xF0u) return 2;
    return lead <= 0xF4u ? 3 : 0;
}

/* Decode a multibyte UTF-8 scalar; zero cannot be a valid result. */
static uint32_t ProjectileTitleDecode(uint32_t lead, const unsigned char* text, size_t size, size_t* at)
{
    static const uint32_t minimum[] = {0, 0x80u, 0x800u, 0x10000u};
    uint32_t rest = ProjectileTitleTail(lead);
    if (!rest || rest > size - *at) return 0;
    uint32_t cp = lead & ((1u << (6 - rest)) - 1u);
    for (uint32_t i = 0; i < rest; i++)
    {
        uint32_t next = text[(*at)++];
        if ((next & 0xC0u) != 0x80u) return 0;
        cp = (cp << 6) | (next & 0x3Fu);
    }
    if (cp < minimum[rest] || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return 0;
    return cp;
}

static int ProjectileTitleScalar(const unsigned char* text, size_t size, size_t* at)
{
    uint32_t cp = text[(*at)++];
    if (cp >= 0x80u) cp = ProjectileTitleDecode(cp, text, size, at);
    return cp >= 0x20u && (cp < 0x7Fu || cp > 0x9Fu);
}

static const char* ProjectileTitleFull(HfMod* mod)
{
    static int reported;
    if (!reported) ApiLog(mod, "add_projectile: the session has no room for another display title");
    reported = 1;
    return NULL;
}

/* content() strings outlive a live replacement. Bound storage and reuse identical titles across reloads. */
static const char* ProjectileTitle(HfMod* mod, const HfProjectile* def)
{
    if (def->size < offsetof(HfProjectile, title) + sizeof def->title || def->title == NULL) return NULL;
    const char* text = def->title;
    size_t n = 0;
    while (n < PRJ_TITLE_BYTES && text[n]) n++;
    if (n == 0 || n == PRJ_TITLE_BYTES) return NULL;
    for (size_t i = 0; i < n;) if (!ProjectileTitleScalar((const unsigned char*)text, n, &i)) return NULL;
    for (uint32_t i = 0; i < g_projectileTitleCount; i++) if (!strcmp(g_projectileTitles[i], text)) return g_projectileTitles[i];
    if (g_projectileTitleCount == PRJ_MAX_TITLES) return ProjectileTitleFull(mod);
    char* copy = (char*)malloc(n + 1);
    if (copy == NULL) return NULL;
    memcpy(copy, text, n + 1);
    g_projectileTitles[g_projectileTitleCount++] = copy;
    return copy;
}

/* Whether the definition cannot go in; the mod's log says why. live: a mod set up while the game runs; impact and expiry:
 * the explosions it names (0 from an older HfProjectile). */
static int ProjectileRefused(HfMod* mod, const HfProjectile* def, const char* name, int live, uint32_t impact, uint32_t expiry)
{
    if (!live && (g_fired[HF_EVENT_PROJECTILES_READY] || g_projectileState != 0))
    {
        ApiLog(mod, "add_projectile(%s): too late; call it from hellforge_mod_init", name);
        return 1;
    }
    if (!live && g_projectileCount >= PRJ_MAX_NEW)
    {
        ApiLog(mod, "add_projectile(%s): mods added %u new projectile types already (HellForge's room)", name, PRJ_MAX_NEW);
        return 1;
    }
    if (def->base == 0 || def->base >= PRJ_VANILLA || def->visual_from >= PRJ_VANILLA)
    {
        ApiLog(mod, "add_projectile(%s): base %u / visual_from %u is not a vanilla projectile type (1 .. 350)", name, def->base, def->visual_from);
        return 1;
    }
    if (def->damage != 0 && def->damage >= DMG_VANILLA + g_damageCount)
    {
        ApiLog(mod, "add_projectile(%s): damage %u is neither a vanilla damage id nor one a mod added", name, def->damage);
        return 1;
    }
    if (impact >= EXP_VANILLA + g_explosionCount || expiry >= EXP_VANILLA + g_explosionCount)
    {
        ApiLog(mod, "add_projectile(%s): explosion %u is neither a vanilla type nor one a mod added", name, impact >= EXP_VANILLA + g_explosionCount ? impact : expiry);
        return 1;
    }
    const Projectile* added = ProjectileNamed(name);
    if (added != NULL)
    {
        ApiLog(mod, "add_projectile(%s): already added by %s", name, added->mod->id);
        return 1;
    }
    return 0;
}

static uint32_t ApiAddProjectile(HfMod* mod, const HfProjectile* def)
{
    if (mod == NULL || def == NULL || def->size < offsetof(HfProjectile, spawn_effect) + sizeof def->spawn_effect)
    {
        ApiLog(mod, "add_projectile: no projectile, or its size is not set (HfProjectile p = {sizeof p})");
        return 0;
    }
    char identity[256];
    const char* name = def->name != NULL && def->name[0] ? Identity(mod, def->name, identity, sizeof identity) : "(unnamed)";
    int live = g_liveSetup != NULL && g_liveSetup == mod; /* a mod set up while the game runs (live_content.c) */
    uint32_t impact = 0, expiry = 0;
    if (def->size >= offsetof(HfProjectile, expiry_explosion) + sizeof def->expiry_explosion) { impact = def->impact_explosion; expiry = def->expiry_explosion; }
    if (ProjectileRefused(mod, def, name, live, impact, expiry)) return 0;
    uint32_t index = g_projectileCount;
    Projectile* p = live ? (Projectile*)LiveEntry(LC_PROJECTILE, mod, name, &index) : &g_projectiles[index];
    if (p == NULL) return 0;
    memset(p, 0, sizeof *p);
    p->mod = mod;
    snprintf(p->name, sizeof p->name, "%s", name);
    p->type = PRJ_VANILLA + index;
    p->base = def->base;
    p->damage = def->damage;
    p->visualFrom = def->visual_from;
    p->impact = impact;
    p->expiry = expiry;
    p->spawnEffect = def->spawn_effect;
    p->title = ProjectileTitle(mod, def);
    if (def->size >= offsetof(HfProjectile, flight_effect) + sizeof def->flight_effect) p->flightEffect = def->flight_effect;
    MemoryBarrier(); /* the entry is whole before the count shows it */
    if (index == g_projectileCount) g_projectileCount++;
    ApiLog(mod, "adding projectile %s as type %u: a copy of type %u%s%s", p->name, p->type, p->base,
        p->damage ? ", its own damage" : "", p->visualFrom ? ", the look of another type" : "");
    return p->type;
}

static uintptr_t ApiProjectileRow(uint32_t type)
{
    if (g_projectileState != 1) return 0;
    for (uint32_t i = 0; i < g_projectileCount; i++)
        if (g_projectiles[i].type == type && !LiveTomb(LC_PROJECTILE, i)) return (uintptr_t)g_projectiles[i].row;
    return 0;
}

/* For the weapon registry: whether a weapon may be pointed at this projectile type (vanilla, or added and not refused).
 * An added type still pending is allowed: its record names it once the list has moved (ProjectileReadable); if it is
 * refused, RevertWeaponProjectiles says so. */
static int ProjectileUsable(uint32_t type)
{
    if (type > 0 && type < PRJ_VANILLA) return 1;
    uint32_t in = g_projectileState == 1 && g_projectilesIn < g_projectileCount ? g_projectilesIn : g_projectileCount;
    return type >= PRJ_VANILLA && type < PRJ_VANILLA + in && g_projectileState >= 0;
}

/* For the weapon registry: whether a weapon's own record may name this type now: vanilla, or added once the list has
 * moved (g_projectileState 1). The game reads a type's row as soon as a record names it: the weapons the armory builds
 * just before the title screen (game.dll 0x747590) read [game + 0x37C7670 + type*8] + 0x3C at +0x1768A6B, and in the
 * unmoved list slots 351..353 are padding (354 on is the next table), so type 353 read null + 0x3C (#544). The move
 * waits for the game's settings to load and runs on the watch thread, which a mod's slow HF_EVENT_GAME_LOADED handler
 * holds up, so it cannot come before the event; until it is in, the record keeps its base's projectile and
 * PointWeaponProjectiles (ProjectilesInstalled) names the new type. */
static int ProjectileReadable(uint32_t type)
{
    return ProjectileUsable(type) && (type < PRJ_VANILLA || g_projectileState == 1);
}

static int PinIs(uintptr_t address, const uint8_t* bytes, size_t size)
{
    uint8_t current[32];
    return size <= sizeof current && !SafeRead(address, current, size) && memcmp(current, bytes, size) == 0;
}

/* Every assumption above, checked on this game before anything is written; any difference refuses all new types. */
static const char* ProjectilePinsFailed(uintptr_t game)
{
    if (!PinIs(game + PRJ_CLEAR_A, kClearPin, sizeof kClearPin) || !PinIs(game + PRJ_CLEAR_B, kClearPin, sizeof kClearPin))
        return "the projectile list's loader does not clear the reviewed 351 slots";
    if (!PinIs(game + PRJ_BOUND_A, kBoundAPin, sizeof kBoundAPin) || !PinIs(game + PRJ_BOUND_B, kBoundBPin, sizeof kBoundBPin))
        return "the projectile type bounds are not the reviewed code";
    for (size_t i = 0; i < sizeof kProjectileSites / sizeof kProjectileSites[0]; i++)
    {
        int32_t disp;
        if (SafeRead(game + kProjectileSites[i].rva + kProjectileSites[i].dispAt, &disp, 4) ||
            disp != SiteDisplacement(game + PRJ_TABLE, game, &kProjectileSites[i]))
            return "an instruction addressing the projectile list is not the reviewed one";
    }
    return NULL;
}

static void StartProjectiles(void) {}

static int FieldTypes(uintptr_t* rows, uint32_t* count);        /* nettypes.c */
static uintptr_t FindFieldTypeHash(uint32_t hash);
static int (*g_projectileFields)(uintptr_t* rows, uint32_t* count) = FieldTypes; /* the native fixture replaces both */
static uintptr_t (*g_projectileFieldRow)(uint32_t hash) = FindFieldTypeHash;

/* The projectile type's field row when it is as reviewed (an integer of 9 bits, or of the 11 HellForge widened it to,
 * from 0), or 0. */
static uintptr_t ProjectileFieldRow(void)
{
    uintptr_t row = g_projectileFieldRow(PRJ_FIELD_HASH);
    uint8_t bytes[0x18];
    uint32_t min;
    if (row == 0 || SafeRead(row, bytes, sizeof bytes)) return 0;
    memcpy(&min, bytes + 16, 4);
    return bytes[12] == 1 && (bytes[13] == PRJ_FIELD_BITS || bytes[13] == PRJ_FIELD_WIDE) && min == 0 ? row : 0;
}

/* The field widened for types past 511: 1 done (or not needed), 0 the row is not the reviewed one (logged). */
static int ProjectileFieldFor(uint32_t count, PutFn put)
{
    if (count <= PRJ_NARROW_MAX) return 1;
    uintptr_t row = ProjectileFieldRow();
    uint8_t wide = PRJ_FIELD_WIDE;
    if (row != 0 && (*(const uint8_t*)(row + 13) == PRJ_FIELD_WIDE || !put(row + 13, &wide, 1))) return 1;
    Note("projectiles: network field type %08x is not the reviewed one: types past %u cannot travel in co-op", PRJ_FIELD_HASH, PRJ_VANILLA + PRJ_NARROW_MAX - 1);
    return 0;
}

static int RefuseProjectiles(const char* why)
{
    g_projectileState = -1;
    Note("projectiles: %u new type(s) refused: %s; weapons fire their base's projectiles", g_projectileCount, why);
    for (uint32_t i = 0; i < g_projectileCount; i++)
        ApiLog(g_projectiles[i].mod, "projectile %s (type %u) not added: %s", g_projectiles[i].name, g_projectiles[i].type, why);
    RevertWeaponProjectiles();
    return 1;
}

/* What the mod gave a new row; whatever was not added keeps its base's. */
static void ProjectileRowGiven(Projectile* p)
{
    if (p->spawnEffect != 0) memcpy(p->row + PRJ_VISUAL_AT, &p->spawnEffect, 8);
    if (p->flightEffect != 0) memcpy(p->row + PRJ_FLIGHT_AT, &p->flightEffect, 8);
    if (p->damage != 0 && DamageUsable(p->damage)) memcpy(p->row + PRJ_DAMAGE_AT, &p->damage, 4);
    else if (p->damage != 0) ApiLog(p->mod, "projectile %s keeps its base's damage: damage %u was not added", p->name, p->damage);
    if (p->impact != 0 && ExplosionUsable(p->impact)) memcpy(p->row + PRJ_IMPACT_AT, &p->impact, 4);
    else if (p->impact != 0) ApiLog(p->mod, "projectile %s keeps its base's impact explosion: type %u was not added", p->name, p->impact);
    if (p->expiry != 0 && ExplosionUsable(p->expiry)) memcpy(p->row + PRJ_EXPIRY_AT, &p->expiry, 4);
    else if (p->expiry != 0) ApiLog(p->mod, "projectile %s keeps its base's expiry explosion: type %u was not added", p->name, p->expiry);
}

/* A new type's row: its base's (from the game's own list, which keeps every vanilla row), with what the mod gave it. 1
 * done, 0 not loaded yet, -1 refused (why). */
static int ProjectileRow(Projectile* p, uintptr_t game, const char** why)
{
    uint64_t base = 0, look = 0;
    *why = "a base row is not loaded";
    if (SafeRead(game + PRJ_TABLE + (uintptr_t)p->base * 8, &base, 8) || base == 0) return 0;
    if (p->visualFrom && (SafeRead(game + PRJ_TABLE + (uintptr_t)p->visualFrom * 8, &look, 8) || look == 0)) return 0;
    *why = "a base row does not name its type";
    if (SafeRead(base, p->row, PRJ_ROW) || *(uint32_t*)p->row != p->base) return -1;
    if (look != 0 && SafeRead(look + PRJ_VISUAL_AT, p->row + PRJ_VISUAL_AT, PRJ_VISUAL_SIZE)) return 0;
    ProjectileRowGiven(p);
    memcpy(&p->damageDefault, p->row + PRJ_DAMAGE_AT, 4);
    p->damageSource = p->damageDefault;
    memcpy(p->row, &p->type, 4);
    return 1;
}

/* The instructions that address the list, pointed at HellForge's block. NULL, or why not. */
static const char* ProjectileMove(uintptr_t game, const uint8_t* table, PutFn put)
{
    for (size_t i = 0; i < sizeof kProjectileSites / sizeof kProjectileSites[0]; i++)
    {
        int32_t disp = SiteDisplacement((uintptr_t)table, game, &kProjectileSites[i]);
        if (put(game + kProjectileSites[i].rva + kProjectileSites[i].dispAt, &disp, 4))
        {
            /* Unreachable in practice (the pages are writable); the list stays usable through both copies. */
            Note("projectiles: could not rewrite the instruction at 0x%x; %zu of %zu moved", kProjectileSites[i].rva, i,
                sizeof kProjectileSites / sizeof kProjectileSites[0]);
            return "an instruction could not be rewritten";
        }
    }
    return NULL;
}

/* Both type bounds raised to `bound`, its high byte first: a live change writes them with the game running, and a bound
 * passing 0x200 must not read lower than the types in flight half way. NULL, or why not. */
static const char* ProjectileRaise(uintptr_t game, uint32_t bound, PutFn put)
{
    const uint8_t* bytes = (const uint8_t*)&bound;
    return put(game + PRJ_BOUND_A + 3, bytes + 1, 1) || put(game + PRJ_BOUND_A + 2, bytes, 1) ||
        put(game + PRJ_BOUND_B + 4, bytes + 1, 1) || put(game + PRJ_BOUND_B + 3, bytes, 1) ? "could not raise the type bounds" : NULL;
}

/* The moved list and a row for every new type HellForge has room for, in one block kept for the session (the game reads
 * it until it exits). */
static uint8_t* g_projectileBlock;
#define PRJ_ROWS_AT ((PRJ_VANILLA + PRJ_MAX_NEW) * 8)

static void ProjectilesInstalledLog(void)
{
    for (uint32_t i = g_projectilesIn; i < g_projectileCount; i++)
        ApiLog(g_projectiles[i].mod, "projectile %s (type %u) not added: the type does not fit the game's 9-bit co-op field", g_projectiles[i].name, g_projectiles[i].type);
    for (uint32_t i = 0; i < g_projectileCount; i++)
    {
        uint32_t damage;
        uint64_t spawn, flight;
        if (g_projectiles[i].row == NULL || LiveTomb(LC_PROJECTILE, i)) continue;
        memcpy(&damage, g_projectiles[i].row + PRJ_DAMAGE_AT, 4);
        memcpy(&spawn, g_projectiles[i].row + PRJ_VISUAL_AT, 8);
        memcpy(&flight, g_projectiles[i].row + PRJ_FLIGHT_AT, 8);
        ApiLog(g_projectiles[i].mod, "projectile %s is type %u (damage id %u, spawn effect %016llx, flight effect %016llx)",
            g_projectiles[i].name, g_projectiles[i].type, damage, (unsigned long long)spawn, (unsigned long long)flight);
    }
}

/* Whether the grace period for code still being decoded is over, counted from the first call: the list has loaded. */
static int ProjectileGraceOver(void)
{
    static ULONGLONG listSeen;
    if (listSeen == 0) listSeen = GetTickCount64();
    return GetTickCount64() - listSeen >= PRJ_PIN_GRACE_MS;
}

/* The lists the new rows may name, moved first. */
static int ProjectileListsIn(uintptr_t game, int graceOver)
{
    return InstallDamage(game, graceOver, g_projectileCount != 0) && InstallRows(&g_arcs, game, graceOver) && InstallRows(&g_beams, game, graceOver) &&
        InstallExplosions(game, graceOver);
}

/* Every new row, in the block. 1 done, 0 not loaded yet, -1 refused (why). */
static int ProjectileRows(uint8_t* table, uintptr_t game, const char** why)
{
    for (uint32_t i = 0; i < g_projectilesIn; i++)
    {
        g_projectiles[i].row = table + PRJ_ROWS_AT + i * PRJ_ROW;
        int made = ProjectileRow(&g_projectiles[i], game, why);
        if (made <= 0) return made;
    }
    return 1;
}

/* The whole list first (the vanilla pointers, then the new rows'), then the instructions, then the bounds: no code reads
 * the new list before it is complete, nor a new type before its instructions read the new list. NULL, or why not. */
static const char* ProjectileSwitch(uintptr_t game, uint8_t* table)
{
    if (SafeRead(game + PRJ_TABLE, table, PRJ_VANILLA * 8)) return "the projectile list is unreadable";
    for (uint32_t i = 0; i < g_projectilesIn; i++) memcpy(table + (size_t)g_projectiles[i].type * 8, &g_projectiles[i].row, 8);
    const char* why = ProjectileMove(game, table, ApiWrite);
    if (why != NULL) return why;
    g_projectileTable = table;
    return ProjectileRaise(game, PRJ_VANILLA + g_projectilesIn, ApiWrite);
}

/* The list in (ProjectilesInstalled, g_projectileState 1 by now): weapons whose records waited for it (OwnProjectile,
 * registry_load.c) fire their own projectile from here on. */
static void PointWeaponProjectiles(void)
{
    MemoryBarrier(); /* the state is set before any record is read: a record this misses, OwnProjectile writes itself */
    for (int i = 0; i < g_weaponCount; i++)
    {
        Weapon* w = &g_weapons[i];
        uint32_t named;
        if (w->projectileRecord == NULL || w->projectile < PRJ_VANILLA || !ProjectileReadable(w->projectile)) continue;
        memcpy(&named, w->projectileRecord, 4);
        if (named == w->projectile) continue;
        memcpy(w->projectileRecord, &w->projectile, 4);
        ApiLog(w->mod, "%s: fires projectile %u now that the projectile list has moved", w->name, w->projectile);
    }
}

/* The list in (g_projectileState 1): said, weapons whose records waited for it pointed at their new types (#544), those
 * naming types that did not fit back on their base's, each new type's row logged. */
static void ProjectilesInstalled(const uint8_t* table)
{
    Note("projectiles: the list moved to 0x%llx (%zu instructions) with %u new type(s) (bounds raised to %u)%s",
        (unsigned long long)(uintptr_t)table, sizeof kProjectileSites / sizeof kProjectileSites[0], g_projectilesIn, PRJ_VANILLA + g_projectilesIn,
        g_projectilesIn > PRJ_NARROW_MAX ? ", network field type cde01bfb now 11 bits" : "");
    PointWeaponProjectiles();
    RevertWeaponProjectiles();
    ProjectilesInstalledLog();
}

/* How many new types go in (g_projectilesIn): all, or the 161 the game's field carries when it cannot widen. 0 while
 * the field types are not there yet and the grace period runs. */
static int ProjectilesFit(int graceOver)
{
    uintptr_t rows;
    uint32_t fields;
    if (g_projectileCount > PRJ_NARROW_MAX && g_projectileFields(&rows, &fields) && !graceOver) return 0;
    g_projectilesIn = ProjectileFieldFor(g_projectileCount, ApiWrite) ? g_projectileCount : PRJ_NARROW_MAX;
    return 1;
}

/* Called from the watch loop until it returns 1: moves the damage list if mods added damage, then installs the rows,
 * once the game has loaded its settings. */
static int InstallProjectiles(void)
{
    if (g_projectileState != 0) return 1;
    uintptr_t game = ApiModuleBase("game.dll", NULL);
    uint64_t first = 0;
    if (game == 0 || SafeRead(game + PRJ_TABLE + 8, &first, 8) || first == 0) return 0; /* not loaded yet */
    int graceOver = ProjectileGraceOver();
    if (!ProjectileListsIn(game, graceOver)) return 0;
    if (g_projectileCount == 0) { g_projectileState = 1; return 1; }
    const char* why = ProjectilePinsFailed(game);
    if (why != NULL) return graceOver ? RefuseProjectiles(why) : 0;
    if (!ProjectilesFit(graceOver)) return 0;
    if (g_projectileBlock == NULL) g_projectileBlock = AllocateNearGame(game, PRJ_ROWS_AT + (size_t)PRJ_MAX_NEW * PRJ_ROW);
    uint8_t* table = g_projectileBlock;
    if (table == NULL) return RefuseProjectiles("no memory within 2 GB of game.dll for the moved list");
    int made = ProjectileRows(table, game, &why);
    if (made <= 0) return made < 0 ? RefuseProjectiles(why) : 0;
    if ((why = ProjectileSwitch(game, table)) != NULL) return RefuseProjectiles(why);
    g_projectileState = 1;
    ProjectilesInstalled(table);
    return 1;
}
