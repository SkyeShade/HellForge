"""Exercise loader registration and catalogue lookup with synthetic projectiles."""
import os
from pathlib import Path
import subprocess
import tempfile

LOADER = Path(__file__).resolve().parent.parent

def loader_functions():
    projectile = (LOADER / "projectiles.c").read_text(encoding="utf-8")
    fields = (LOADER / "fields.c").read_text(encoding="utf-8")
    limits = projectile[projectile.index("#define PRJ_VANILLA"):projectile.index("/* Co-op:")]
    decls = projectile[projectile.index("typedef struct Projectile"):projectile.index("/* The projectile list the game reads now:")]
    decls = decls.replace('#include "projectile_sites.h"', '')
    add = projectile[projectile.index("static const Projectile* ProjectileNamed"):projectile.index("static uintptr_t ApiProjectileRow")]
    content = fields[fields.index("static uint32_t ContentAt"):fields.index("/* Vanilla content of a kind by its catalog name")]
    return limits + decls + r"""
/* The projectile fixture registers no boosters. */
static int BoosterContent(uint32_t* index, uint32_t size, HfContent* c) { return 0; }
static Projectile shadow;
static HfMod* g_liveSetup;
static int gone, tomb;
static int LiveGone(int kind, uint32_t index) { return index == 0 && (gone || tomb); }
static int LiveTomb(int kind, uint32_t index) { return index == 0 && tomb; }
static void* LiveEntry(int kind, HfMod* mod, const char* name, uint32_t* index)
{
    if (strcmp(name, g_projectiles[0].name)) return NULL;
    *index = 0;
    return &shadow;
}
""" + add + content[:content.index("/* An arsenal weapon")] + content[content.index("static int ApiContent"):]

STUBS = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#define HF_MOD_LOADER
#include "hellforge_mod.h"
#include "copied_projectile_damage.h"
#define PRJ_DAMAGE_AT 60u
enum { LC_PROJECTILE, LC_STRATAGEM, LC_DAMAGE, LC_WEAPON };
enum { DMG_VANILLA = 650, EXP_VANILLA = 423 };
struct HfMod { const char* id; const char* folder; };
typedef struct { HfMod* mod; uint32_t base, id; char name[128]; } Damage;
typedef struct { int plain, state; HfMod* mod; } Weapon;
typedef struct { int unused; } Stratagem;
static int g_fired[HF_EVENT_PROJECTILES_READY + 1];
static uint32_t g_damageCount, g_stratagemCount, g_explosionCount;
static int g_weaponCount;
static Stratagem g_stratagems[1];
static Damage g_damages[1];
static Weapon g_weapons[1];
#define MemoryBarrier() ((void)0)
#define ApiLog(...) ((void)0)
static const char* Identity(HfMod* mod, const char* name, char* out, size_t size)
{
    snprintf(out, size, "%s:%s", mod->id, name);
    return out;
}
static void FillEditorEntities(Stratagem* s) {}
static HfContent StratagemContent(const Stratagem* s, uint32_t size) { abort(); }
static HfContent EntityContent(const Weapon* w, uint32_t size) { abort(); }
static HfContent WeaponContent(const Weapon* w, uint32_t size) { abort(); }
static int AddedRowContent(uint32_t* index, uint32_t size, HfContent* c) { return 0; }
"""
TESTS = r"""
typedef struct {
    uint32_t size, base;
    const char* name;
    uint32_t damage, visual_from;
    uint64_t spawn_effect, flight_effect;
    uint32_t impact_explosion, expiry_explosion;
} LegacyProjectile;
_Static_assert(sizeof(LegacyProjectile) == 48, "SDK20 descriptor size");
_Static_assert(offsetof(HfProjectile, title) == sizeof(LegacyProjectile), "new title follows the entire old ABI");
_Static_assert(offsetof(HfProjectile, expiry_explosion) == offsetof(LegacyProjectile, expiry_explosion), "old layout");

static HfContent Entry(uint32_t at)
{
    HfContent c = { .size = sizeof c };
    assert(ApiContent(NULL, at, &c));
    return c;
}

static HfMod owner = {"example.mod", "./test"};
static uint32_t Add(const char* name, const char* title)
{
    HfProjectile def = {.size = sizeof def, .base = 3, .name = name, .title = title};
    uint32_t at = ApiAddProjectile(&owner, &def);
    assert(at);
    return at;
}

