/* Packages the game unloads while HellForge holds them (package_reload.c), against stand-ins that keep what the game and
 * the engine keep: the reference map's counts, the engine's package list with each part's state, and its queue of loads
 * and unloads. A mission loads and unloads through the engine alone, as the game does. Included by stats_test.c. */
enum { RELOAD_PACKAGES = 4, RELOAD_MAP = 64 };
typedef struct ReloadPart { uint8_t unread[16]; uint64_t id; uint32_t more, state; } ReloadPart;
typedef struct ReloadPackage { uint8_t unread[16]; uint64_t id; uint32_t partCount, more; ReloadPart** parts; } ReloadPackage;
_Static_assert(offsetof(ReloadPart, id) == PKG_ID && offsetof(ReloadPart, state) == PKG_PART_STATE && offsetof(ReloadPackage, id) == PKG_ID &&
    offsetof(ReloadPackage, partCount) == PKG_PART_COUNT && offsetof(ReloadPackage, parts) == PKG_PARTS, "the engine's layouts");

static struct
{
    uint8_t *game, *exe, *manager;
    uint8_t engine[PKG_MANAGER + 8], resources[PKG_LIST + 8], system[32];
    struct { uint64_t key; int64_t count; } map[RELOAD_MAP];
    ReloadPackage packages[RELOAD_PACKAGES], *list[RELOAD_PACKAGES];
    ReloadPart parts[RELOAD_PACKAGES], *partOf[RELOAD_PACKAGES];
    int requests, releases, loads;
} g_reload;

static uint32_t* ReloadU32(uint8_t* at) { return (uint32_t*)at; }

static ReloadPackage* ReloadListed(uint64_t id)
{
    for (uint32_t i = 0; i < *ReloadU32(g_reload.resources + PKG_LIST_COUNT); i++) if (g_reload.list[i]->parts[0]->id == id) return g_reload.list[i];
    return NULL;
}

/* The queue entry of a package, or NULL. */
static uint8_t* ReloadQueued(uint64_t id)
{
    for (uint32_t i = *ReloadU32(g_reload.manager + PKG_QUEUE_HEAD); i != *ReloadU32(g_reload.manager + PKG_QUEUE_TAIL); i = (i + 1) % PKG_QUEUE_CAPACITY)
    {
        uint8_t* entry = g_reload.manager + PKG_QUEUE_ENTRIES + i * PKG_QUEUE_STRIDE;
        if (*(uint64_t*)entry == id) return entry;
    }
    return NULL;
}

static void ReloadQueue(uint64_t id, uint8_t load)
{
    uint8_t* entry = ReloadQueued(id);
    if (entry == NULL)
    {
        uint32_t* tail = ReloadU32(g_reload.manager + PKG_QUEUE_TAIL);
        entry = g_reload.manager + PKG_QUEUE_ENTRIES + *tail * PKG_QUEUE_STRIDE;
        *tail = (*tail + 1) % PKG_QUEUE_CAPACITY;
        *(uint64_t*)entry = id;
    }
    entry[PKG_QUEUE_FLAG] = load;
}

/* The engine's load_package (helldivers2.exe +0x603670) and unload_package (+0x603A80). */
static void ReloadEngineLoad(uint64_t id)
{
    const ReloadPackage* listed = ReloadListed(id);
    if (ReloadQueued(id) == NULL && listed != NULL && listed->parts[0]->state == PKG_LOADED) return;
    ReloadQueue(id, 1);
    g_reload.loads++;
}

static void ReloadEngineUnload(uint64_t id)
{
    if (ReloadQueued(id) != NULL || ReloadListed(id) != NULL) ReloadQueue(id, 0);
}

