/* SDK 22, add_menu_tab: mods' labels on the game's own tab bars, for game.dll build 25480438. Each bar is one widget
 * (labels +0xDFE8, count +0xE068, selected +0xE06C) inside a menu screen; the screen reacts to the bar's tab change with
 * its own code. Where that code would use a mod's index, its select is hooked and returns before it; where it ignores
 * an index past its own labels, nothing is hooked. Included at the end of world_calls.c (its menu reads and pins).
 * Layout: docs/internals-world.md "The game's tab bars". */

#define AT_SET 0x17AAC50u  /* (bar, ids, count): the bar's labels, up to 8 text ids (called, never hooked) */
#define AT_PICK 0x17ABFC0u /* (bar, index, u8, u8): the bar's selected label */
#define AT_BAR_IDS 0xDFE8u
#define AT_BAR_COUNT 0xE068u
#define AT_BAR_INDEX 0xE06Cu
#define AT_LABELS 8u
#define AT_TABS 48u

#define AT_ARMORY_SELECT 0x14570B0u  /* (screen, index): the Armory's tab select; a mod's index never reaches it */
#define AT_ARMORY_OPEN 0x1457350u    /* (screen, open): opens or closes a category's page and sets the bar's labels */
#define AT_ARMORY_INPUT 0x1457A10u   /* (screen, input, ...): the Armory's input; sets the weapon labels after the grid */
#define AT_LOADOUT_SELECT 0x1470D90u /* (screen, index, u8): the Loadout's tab select; a mod's index never reaches it */

/* The screens with a bar: the menu state that shows it, where the menu object (WC_MENU) keeps the screen, and the bar
 * inside it (screen + sub + bar). */
typedef struct AtBar { uint32_t menu, screen, sub, bar; } AtBar;
enum { AT_ARMORY, AT_LOADOUT, AT_STATION, AT_CUSTOMIZE, AT_TERMINAL, AT_BARS };
static const AtBar kAtBars[AT_BARS] = {
    [AT_ARMORY] = {HF_MENU_ARMORY, 0x60u, 0, 0x570u}, [AT_LOADOUT] = {11u, 0xB0u, 0, 0xF950u},
    [AT_STATION] = {32u, 0x150u, 0, 0x10F8u}, [AT_CUSTOMIZE] = {HF_MENU_CUSTOMIZE, 0x158u, 0x660u, 0x4D0u},
    [AT_TERMINAL] = {34u, 0x68u, 0, 0x4D8u}};

/* Each label list a bar shows: its ids in game.dll as the code that sets it names them, and the HF_MENU_TABS_ value a
 * mod adds to. A value with two lists (the Loadout's) lists the longer first: the shorter is its start. */
typedef struct AtList { uint32_t bar, ids, count, tabs; } AtList;
static const AtList kAtLists[] = {
    {AT_ARMORY, 0x32E2688u, 5, HF_MENU_TABS_ARMORY_CATEGORIES}, {AT_ARMORY, 0x33108B0u, 3, HF_MENU_TABS_ARMORY_WEAPONS},
    {AT_ARMORY, 0x33111F0u, 3, HF_MENU_TABS_ARMORY_ARMOUR}, {AT_ARMORY, 0x32D4E28u, 6, HF_MENU_TABS_ARMORY_COSMETICS},
    {AT_LOADOUT, 0x32E26E8u, 2, HF_MENU_TABS_LOADOUT}, {AT_LOADOUT, 0x32E26E8u, 1, HF_MENU_TABS_LOADOUT},
    {AT_STATION, 0x21E9D00u, 3, HF_MENU_TABS_SPACE_STATION}, {AT_CUSTOMIZE, 0x21E6738u, 2, HF_MENU_TABS_CUSTOMIZE},
    {AT_TERMINAL, 0x328C9ECu, 1, HF_MENU_TABS_INFO_TERMINAL}};
#define AT_LISTS (sizeof kAtLists / sizeof kAtLists[0])
#define AT_KINDS (HF_MENU_TABS_INFO_TERMINAL + 1u)

