/* What a search box needs of the lists (list_filter.c, menu_tabs.c) without the game: a stratagem row named with its
 * payload's designation as the picker's label finds it, the SKINS page counted as a list that is up, and its picked
 * tab asked again for a rebuild. The game's lookups are stand-ins and every text a mod text. Included by stats_test.c. */

#define LST_TITLE 0x7E570001u
#define LST_MG 0x7E570002u
#define LST_SENTRY 0x7E570003u

static uint8_t g_lstOwn[0x30], g_lstCarried[0x30], g_lstStandIn[0x238];
static uint8_t* LstRecord(uint64_t entity) { return entity == 0xB2 ? g_lstOwn : entity == 0xC3 ? g_lstCarried : NULL; }
static uint8_t* LstStandIn(uint64_t entity) { return entity == 0xA1 ? g_lstStandIn : NULL; }

/* A mod text under a given id, as the engine's text hook serves it (the fixture restores the count). */
static int LstText(const char* text, uint32_t id)
{
    if (!StableRoom(&g_textStore, (size_t)g_textCount + 1)) return 0;
    g_texts = (ModText*)g_textStore.base;
    g_texts[g_textCount++] = (ModText){id, (char*)text};
    return 1;
}

static int LstNamed(const char* want)
{
    char name[LF_NAME];
    LfStratagemName(1, name, sizeof name);
    return strcmp(name, want) == 0;
}

static void LstStratagemNames(void)
{
    static uint8_t row[0x110];
    static uint64_t payload[3] = {0, 0xA1, 0xB2};
    uint8_t* rows[2] = {NULL, row};
    uint8_t* const savedTable = g_stratagemTable;
    const int savedTexts = g_textCount;
    const uint32_t title = LST_TITLE, mg = LST_MG, sentry = LST_SENTRY, three = 3, one = 1, none = 0;
    const uint64_t carried = 0xC3;
    const uint64_t* list = payload;
    assert(LstText("Machine Gun", LST_TITLE) && LstText("MG-43", LST_MG) && LstText("A/MG-43", LST_SENTRY));
    g_stratagemTable = (uint8_t*)rows;
    memcpy(row + 0x2C, &title, 4);
    memcpy(row + 0x98, &list, 8);
    memcpy(row + 0xA0, &three, 4);
    memcpy(g_lstOwn + 0x24, &mg, 4);
    memcpy(g_lstCarried + 0x24, &sentry, 4);
    memcpy(g_lstStandIn, &carried, 8);

    g_lfRecordOf = NULL, g_lfStandInOf = NULL;
    assert(LstNamed("Machine Gun")); /* the lookups did not match: the title alone, as before */
    g_lfRecordOf = LstRecord;
    assert(LstNamed("MG-43 Machine Gun")); /* payload 0 and 1 have no record: the first that has one names it */
    g_lfStandInOf = LstStandIn;
    assert(LstNamed("MG-43 Machine Gun")); /* a stand-in record that is not set names no one */
    memcpy(g_lstStandIn + 0x22C, &one, 4);
    assert(LstNamed("A/MG-43 Machine Gun")); /* payload 1 stands for an entity with a record: it comes first */
    memcpy(g_lstCarried + 0x24, &none, 4);
    assert(LstNamed("Machine Gun")); /* the first record has no designation: the game shows the title alone too */
    memcpy(g_lstCarried + 0x24, &sentry, 4);
    char lower[LF_NAME];
    LfStratagemName(1, lower, sizeof lower);
    LfLower(lower);
    assert(LfMatches("a/mg-43", lower, "", "") && LfMatches("machine", lower, "", "") && !LfMatches("eat-17", lower, "", ""));

    const uintptr_t bad = 8; /* a payload list that cannot be read, and one with nothing in it */
    memcpy(row + 0x98, &bad, 8);
    assert(LstNamed("Machine Gun"));
    memcpy(row + 0x98, &list, 8);
    memcpy(row + 0xA0, &none, 4);
    assert(LstNamed("Machine Gun"));

    g_lfRecordOf = NULL, g_lfStandInOf = NULL;
    g_stratagemTable = savedTable;
    g_textCount = savedTexts;
}

static int g_lstPicks, g_lstInside;
static void LstTab(HfMod* mod, uint32_t tab, int selected, void* user)
{
    (void)mod, (void)tab, (void)user;
    g_lstPicks += selected ? 1 : 100;
    g_lstInside = (int)g_atCalls;
}

/* What reaches the game's select on the SKINS page, whose bar has only mods' labels (the first one's text is 1): from
 * a mod's callback the weapons page's three, else nothing. */
static void LstSkinsSelects(void)
{
    uint32_t* bar = (uint32_t*)calloc(1, AT_BAR_COUNT + 0x100);
    assert(bar != NULL);
    const uint32_t one = 1;
    memcpy((uint8_t*)bar + AT_BAR_COUNT, &one, 4);
    memcpy((uint8_t*)bar + AT_BAR_IDS, &one, 4);
    assert(!AtGameIndex(AT_ARMORY, (uintptr_t)bar, 0));
    InterlockedIncrement(&g_atCalls);
    assert(AtGameIndex(AT_ARMORY, (uintptr_t)bar, 0) && AtGameIndex(AT_ARMORY, (uintptr_t)bar, 2));
    assert(!AtGameIndex(AT_ARMORY, (uintptr_t)bar, 3) && !AtGameIndex(AT_ARMORY, (uintptr_t)bar, 0xFFFFFFFFu));
    InterlockedDecrement(&g_atCalls);
    free(bar);
}