/* The queue's first entry, a step further: an unload is done at once, a load starts and is complete at the next step. */
static void ReloadEngineStep(void)
{
    uint32_t *head = ReloadU32(g_reload.manager + PKG_QUEUE_HEAD), *count = ReloadU32(g_reload.resources + PKG_LIST_COUNT);
    if (*head == *ReloadU32(g_reload.manager + PKG_QUEUE_TAIL)) return;
    const uint8_t* entry = g_reload.manager + PKG_QUEUE_ENTRIES + *head * PKG_QUEUE_STRIDE;
    const uint64_t id = *(const uint64_t*)entry;
    ReloadPackage* listed = ReloadListed(id);
    if (entry[PKG_QUEUE_FLAG] && listed == NULL)
    {
        int free = 0;
        while (g_reload.packages[free].id != 0) free++;
        assert(free < RELOAD_PACKAGES);
        g_reload.parts[free] = (ReloadPart){.id = id, .state = 1};
        g_reload.partOf[free] = &g_reload.parts[free];
        g_reload.packages[free] = (ReloadPackage){.id = id, .partCount = 1, .parts = &g_reload.partOf[free]};
        g_reload.list[(*count)++] = &g_reload.packages[free];
        return;
    }
    if (entry[PKG_QUEUE_FLAG]) listed->parts[0]->state = PKG_LOADED;
    else if (listed != NULL)
    {
        for (uint32_t i = 0; i < *count; i++) if (g_reload.list[i] == listed) { g_reload.list[i] = g_reload.list[*count - 1]; break; }
        --*count;
        listed->id = 0;
    }
    *head = (*head + 1) % PKG_QUEUE_CAPACITY;
}

static void ReloadEngineSettle(void) { for (int i = 0; i < 8; i++) ReloadEngineStep(); }

static int64_t ReloadCount(uint64_t id)
{
    for (int i = 0; i < RELOAD_MAP; i++) if (g_reload.map[i].key == id) return g_reload.map[i].count;
    return 0;
}

/* The game's request and release: only a count that becomes 1 loads, and one that becomes 0 leaves the map and unloads. */
static void ReloadRequest(uintptr_t system, const uint64_t* ids, uint32_t count)
{
    assert(count == 1 && system == (uintptr_t)g_reload.system);
    int at = -1;
    for (int i = RELOAD_MAP - 1; i >= 0; i--) if (g_reload.map[i].key == ids[0] || (g_reload.map[i].key == 0 && ReloadCount(ids[0]) == 0)) at = i;
    g_reload.map[at].key = ids[0];
    if (++g_reload.map[at].count == 1) ReloadEngineLoad(ids[0]);
    g_reload.requests++;
}

static void ReloadRelease(uintptr_t system, const uint64_t* ids, uint32_t count)
{
    assert(count == 1 && system == (uintptr_t)g_reload.system && ReloadCount(ids[0]) > 0);
    g_reload.releases++;
    for (int i = 0; i < RELOAD_MAP; i++)
        if (g_reload.map[i].key == ids[0] && --g_reload.map[i].count == 0) { g_reload.map[i].key = 0; ReloadEngineUnload(ids[0]); }
}

/* HellForge's release: never of a package the engine has or is about to load. */
static void ReloadReleaseChecked(uintptr_t system, const uint64_t* ids, uint32_t count)
{
    assert(ReloadListed(ids[0]) == NULL && ReloadQueued(ids[0]) == NULL);
    ReloadRelease(system, ids, count);
}

static void ReloadBegin(void)
{
    memset(g_reload.map, 0, sizeof g_reload.map);
    memset(g_reload.packages, 0, sizeof g_reload.packages);
    memset(g_reload.manager + PKG_QUEUE_ENTRIES, 0, PKG_QUEUE_CAPACITY * PKG_QUEUE_STRIDE);
    *ReloadU32(g_reload.resources + PKG_LIST_COUNT) = 0;
    *ReloadU32(g_reload.manager + PKG_QUEUE_HEAD) = *ReloadU32(g_reload.manager + PKG_QUEUE_TAIL) = PKG_QUEUE_CAPACITY - 2; /* it wraps */
    g_reload.requests = g_reload.releases = g_reload.loads = 0;
    g_heldCount = 0;
    g_packagesSeen = 0;
}

static void ReloadMission(uint64_t id) { ReloadEngineLoad(id); ReloadEngineSettle(); }
static void ReloadShip(uint64_t id) { ReloadEngineUnload(id); ReloadEngineSettle(); assert(ReloadListed(id) == NULL); }

/* Asked for and loaded for the first time, then unloaded by the end of a mission. */
static void ReloadHeldThenUnloaded(HfMod* mod, uint64_t id)
{
    ReloadBegin();
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
    PackagesRequest();
    ReloadEngineSettle();
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT && ReloadCount(id) == 1);
    ReloadMission(id);
    ReloadShip(id);
}