int main(void)
{
    long page = sysconf(_SC_PAGESIZE);
    assert(page > (long)sizeof(LegacyProjectile));
    char* mem = mmap(NULL, (size_t)(2 * page), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(mem != MAP_FAILED && mprotect(mem + page, (size_t)page, PROT_NONE) == 0);
    LegacyProjectile* old = (void*)(mem + page - sizeof *old);
    *old = (LegacyProjectile){.size = sizeof *old, .base = 3, .name = "copy", .damage = 4,
        .spawn_effect = 9, .flight_effect = 10, .impact_explosion = 11, .expiry_explosion = 12};
    assert(ApiAddProjectile(&owner, (const HfProjectile*)old) == PRJ_VANILLA);
    assert(munmap(mem, (size_t)(page * 2)) == 0);
    HfContent c = Entry(0);
    assert(c.id == PRJ_VANILLA && c.base == 3 && c.link == 4 && !c.title);
    assert(g_projectiles[0].impact == 11 && g_projectiles[0].expiry == 12 && g_projectiles[0].flightEffect == 10);

    char title[] = "Training Bolt \xC3\xA9";
    uint32_t a = Add("bolt_a", title), b = Add("bolt_b", title);
    assert(a != b);
    memset(title, '!', sizeof title - 1);
    HfContent x = Entry(1), y = Entry(2);
    assert(x.title != NULL && y.title != NULL);
    assert(!strcmp(x.title, "Training Bolt \xC3\xA9") && !strcmp(y.title, x.title));
    assert(!strcmp(x.name, "example.mod:bolt_a") && !strcmp(y.name, "example.mod:bolt_b"));
    assert(ProjectileNamed(x.name)->type == a && ProjectileNamed(x.title) == NULL);

    Add("blank", ""); Add("multiline", "bad\nname");
    Add("invalid", "\xED\xA0\x80"); Add("overlong", "\xC0\xAF");
    Add("out_of_range", "\xF4\x90\x80\x80"); Add("truncated", "\xF0\x90"); Add("c1_control", "\xC2\x80");
    for (uint32_t j = 3; j <= 9; j++) assert(!Entry(j).title);
    char max[129]; memset(max, 'z', sizeof max); max[127] = 0;
    Add("max", max);
    assert(strlen(Entry(10).title) == 127);
    max[127] = 'z'; max[128] = 0;
    Add("too_long", max);
    assert(!Entry(11).title);
    Add("unicode", "\xE2\x80\xA2\xF0\x9F\x94\xA7");
    assert(Entry(12).title && strlen(Entry(12).title) == 7);
    HfProjectile short_def = {.size = sizeof(LegacyProjectile) + 1, .base = 3, .name = "short", .title = (const char*)1};
    assert(ApiAddProjectile(&owner, &short_def));
    assert(!Entry(13).title);

    g_liveSetup = &owner; gone = 1;
    Add("copy", "Old Title");
    assert(!Entry(0).title); /* candidate shadow is still private */
    g_projectiles[0] = shadow;
    c = Entry(0);
    assert(!strcmp(c.title, "Old Title"));
    Add("copy", "New Title");
    g_projectiles[0] = shadow;
    x = Entry(0);
    assert(x.id == c.id && !strcmp(x.name, c.name) && !strcmp(x.title, "New Title"));
    assert(!strcmp(c.title, "Old Title"));
    tomb = 1;
    assert(Entry(0).id == a);
    char bounded[32];
    HfProjectile def = {.size = sizeof def, .title = bounded};
    while (g_projectileTitleCount < PRJ_MAX_TITLES)
    {
        snprintf(bounded, sizeof bounded, "title %u", g_projectileTitleCount);
        assert(ProjectileTitle(&owner, &def));
    }
    def.title = "Old Title";
    assert(!strcmp(ProjectileTitle(&owner, &def), "Old Title"));
    def.title = "one name past capacity";
    assert(!ProjectileTitle(&owner, &def));
    puts("projectile titles: legacy ABI, ownership, validation, lookup, reload and retirement passed");
    return 0;
}
"""

with tempfile.TemporaryDirectory() as dirname:
    tmp = Path(dirname)
    source = tmp / "titles.c"
    source.write_text(STUBS + loader_functions() + TESTS, encoding="utf-8")
    output = tmp / "titles"
    subprocess.run([os.environ.get("CC", "cc"), "-D_DEFAULT_SOURCE", "-std=c11", "-Werror",
                    "-fsanitize=undefined", "-fno-sanitize-recover=all", "-I", str(LOADER.parent / "mod-sdk"), "-I", str(LOADER),
                    str(source), "-o", str(output)], check=True)
    subprocess.run([str(output)], check=True)