static void LstSkinsPage(void)
{
    static HfMod mod;
    uint8_t* screen = (uint8_t*)calloc(1, LF_GRID_TYPE + 8);
    assert(screen != NULL && g_atCount < AT_TABS);
    static const uint32_t types[4] = {1, 3, 4, 0xFFFFFFFFu};
    for (int i = 0; i < 4; i++) memcpy(screen + LF_TAB_TYPES + (size_t)i * 0x3010u, &types[i], 4);
    uint32_t built = 3;
    screen[0x34] = 1;
    memcpy(screen + LF_GRID_TYPE, &built, 4);
    const int savedSkins = g_atSkins;
    const uint32_t savedCount = g_atCount, savedActive = g_atActive;
    g_atSkins = 0;
    assert(LfArmoryTab((uintptr_t)screen) == 1);
    built = 2; /* the type a SKINS tab's mod builds: no tab of the weapons page has it */
    memcpy(screen + LF_GRID_TYPE, &built, 4);
    assert(LfArmoryTab((uintptr_t)screen) == -1 && !AtSkinsRepick());
    g_atSkins = 2;
    assert(LfArmoryTab((uintptr_t)screen) == LF_TAB_SKINS);
    screen[0x34] = 0; /* the overview: no list */
    assert(LfArmoryTab((uintptr_t)screen) == -1);
    /* the state line is logged again for another tab or another band, and not for the same state */
    assert(LfSeenKey(3, LF_TAB_SKINS, 56) != LfSeenKey(3, 2, 56) && LfSeenKey(3, LF_TAB_SKINS, 56) != LfSeenKey(3, LF_TAB_SKINS, 0));
    assert(LfSeenKey(0, -1, 0) == 0 && LfSeenKey(3, LF_TAB_SKINS, 56) == LfSeenKey(3, LF_TAB_SKINS, 56) && LfSeenKey(1, 0, 0) != LfSeenKey(0, -1, 0));

    const uint32_t handle = g_atCount + 1;
    g_atTabs[g_atCount++] = (AtTab){&mod, LstTab, NULL, HF_MENU_TABS_ARMORY_SKINS, 1, handle};
    g_lstPicks = 0;
    g_atActive = 0;
    assert(!AtSkinsRepick() && g_lstPicks == 0); /* no tab followed yet: no one to ask */
    LstSkinsSelects();
    g_atActive = handle;
    assert(AtSkinsRepick() && g_lstPicks == 1 && g_lstInside == 1 && g_atCalls == 0); /* selected 1, inside a callback */
    g_atTabs[savedCount].kind = HF_MENU_TABS_ARMORY_WEAPONS; /* only a SKINS tab builds that page's grid */
    assert(!AtSkinsRepick() && g_lstPicks == 1);
    g_atTabs[savedCount].kind = HF_MENU_TABS_ARMORY_SKINS;
    mod.removing = 1;
    assert(!AtSkinsRepick() && g_lstPicks == 1);
    mod.removing = 0;
    g_atSkins = 0;
    assert(!AtSkinsRepick() && g_lstPicks == 1);

    g_atCount = savedCount, g_atActive = savedActive, g_atSkins = savedSkins;
    free(screen);
}

static int g_lstClears;
static void LstClear(uintptr_t column)
{
    (void)column;
    g_lstClears++;
}

/* A mod that rebuilds an open list itself clears the column outside HellForge's builds: the height keeps the open
 * list's band, and with no list open it is the game's. */
static void LstClearKeepsBand(void)
{
    static HfMod mod;
    volatile float heights[2] = {738, 528};
    volatile float* const savedHeights = g_lfHeights;
    const LfClearFn savedClear = g_lfClear;
    const int savedWidgets = g_lfWidgets, savedBuild = g_lfWeaponBuild;
    const uint32_t savedBands = g_lfBandCount, weapons = g_lfState[0].open, armour = g_lfState[2].open;
    g_lfHeights = heights, g_lfClear = LstClear, g_lfWidgets = 1, g_lfWeaponBuild = 0, g_lstClears = 0;
    g_lfBandCount = 1;
    const LfBand savedBand = g_lfBands[0];
    g_lfBands[0] = (LfBand){.mod = &mod, .list = HF_LIST_ARMORY_ARMOUR, .height = 56};
    g_lfState[0].open = 0, g_lfState[2].open = 1;
    LfClear(0);
    assert(heights[0] == 682 && g_lstClears == 1);
    g_lfState[0].open = 1, g_lfState[2].open = 0; /* the weapons' list has no band */
    LfClear(0);
    assert(heights[0] == 738);
    g_lfBands[0].list = HF_LIST_ARMORY_WEAPONS;
    LfClear(0);
    assert(heights[0] == 682);
    g_lfState[0].open = 0;
    LfClear(0);
    assert(heights[0] == 738 && heights[1] == 528 && g_lstClears == 4);
    g_lfBands[0] = savedBand, g_lfBandCount = savedBands;
    g_lfState[0].open = weapons, g_lfState[2].open = armour;
    g_lfHeights = savedHeights, g_lfClear = savedClear, g_lfWidgets = savedWidgets, g_lfWeaponBuild = savedBuild;
}

static void ListSearchFixture(void)
{
    LstClearKeepsBand();
    LstStratagemNames();
    LstSkinsPage();
}