/* Loaded again after every mission, with one release and one request each time however often it is asked for. */
static void ReloadAfterMissions(HfMod* mod, uint64_t id)
{
    ReloadHeldThenUnloaded(mod, id);
    for (int missions = 1; missions <= 3; missions++)
    {
        PackagesRequest();
        assert(g_reload.releases == missions - 1); /* nothing happens until a mod asks */
        for (int i = 0; i < 3; i++) assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
        PackagesRequest();
        assert(g_reload.releases == missions && g_reload.requests == missions + 1 && ReloadCount(id) == 1 && ReloadQueued(id) != NULL);
        for (int i = 0; i < 3; i++)
        {
            assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING); /* queued, then half loaded */
            PackagesRequest();
            if (i == 0) ReloadEngineStep();
        }
        ReloadEngineSettle();
        assert(ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT && g_reload.releases == missions && g_reload.requests == missions + 1);
        ReloadMission(id);
        assert(ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT && g_reload.releases == missions);
        ReloadEngineUnload(id);
        assert(ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT); /* the unload is still queued */
        PackagesRequest();
        ReloadEngineSettle();
        assert(ReloadListed(id) == NULL && ReloadCount(id) == 1);
    }
}

/* Two mods and a friend's change share the one reference. */
static void ReloadSharedByMods(HfMod* mod, HfMod* second, uint64_t id)
{
    int resident, loading, refused, fresh;
    const char* why;
    ReloadHeldThenUnloaded(mod, id);
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING && ApiLoadPackage(second, id) == HF_PACKAGE_LOADING);
    PackagesRequest();
    assert(ApiLoadPackage(second, id) == HF_PACKAGE_LOADING);
    PackagesForFriends(&id, 1, &resident, &loading, &refused, &fresh, &why);
    assert(loading == 1 && !fresh);
    PackagesRequest();
    ReloadEngineSettle();
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT && ApiLoadPackage(second, id) == HF_PACKAGE_RESIDENT);
    assert(g_heldCount == 1 && g_reload.releases == 1 && g_reload.requests == 2 && ReloadCount(id) == 1);
}

/* The game holds a reference too: HellForge's own stays until it is the last, since no request would load it before. */
static void ReloadHeldByTheGame(HfMod* mod, uint64_t id)
{
    for (int released = 0; released < 2; released++)
    {
        ReloadHeldThenUnloaded(mod, id);
        ReloadRequest((uintptr_t)g_reload.system, &id, 1);
        assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
        for (int i = 0; i < 3; i++) PackagesRequest();
        assert(g_reload.releases == 0 && ReloadCount(id) == 2 && !g_held[0].requested);
        if (released)
        {
            ReloadRelease((uintptr_t)g_reload.system, &id, 1);
            PackagesRequest();
            assert(g_reload.releases == 2 && ReloadCount(id) == 1);
            ReloadEngineSettle();
            assert(ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT);
            continue;
        }
        g_held[0].since -= PKG_TIMEOUT_MS + 1;
        assert(ApiLoadPackage(mod, id) == 0 && strstr(g_held[0].why, "another reference"));
        PackagesRequest();
        assert(ApiLoadPackage(mod, id) == 0 && g_reload.releases == 0 && ReloadCount(id) == 2);
    }
}