static const ActPin kAtPins[] = {
    /* The Armory: its select, page open and input, the lists they set and the bar's fields. */
    {0, AT_ARMORY_SELECT, "48895c2418574883ec2080793400488b"}, {0, AT_ARMORY_OPEN, "4056574883ec280fb6f2488bf9385134"},
    {0, AT_ARMORY_INPUT, "4c894424185355574883ec30488bf949"}, {0, 0x1457A61u, "488db770050000488bcee8"},
    {0, 0x1457A75u, "8b97dce50000488bcfe8"}, {0, 0x14573AFu, "488d9f70050000"},
    {0, 0x145740Du, "41b805000000488d156eb2e801"}, {0, 0x145764Du, "41b803000000488d155692eb01"},
    {0, 0x145747Eu, "41b803000000488d15659deb01"}, {0, 0x14573BEu, "41b806000000488d155ddae701"},
    {0, 0x17AAC85u, "4489a968e00000"}, {0, 0x17AAC99u, "4881c1e8df0000"}, {0, 0x17ABFD4u, "4863816ce00000"},
    /* The Loadout (menu +0xB0): its bar's update reads the index into its select; its labels. */
    {0, 0x14ACE0Cu, "488b89b0000000"}, {0, 0x146D503u, "488d8f50f90000"}, {0, 0x146D519u, "8b9fbcd90100"},
    {0, 0x146D53Eu, "8bd3488bcfe848380000"}, {0, AT_LOADOUT_SELECT, "4c8bdc55535641544157498d6ba84881"},
    {0, 0x1465B9Eu, "488d1543cbe70141b801000000"},
    /* The Democracy Space Station (menu +0x150): index 0..2 picks a page, any other leaves it; its labels. */
    {0, 0x14AD6C4u, "488b8950010000"}, {0, 0x149263Bu, "488d8bf8100000"}, {0, 0x1492652u, "8b8b64f10000"},
    {0, 0x19E987Eu, "41b803000000488d1575048000"},
    /* The weapon customization (menu +0x158, its tabs part +0x660): index 0 or 1 acts, any other leaves it. */
    {0, 0x14AD6D5u, "488bb158010000488d8e60060000"}, {0, 0x19FE195u, "488d8fd0040000"}, {0, 0x19FE1ACu, "8b8f3ce50000"},
    {0, 0x19FD7C3u, "41b802000000488d15688f7e00"},
    /* The Info Terminal (menu +0x68): a tab change does nothing there; its one label. */
    {0, 0x14AD76Bu, "488b71684c8bc7488d8ed8040000"}, {0, 0x1494B4Bu, "41b801000000488d15947edf01"}};

typedef struct AtTab { HfMod* mod; HfMenuTabCallback callback; void* user; uint32_t kind, text, handle; } AtTab;
typedef void (*AtSelectFn)(uintptr_t screen, uint32_t index);
typedef void (*AtLoadoutSelectFn)(uintptr_t screen, uint32_t index, uint8_t sound);
typedef void (*AtOpenFn)(uintptr_t screen, uint8_t open);
typedef uint64_t (*AtInputFn)(uintptr_t screen, void* input, void* a, void* b);
typedef void (*AtSetFn)(uintptr_t bar, const uint32_t* ids, uint32_t count);
typedef void (*AtPickFn)(uintptr_t bar, uint32_t index, uint8_t a, uint8_t b);

static AtTab g_atTabs[AT_TABS];
static uint32_t g_atCount, g_atNextHandle = 1; /* a handle is never given twice: tabs leave the table (AtForget) */
static SRWLOCK g_atLock = SRWLOCK_INIT;
static HfMod g_atMod; /* the loader's own tick: installs the hooks and follows the bar on show */
static volatile LONG g_atTicking;
static int g_atState; /* 0 not installed, 1 hooked, -1 off (modloader.log says why) */
static uintptr_t g_atGame;
static uint32_t g_atActive; /* the handle of the mod tab a bar has selected, 0 none */
static AtSelectFn g_atSelect;
static AtLoadoutSelectFn g_atLoadoutSelect;
static AtOpenFn g_atOpen;
static AtInputFn g_atInput;

