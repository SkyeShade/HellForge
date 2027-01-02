/* Which packages load_package takes. A package that does not exist would sit in the game's reference map for good, so an
 * id is taken only when something proves it real: HellForge's catalogue (reference_data.h), a mod's data spec, or the
 * game's own data, whose items, armor kits and stratagems name the packages the game loads for them. Included by packages.c. */

#define PKG_LOADOUT "LoadoutPackageComponentData"
#define PKG_LOADOUT_AT 8u       /* in a LoadoutPackage record: its package */
#define PKG_STRATAGEM_AT 0xA8u  /* in a stratagem's row: its package */
#define PKG_KITS 0x33264F8u     /* game.dll: the kit list: +0 the kits' pointers, +8 their count */
#define PKG_KIT_AT 0x20u        /* in a kit: its package */
#define PKG_KITS_MAX 2048u

typedef struct ModPackage { RefPackage ref; char name[96]; int session; } ModPackage;
static ModPackage g_modPackages[PKG_MAX_HELD];
static int g_modPackageCount;
/* The game packages the mods' data specs patch (the plan's archive lines), apart from the mods' own so that they never
 * take their room, whose count the plan checks. */
static ModPackage g_patchedPackages[PKG_MAX_HELD];
static int g_patchedCount;
/* The ones the game's data was found to name. Held packages point at the names, so entries stay. */
static RefPackage g_dataPackages[PKG_MAX_HELD];
static volatile LONG g_dataPackageCount;
static SRWLOCK g_dataPackagesLock = SRWLOCK_INIT;

/* A catalogue package or a mod's own. */
static const RefPackage* OwnOrCataloguePackage(uint64_t id)
{
    for (size_t i = 0; i < sizeof kRefPackages / sizeof kRefPackages[0]; i++) if (kRefPackages[i].id == id) return &kRefPackages[i];
    for (int i = 0; i < g_modPackageCount; i++) if (g_modPackages[i].ref.id == id) return &g_modPackages[i].ref;
    return NULL;
}

/* A package known without a look at the game's data. */
static const RefPackage* KnownPackage(uint64_t id)
{
    const RefPackage* known = OwnOrCataloguePackage(id);
    for (int i = 0; known == NULL && i < g_patchedCount; i++) if (g_patchedPackages[i].ref.id == id) known = &g_patchedPackages[i].ref;
    const LONG found = g_dataPackageCount;
    for (LONG i = 0; known == NULL && i < found; i++) if (g_dataPackages[i].id == id) known = &g_dataPackages[i];
    return known;
}

/* Whether a vanilla LoadoutPackage record names the package: weapons, sentries, vehicles, backpacks, pickups and the
 * buildings of a mission. The records as the game loaded them, read in one go. */
static int LoadoutPackageNamed(uint64_t package)
{
    const uintptr_t region = g_region;
    Component c;
    if (package == 0 || region == 0 || !LoadedComponentNamed(PKG_LOADOUT, &c) || c.stride < PKG_LOADOUT_AT + 8 || c.records == 0 ||
        c.records > 65536 || c.recordOffset != c.indices * 16) return 0;
    uint8_t head[32];
    uint32_t index, extent;
    if (SafeRead(region + c.offset - 4, head, sizeof head)) return 0;
    memcpy(&index, head, 4);
    memcpy(&extent, head + 20, 4);
    if (index != c.index || memcmp(head + 4, c.header, 28) != 0 || (uint64_t)c.recordOffset + (uint64_t)c.records * c.stride > extent) return 0;
    const size_t size = (size_t)c.records * c.stride;
    uint8_t* records = (uint8_t*)malloc(size);
    int named = 0;
    if (records != NULL && !SafeRead(region + c.offset + 28 + c.recordOffset, records, size))
        for (uint32_t i = 0; i < c.records && !named; i++) named = memcmp(records + (size_t)i * c.stride + PKG_LOADOUT_AT, &package, 8) == 0;
    free(records);
    return named;
}

/* Whether one of the rows a list of pointers names (0: an empty place) has the package at `at`. */
static int RowsNamePackage(uintptr_t rows, uint32_t count, uint32_t at, uint64_t package)
{
    for (uint32_t i = 0; i < count; i++)
    {
        uintptr_t row = 0;
        uint64_t id = 0;
        if (SafeRead(rows + i * 8u, &row, 8)) return 0;
        if (row != 0 && !SafeRead(row + at, &id, 8) && id == package) return 1;
    }
    return 0;
}