/* A mission loads it between the mod's question and the next update: its load is left alone, and the reference stays. */
static void ReloadMissionFirst(HfMod* mod, uint64_t id)
{
    ReloadHeldThenUnloaded(mod, id);
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
    ReloadEngineLoad(id);
    PackagesRequest(); /* queued */
    ReloadEngineStep();
    PackagesRequest(); /* half loaded */
    assert(g_reload.releases == 0 && g_reload.requests == 1 && ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
    ReloadEngineSettle();
    PackagesRequest();
    assert(g_reload.releases == 0 && g_reload.requests == 1 && ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT && ReloadCount(id) == 1);
    ReloadShip(id);
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
    PackagesRequest();
    ReloadEngineSettle();
    assert(g_reload.releases == 1 && ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT);
}

/* A mod that asked once, before the mission, and again long after: loaded again, not failed by the first request's 90 s. */
static void ReloadAskedOnce(HfMod* mod, uint64_t id)
{
    ReloadBegin();
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
    PackagesRequest();
    ReloadEngineSettle();
    g_packagesSeen = 0;
    PackagesRequest();
    ReloadShip(id);
    g_held[0].since -= PKG_TIMEOUT_MS + 1;
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
    PackagesRequest();
    ReloadEngineSettle();
    assert(g_reload.releases == 1 && ApiLoadPackage(mod, id) == HF_PACKAGE_RESIDENT);
}

/* No release of a package the engine finds as a part of another one, of one whose state can't be read, or of a
 * reference that is gone already. */
static void ReloadLeftAlone(HfMod* mod, uint64_t id)
{
    const uint64_t other = 0x0BADC0DE0BADC0DEull;
    ReloadHeldThenUnloaded(mod, id);
    ReloadMission(other);
    ReloadPart part = {.id = id, .state = PKG_LOADED}, *both[2] = {ReloadListed(other)->parts[0], &part};
    ReloadPackage* package = ReloadListed(other);
    package->parts = both; package->partCount = 2;
    assert(ApiLoadPackage(mod, id) == HF_PACKAGE_LOADING);
    PackagesRequest();
    assert(g_reload.releases == 0);
    package->partCount = 1;
    const uintptr_t manager = (uintptr_t)g_reload.manager;
    memset(g_reload.engine + PKG_MANAGER, 0, 8);
    PackagesRequest();
    assert(g_reload.releases == 0 && !g_held[0].requested);
    memcpy(g_reload.engine + PKG_MANAGER, &manager, 8);
    memset(g_reload.map, 0, sizeof g_reload.map);
    PackagesRequest();
    assert(g_reload.releases == 0 && g_reload.requests == 2 && ReloadCount(id) == 1);
}

static void PackageReloadFixture(void)
{
    uint8_t* game = g_reload.game = (uint8_t*)VirtualAlloc(NULL, PKG_SYSTEM + 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint8_t* exe = g_reload.exe = (uint8_t*)VirtualAlloc(NULL, PKG_EXE_ENGINE + 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_reload.manager = (uint8_t*)calloc(1, PKG_QUEUE_TAIL + 8);
    assert(game && exe && g_reload.manager);
    memcpy(game + PKG_REQUEST, kPackageRequestPin, sizeof kPackageRequestPin);
    memcpy(game + PKG_RELEASE, kPackageReleasePin, sizeof kPackageReleasePin);
    memcpy(exe + PKG_EXE_HAS_LOADED, kPackageHasLoadedPin, sizeof kPackageHasLoadedPin);
    memcpy(exe + PKG_EXE_FIND, kPackageFindPin, sizeof kPackageFindPin);
    void *system = g_reload.system, *map = g_reload.map, *engine = g_reload.engine, *resources = g_reload.resources, *list = g_reload.list;
    const uint32_t capacity = RELOAD_MAP;
    memcpy(game + PKG_SYSTEM, &system, 8);
    memcpy(g_reload.system + PKG_MAP_ENTRIES_AT, &map, 8);
    memcpy(g_reload.system + PKG_MAP_CAPACITY_AT, &capacity, 4);
    memcpy(exe + PKG_EXE_ENGINE, &engine, 8);
    memcpy(g_reload.engine + PKG_MANAGER, &g_reload.manager, 8);
    memcpy(g_reload.manager + PKG_RESOURCES, &resources, 8);
    memcpy(g_reload.resources + PKG_LIST, &list, 8);
    g_packagesGame = (uintptr_t)game; g_packagesExe = (uintptr_t)exe;
    g_packageRequest = ReloadRequest; g_packageRelease = ReloadReleaseChecked;
    g_tickState = 1; g_packagesProven = 0;
    const uint64_t id = kRefPackages[0].id;
    ReloadAfterMissions(&g_mods[0], id);
    ReloadSharedByMods(&g_mods[0], &g_mods[1], id);
    ReloadHeldByTheGame(&g_mods[0], id);
    ReloadMissionFirst(&g_mods[0], id);
    ReloadAskedOnce(&g_mods[0], id);
    ReloadLeftAlone(&g_mods[0], id);
    /* another function where the release is: nothing is requested at all */
    ReloadBegin();
    game[PKG_RELEASE] ^= 0xFF;
    g_packagesProven = 0;
    assert(ApiLoadPackage(&g_mods[0], id) == HF_PACKAGE_LOADING);
    PackagesRequest();
    assert(ApiLoadPackage(&g_mods[0], id) == 0 && g_reload.requests == 0 && strstr(g_held[0].why, "release"));
    g_heldCount = 0; g_packagesProven = 0; g_tickState = 0; g_packagesSeen = 0;
    g_packagesGame = g_packagesExe = 0; g_packageRequest = g_packageRelease = NULL;
    free(g_reload.manager);
    VirtualFree(game, 0, MEM_RELEASE); VirtualFree(exe, 0, MEM_RELEASE);
}