/* The vanilla labels a kind's bar shows at most: its mods get the rest of the 8. */
static uint32_t AtVanilla(uint32_t kind)
{
    uint32_t most = 0;
    for (uint32_t i = 0; i < AT_LISTS; i++)
        if (kAtLists[i].tabs == kind && kAtLists[i].count > most) most = kAtLists[i].count;
    return most;
}

/* The list a bar shows (its vanilla labels first, as the game set them), and how many labels it has; -1 none. */
static int AtShown(int bar, uintptr_t at, uint32_t* count, uint32_t ids[AT_LABELS])
{
    if (SafeRead(at + AT_BAR_COUNT, count, 4) || *count == 0 || *count > AT_LABELS || SafeRead(at + AT_BAR_IDS, ids, 4u * *count)) return -1;
    for (int list = 0; list < (int)AT_LISTS; list++)
    {
        uint32_t vanilla[AT_LABELS];
        if ((int)kAtLists[list].bar == bar && kAtLists[list].count <= *count &&
            !SafeRead(g_atGame + kAtLists[list].ids, vanilla, 4u * kAtLists[list].count) &&
            memcmp(vanilla, ids, 4u * kAtLists[list].count) == 0) return list;
    }
    return -1;
}

/* The mod tabs of a list, in the order they were added: how many fit on the bar after its vanilla labels. */
static uint32_t AtTabsOf(int list, AtTab out[AT_LABELS])
{
    if (list < 0) return 0;
    uint32_t n = 0, room = AT_LABELS - kAtLists[list].count;
    AcquireSRWLockShared(&g_atLock);
    for (uint32_t i = 0; i < g_atCount && n < room; i++)
        if (g_atTabs[i].kind == kAtLists[list].tabs) out[n++] = g_atTabs[i];
    ReleaseSRWLockShared(&g_atLock);
    return n;
}

/* The mods' labels put after the vanilla ones whenever the game set the vanilla list alone, keeping the selection. */
static void AtLabels(int bar, uintptr_t at)
{
    uint32_t count, ids[AT_LABELS], index;
    AtTab tabs[AT_LABELS];
    int list = AtShown(bar, at, &count, ids);
    if (list < 0 || count != kAtLists[list].count) return;
    uint32_t n = AtTabsOf(list, tabs);
    if (n == 0 || SafeRead(at + AT_BAR_INDEX, &index, 4)) return;
    for (uint32_t i = 0; i < n; i++) ids[count + i] = tabs[i].text;
    ((AtSetFn)(g_atGame + AT_SET))(at, ids, count + n);
    ((AtPickFn)(g_atGame + AT_PICK))(at, index < count + n ? index : 0, 1, 1);
}

/* 1 when a select's index is one of the game's labels on the bar shown (or the bar is not one of ours to judge). */
static int AtGameIndex(int bar, uintptr_t at, uint32_t index)
{
    uint32_t count, ids[AT_LABELS];
    int list = AtShown(bar, at, &count, ids);
    return list < 0 || index < kAtLists[list].count;
}

/* The callbacks when a bar's selection moved onto or off a mod's tab (at 0: no bar of ours is shown). */
static void AtFollow(int bar, uintptr_t at)
{
    uint32_t count, ids[AT_LABELS], index = 0, want = 0;
    AtTab tabs[AT_LABELS], was = {0}, now = {0};
    int list = at ? AtShown(bar, at, &count, ids) : -1;
    if (list >= 0 && !SafeRead(at + AT_BAR_INDEX, &index, 4) && index >= kAtLists[list].count && index < count)
    {
        uint32_t n = AtTabsOf(list, tabs), k = index - kAtLists[list].count;
        if (k < n && tabs[k].text == ids[index]) { now = tabs[k]; want = now.handle; }
    }
    if (want == g_atActive) return;
    AcquireSRWLockShared(&g_atLock);
    for (uint32_t i = 0; i < g_atCount; i++) if (g_atTabs[i].handle == g_atActive) was = g_atTabs[i];
    ReleaseSRWLockShared(&g_atLock);
    g_atActive = want;
    if (was.callback) was.callback(was.mod, was.handle, 0, was.user);
    if (now.callback) now.callback(now.mod, now.handle, 1, now.user);
}