/* The game's armor, helmet and cape kits. count is 0 while the game has not filled the list; 0 when it does not read. */
static int KitRows(uintptr_t* rows, uint32_t* count)
{
    const uintptr_t game = PackagesGame();
    uintptr_t list = 0;
    *count = 0;
    if (game == 0 || SafeRead(game + PKG_KITS, &list, 8)) return 0;
    if (list == 0) return 1;
    if (SafeRead(list, rows, 8) || SafeRead(list + 8, count, 4)) return 0;
    if (*rows == 0 || *count > PKG_KITS_MAX) *count = 0;
    return 1;
}

/* What in the game's data names the package, for the log; NULL when nothing does. */
static const char* GamePackageName(uint64_t package)
{
    uintptr_t rows = 0;
    uint32_t count = 0;
    if (package == 0) return NULL;
    if (LoadoutPackageNamed(package)) return "a game item's package";
    if (KitRows(&rows, &count) && RowsNamePackage(rows, count, PKG_KIT_AT, package)) return "an armor, helmet or cape's package";
    const uintptr_t game = PackagesGame(); /* orbitals and Eagles: their call-in has no item of its own */
    return game != 0 && RowsNamePackage(game + STR_TABLE, STR_VANILLA, PKG_STRATAGEM_AT, package) ? "a game stratagem's package" : NULL;
}

/* Any package load_package takes, or NULL. */
static const RefPackage* CataloguePackage(uint64_t id)
{
    const RefPackage* known = KnownPackage(id);
    if (known != NULL) return known;
    const char* name = GamePackageName(id);
    if (name == NULL) return NULL;
    AcquireSRWLockExclusive(&g_dataPackagesLock);
    known = KnownPackage(id); /* another thread's, meanwhile */
    if (known == NULL && g_dataPackageCount < PKG_MAX_HELD)
    {
        RefPackage* added = &g_dataPackages[g_dataPackageCount];
        added->id = id;
        added->name = name;
        InterlockedIncrement(&g_dataPackageCount); /* the entry first: KnownPackage reads without the lock */
        known = added;
    }
    ReleaseSRWLockExclusive(&g_dataPackagesLock);
    return known;
}

/* The package an entity's LoadoutPackage record names (a mod's entity: its own record), 0 for none. */
static uint64_t EntityPackage(uint64_t entity)
{
    uint32_t stride = 0;
    uint64_t package = 0;
    const uintptr_t record = entity != 0 ? ComponentRecordOf(PKG_LOADOUT, entity, &stride, 1) : 0;
    return record != 0 && stride >= PKG_LOADOUT_AT + 8 && !SafeRead(record + PKG_LOADOUT_AT, &package, 8) ? package : 0;
}

/* Whether an id can't be judged yet: the game's data may name it, and the game has not loaded all of that. */
static int PackageUnjudged(uint64_t id)
{
    uintptr_t rows = 0;
    uint32_t kits = 0;
    const int items = g_region != 0 || g_regionSize == 0 || LastComponentNamed(PKG_LOADOUT) == NULL;
    return id != 0 && (!items || (KitRows(&rows, &kits) && kits == 0)) && EntityPackage(id) == 0 && CataloguePackage(id) == NULL;
}

/* archive <mod id> <id hex>: a game package the mod's data spec patches. The patch was built from it, so it is real;
 * it is loaded only when a mod asks. A malformed line is skipped. */
static void ArchivePlanLine(char** f, int n)
{
    char* end = NULL;
    const uint64_t id = n == 3 && strlen(f[2]) == 16 ? strtoull(f[2], &end, 16) : 0;
    if (id == 0 || end == NULL || *end || KnownPackage(id) != NULL || g_patchedCount == PKG_MAX_HELD) return;
    ModPackage* p = &g_patchedPackages[g_patchedCount++];
    snprintf(p->name, sizeof p->name, "a game package %s patches", f[1]);
    p->ref.id = id;
    p->ref.name = p->name;
}

/* package <mod id> <id hex> <session|request>: a mod's own package. 1 when it is a package or archive line; a malformed
 * one is skipped, as the other modules' plan lines are. */
static int PackagePlanLine(char** f, int n)
{
    if (n >= 1 && !strcmp(f[0], "archive")) { ArchivePlanLine(f, n); return 1; }
    if (n < 1 || strcmp(f[0], "package")) return 0;
    char* end = NULL;
    uint64_t id = n == 4 && strlen(f[2]) == 16 ? strtoull(f[2], &end, 16) : 0;
    int session = n == 4 && !strcmp(f[3], "session");
    if (id == 0 || end == NULL || *end || (!session && strcmp(f[3], "request"))) return 1;
    if (OwnOrCataloguePackage(id) != NULL || g_modPackageCount == PKG_MAX_HELD) return 1; /* known already, or no room */
    ModPackage* p = &g_modPackages[g_modPackageCount++];
    snprintf(p->name, sizeof p->name, "%s's package", f[1]);
    p->ref.id = id;
    p->ref.name = p->name;
    p->session = session;
    return 1;
}