/* A click or Q/E onto a mod's label: the Armory's select would read a tab record past its own, so it is not called. */
static void AtSelectDetour(uintptr_t screen, uint32_t index)
{
    uintptr_t at = screen + kAtBars[AT_ARMORY].bar;
    if (AtGameIndex(AT_ARMORY, at, index)) g_atSelect(screen, index);
    AtFollow(AT_ARMORY, at);
}

/* The same on the Loadout: its select would take a mod's index as one of its own pages. */
static void AtLoadoutSelectDetour(uintptr_t screen, uint32_t index, uint8_t sound)
{
    uintptr_t at = screen + kAtBars[AT_LOADOUT].bar;
    if (AtGameIndex(AT_LOADOUT, at, index)) g_atLoadoutSelect(screen, index, sound);
    AtFollow(AT_LOADOUT, at);
}

static void AtOpenDetour(uintptr_t screen, uint8_t open)
{
    g_atOpen(screen, open);
    AtLabels(AT_ARMORY, screen + kAtBars[AT_ARMORY].bar);
    AtFollow(AT_ARMORY, screen + kAtBars[AT_ARMORY].bar);
}

static uint64_t AtInputDetour(uintptr_t screen, void* input, void* a, void* b)
{
    uint64_t result = g_atInput(screen, input, a, b);
    AtLabels(AT_ARMORY, screen + kAtBars[AT_ARMORY].bar);
    AtFollow(AT_ARMORY, screen + kAtBars[AT_ARMORY].bar);
    return result;
}

/* The bar of the screen the menu shows, if it is one of ours: its kind (AT_...) and address, else -1. */
static int AtOnShow(uintptr_t* at)
{
    uintptr_t object, screen;
    *at = 0;
    if (!EvpPtr(g_atGame + WC_MENU, &object)) return -1;
    uint32_t state = EvpU32(object, 0);
    for (int bar = 0; bar < AT_BARS; bar++)
    {
        if (kAtBars[bar].menu != state) continue;
        if (!EvpPtr(object + kAtBars[bar].screen, &screen) || screen == 0) return -1;
        *at = screen + kAtBars[bar].sub + kAtBars[bar].bar;
        return bar;
    }
    return -1;
}

/* Each mod that was given a handle before the menus' code could be checked reads the refusal in its own log. */
static void AtSayOff(const char* why)
{
    AtTab tabs[AT_TABS];
    AcquireSRWLockShared(&g_atLock);
    uint32_t count = g_atCount;
    memcpy(tabs, g_atTabs, sizeof tabs[0] * count);
    ReleaseSRWLockShared(&g_atLock);
    for (uint32_t i = 0; i < count; i++) ApiLog(tabs[i].mod, "add_menu_tab: tab %u is not shown: %s", tabs[i].handle, why);
}

static void AtInstall(void)
{
    g_atGame = ApiModuleBase("game.dll", NULL);
    const char* why = NULL;
    if (!g_atGame || strcmp(g_build, "25480438")) why = "unsupported game build";
    else if (!ActPins(g_atGame, kWcArmoryPins, 1) || !ActPins(g_atGame, kAtPins, sizeof kAtPins / sizeof kAtPins[0])) why = "the menus' code is not the reviewed one";
    else if (LoaderHook("menu tabs: armory select", g_atGame + AT_ARMORY_SELECT, (void*)AtSelectDetour, (void**)&g_atSelect) ||
             LoaderHook("menu tabs: armory page", g_atGame + AT_ARMORY_OPEN, (void*)AtOpenDetour, (void**)&g_atOpen) ||
             LoaderHook("menu tabs: armory input", g_atGame + AT_ARMORY_INPUT, (void*)AtInputDetour, (void**)&g_atInput) ||
             LoaderHook("menu tabs: loadout select", g_atGame + AT_LOADOUT_SELECT, (void*)AtLoadoutSelectDetour, (void**)&g_atLoadoutSelect))
        why = "a hook could not be placed";
    g_atState = why ? -1 : 1;
    if (why) Note("menu tabs: off: %s; mods' tabs are not shown", why);
    else Note("menu tabs: on, %u mod tabs", g_atCount);
    if (why) AtSayOff(why);
}

/* A mod taken out (live_code.c, on the game thread, so no callback of it is running): its tabs leave the table, or its
 * callback would be called in a DLL that is gone and its label would keep a place on the bar. */
static void AtForget(const HfMod* mod)
{
    uint32_t kept = 0;
    AcquireSRWLockExclusive(&g_atLock);
    for (uint32_t i = 0; i < g_atCount; i++)
    {
        if (g_atTabs[i].mod != mod) g_atTabs[kept++] = g_atTabs[i];
        else if (g_atTabs[i].handle == g_atActive) g_atActive = 0;
    }
    g_atCount = kept;
    ReleaseSRWLockExclusive(&g_atLock);
}

static void AtTick(HfMod* mod, float dt, void* user)
{
    (void)mod, (void)dt, (void)user;
    if (g_atState == 0 && g_fired[HF_EVENT_GAME_LOADED]) AtInstall();
    if (g_atState <= 0) return;
    uintptr_t at;
    int bar = AtOnShow(&at);
    if (bar >= 0) AtLabels(bar, at); /* the list the screen set when it opened, or set again since */
    AtFollow(bar, at);
}

/* 1 (logged) when no tab can be added now. The build is known before any mod is set up, so a mod asking in its init
 * gets its 0 and can show its own UI. */
static int AtRefused(HfMod* mod, const char* label)
{
    if (ModGone(mod)) ApiLog(mod, "add_menu_tab(%s): refused: the mod is being taken out", label);
    else if (strcmp(g_build, "25480438")) ApiLog(mod, "add_menu_tab(%s): refused: menu tabs are for game build 25480438, not %s", label, g_build);
    else if (g_atState < 0) ApiLog(mod, "add_menu_tab(%s): refused: menu tabs are off (modloader.log says why)", label);
    else return 0;
    return 1;
}

/* SDK 22, add_menu_tab: a label of the mod's on one of the game's tab bars; its handle, or 0 refused (logged). */
static uint32_t ApiAddMenuTab(HfMod* mod, uint32_t bar, const char* label, HfMenuTabCallback on_select, void* user)
{
    if (mod == NULL || bar >= AT_KINDS || label == NULL || label[0] == 0 || on_select == NULL)
    { ApiLog(mod, "add_menu_tab: refused: it needs an HF_MENU_TABS_ bar, a label and a callback"); return 0; }
    if (AtRefused(mod, label)) return 0;
    char key[160];
    snprintf(key, sizeof key, "menu_tab/%u/%s", bar, label);
    uint32_t text = ApiAddText(mod, key, label), handle = 0, taken = 0;
    if (text == 0) return 0;
    AcquireSRWLockExclusive(&g_atLock);
    for (uint32_t i = 0; i < g_atCount; i++) taken += g_atTabs[i].kind == bar;
    if (g_atCount < AT_TABS && taken < AT_LABELS - AtVanilla(bar))
    {
        handle = g_atNextHandle++;
        g_atTabs[g_atCount++] = (AtTab){mod, on_select, user, bar, text, handle};
    }
    ReleaseSRWLockExclusive(&g_atLock);
    if (handle == 0) { ApiLog(mod, "add_menu_tab(%s): refused: that bar holds %u labels, and mods took the rest", label, AT_LABELS); return 0; }
    if (InterlockedExchange(&g_atTicking, 1) == 0)
    {
        g_atMod.api = &g_api;
        snprintf(g_atMod.id, sizeof g_atMod.id, "hellforge.menu-tabs");
        g_atMod.log = g_log;
        g_atMod.loaded = 1;
        ApiOnGameThread(&g_atMod, AtTick, NULL);
    }
    ApiLog(mod, "add_menu_tab(%s): tab %u on bar %u", label, handle, bar);
    return handle;
}
