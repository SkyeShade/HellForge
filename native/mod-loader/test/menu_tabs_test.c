/* SDK 22 (registry.c ApiAddText and ApiSetText, menu_tabs.c): a mod's own texts (one id a key, a new text in the same
 * entry, the room one mod has, a game text answered anew) and its menu tabs: the refusals, the room each bar has after
 * its vanilla labels, the list a bar shows, the callbacks as the selection moves, the game's selects kept from a mod's
 * label, and a mod taken out. The bars and the label lists are stand-ins; the game's own label calls are not run here.
 * Included by stats_test.c. */

static void ApiTextsFixture(void)
{
    HfMod a = {0}, b = {0}, c = {0}; strcpy(a.id, "test.a"); strcpy(b.id, "test.b"); strcpy(c.id, "test.c");
    LONG before = g_apiTextCount;
    int shared = g_textCount;
    uint32_t id = ApiAddText(&a, "tab", "SUPPORT");
    assert(id != 0 && g_apiTextCount == before + 1 && !strcmp(TextDetour(id, NULL, NULL, NULL), "SUPPORT"));
    /* the key again: the same id and entry, with the text it names now */
    assert(ApiAddText(&a, "tab", "SUPPORT") == id && g_apiTextCount == before + 1);
    assert(ApiAddText(&a, "tab", "GEAR") == id && g_apiTextCount == before + 1 && !strcmp(TextDetour(id, NULL, NULL, NULL), "GEAR"));
    uint32_t other = ApiAddText(&b, "tab", "SUPPORT"); /* another mod's key of the same name is its own */
    assert(other != 0 && other != id && g_apiTextCount == before + 2 && !strcmp(TextDetour(id, NULL, NULL, NULL), "GEAR"));
    char longKey[300];
    memset(longKey, 'k', sizeof longKey - 1); longKey[sizeof longKey - 1] = 0;
    assert(!ApiAddText(NULL, "tab", "x") && !ApiAddText(&a, NULL, "x") && !ApiAddText(&a, "", "x") && !ApiAddText(&a, "tab", NULL) &&
        !ApiAddText(&a, "tab", "") && !ApiAddText(&a, longKey, "x") && g_apiTextCount == before + 2);
    /* one mod's room: its keys past it are refused, a text for a key it has is not, and other mods keep theirs */
    char key[16];
    for (int i = 0; i < REG_API_TEXTS_A_MOD; i++) { snprintf(key, sizeof key, "k%d", i); assert(ApiAddText(&c, key, "x") != 0); }
    assert(!ApiAddText(&c, "one more", "x") && ApiAddText(&c, "k0", "y") != 0 && ApiAddText(&b, "another", "x") != 0);
    assert(g_textCount == shared); /* none of it in the weapons' and stratagems' texts, which a live change rolls back */
    InterlockedExchange(&g_apiTextCount, before);
}

static uint32_t g_atTestSelected, g_atTestSelects;
static void AtTestSelect(uintptr_t screen, uint32_t index) { g_atTestSelected = index; g_atTestSelects++; }
static void AtTestLoadoutSelect(uintptr_t screen, uint32_t index, uint8_t sound) { g_atTestSelected = index; g_atTestSelects++; }
static char g_atTestCalls[64];
static void AtTestTab(HfMod* mod, uint32_t tab, int selected, void* user)
{
    size_t n = strlen(g_atTestCalls);
    snprintf(g_atTestCalls + n, sizeof g_atTestCalls - n, "%s%u%c", (const char*)user, tab, selected ? '+' : '-');
}

/* A bar showing a list's vanilla labels and then extra ones, with the index-th selected. */
static void AtTestBar(uint8_t* bar, int list, const uint32_t* extra, uint32_t extras, uint32_t index)
{
    uint32_t count = kAtLists[list].count + extras;
    memcpy(bar + AT_BAR_IDS, (const void*)(g_atGame + kAtLists[list].ids), 4u * kAtLists[list].count);
    if (extras) memcpy(bar + AT_BAR_IDS + 4u * kAtLists[list].count, extra, 4u * extras);
    memcpy(bar + AT_BAR_COUNT, &count, 4);
    memcpy(bar + AT_BAR_INDEX, &index, 4);
}

/* The label lists where game.dll has them, each with ids of its own. */
static uint8_t* AtTestGame(void)
{
    static const uint32_t pages[] = {0x21E6000u, 0x21E9000u, 0x328C000u, 0x32D4000u, 0x32E2000u, 0x3310000u, 0x3311000u};
    uint8_t* game = VirtualAlloc(NULL, 0x3312000, MEM_RESERVE, PAGE_NOACCESS);
    assert(game != NULL);
    for (size_t i = 0; i < sizeof pages / sizeof pages[0]; i++) assert(VirtualAlloc(game + pages[i], 0x1000, MEM_COMMIT, PAGE_READWRITE) != NULL);
    for (uint32_t list = 0; list < AT_LISTS; list++)
        for (uint32_t k = 0; k < kAtLists[list].count; k++)
        {
            uint32_t label = 0x1000u * (list + 1) + k;
            memcpy(game + kAtLists[list].ids + 4u * k, &label, 4);
        }
    return game;
}

/* add_menu_tab's refusals, then the tabs the fixture follows: a's and b's on the weapons page, which they fill, and
 * a's two on the cosmetics page, all it has room for. */
static void AtTestTabs(HfMod* a, HfMod* b, uint32_t* first, uint32_t* second)
{
    static char ua[] = "a", ub[] = "b";
    strcpy(g_build, "1"); /* another game build: refused at the call, so the mod can show its own UI */
    assert(!ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "SUPPORT", AtTestTab, ua));
    strcpy(g_build, "25480438");
    assert(!ApiAddMenuTab(a, AT_KINDS, "SUPPORT", AtTestTab, ua) && !ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "", AtTestTab, ua) &&
        !ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "SUPPORT", NULL, ua));
    a->removing = 1; assert(!ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "SUPPORT", AtTestTab, ua)); a->removing = 0;
    g_atState = -1; assert(!ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "SUPPORT", AtTestTab, ua)); g_atState = 1;
    assert(g_atCount == 0);

    *first = ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "SUPPORT", AtTestTab, ua);
    *second = ApiAddMenuTab(b, HF_MENU_TABS_ARMORY_WEAPONS, "GEAR", AtTestTab, ub);
    assert(*first != 0 && *second != 0 && *first != *second);
    assert(ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "T3", AtTestTab, ua) && ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "T4", AtTestTab, ua) &&
        ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_WEAPONS, "T5", AtTestTab, ua) && !ApiAddMenuTab(b, HF_MENU_TABS_ARMORY_WEAPONS, "T6", AtTestTab, ub));
    assert(ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_COSMETICS, "C1", AtTestTab, ua) && ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_COSMETICS, "C2", AtTestTab, ua) &&
        !ApiAddMenuTab(a, HF_MENU_TABS_ARMORY_COSMETICS, "C3", AtTestTab, ua));
}

static void MenuTabsFixture(void)
{
    HfMod a = {0}, b = {0}; strcpy(a.id, "test.a"); strcpy(b.id, "test.b");
    char build[sizeof g_build], want[64];
    strcpy(build, g_build);
    int state = g_atState;
    uintptr_t game = g_atGame;
    AtSelectFn select = g_atSelect;
    AtLoadoutSelectFn loadoutSelect = g_atLoadoutSelect;
    LONG ticking = InterlockedExchange(&g_atTicking, 1); /* no tick is registered: the fixture follows the bar itself */
    LONG texts = g_apiTextCount;
    g_atCount = 0; g_atActive = 0; g_atState = 0;
    uint32_t first, second, count, ids[AT_LABELS];
    AtTab tabs[AT_LABELS];
    AtTestTabs(&a, &b, &first, &second);
    assert(AtTabsOf(HF_MENU_TABS_ARMORY_WEAPONS, tabs) == 5 && tabs[0].handle == first && tabs[1].handle == second && tabs[0].mod == &a && tabs[1].mod == &b);
    assert(AtTabsOf(HF_MENU_TABS_ARMORY_ARMOUR, tabs) == 0 && AtTabsOf(HF_MENU_TABS_ARMORY_COSMETICS, tabs) == 2);
    AtTabsOf(HF_MENU_TABS_ARMORY_WEAPONS, tabs);
    uint32_t labels[2] = {tabs[0].text, tabs[1].text}, strange[2] = {tabs[0].text, 0x9999u};
    assert(labels[0] != 0 && labels[1] != 0 && labels[0] != labels[1]);

    /* the list a bar shows: by its vanilla labels, with or without mods' after them; none for an empty or unknown bar */
    g_atGame = (uintptr_t)AtTestGame();
    uint8_t* screen = calloc(1, kAtBars[AT_LOADOUT].bar + AT_BAR_INDEX + 8);
    uint8_t* bar = screen + kAtBars[AT_ARMORY].bar;
    assert(screen != NULL && AtShown(AT_ARMORY, (uintptr_t)bar, &count, ids) == -1);
    AtTestBar(bar, HF_MENU_TABS_ARMORY_WEAPONS, NULL, 0, 0);
    assert(AtShown(AT_ARMORY, (uintptr_t)bar, &count, ids) == HF_MENU_TABS_ARMORY_WEAPONS && count == 3);
    AtTestBar(bar, HF_MENU_TABS_ARMORY_COSMETICS, labels, 2, 0);
    assert(AtShown(AT_ARMORY, (uintptr_t)bar, &count, ids) == HF_MENU_TABS_ARMORY_COSMETICS && count == 8 && ids[7] == labels[1]);
    count = AT_LABELS + 1; memcpy(bar + AT_BAR_COUNT, &count, 4);
    assert(AtShown(AT_ARMORY, (uintptr_t)bar, &count, ids) == -1);
    AtTestBar(bar, HF_MENU_TABS_ARMORY_WEAPONS, labels, 2, 0);
    bar[AT_BAR_IDS] ^= 0xFF; /* a first label that is no list's */
    assert(AtShown(AT_ARMORY, (uintptr_t)bar, &count, ids) == -1);

    /* the selection: nothing on a vanilla label; onto a mod's tab, its callback; from one to another, off then on; the
     * Armory closed, off */
    AtTestBar(bar, HF_MENU_TABS_ARMORY_WEAPONS, labels, 2, 1);
    g_atTestCalls[0] = 0;
    AtFollow(AT_ARMORY, (uintptr_t)bar);
    assert(g_atActive == 0 && !g_atTestCalls[0]);
    AtTestBar(bar, HF_MENU_TABS_ARMORY_WEAPONS, labels, 2, 3);
    AtFollow(AT_ARMORY, (uintptr_t)bar); AtFollow(AT_ARMORY, (uintptr_t)bar);
    snprintf(want, sizeof want, "a%u+", first);
    assert(g_atActive == first && !strcmp(g_atTestCalls, want));
    AtTestBar(bar, HF_MENU_TABS_ARMORY_WEAPONS, labels, 2, 4);
    g_atTestCalls[0] = 0;
    AtFollow(AT_ARMORY, (uintptr_t)bar);
    snprintf(want, sizeof want, "a%u-b%u+", first, second);
    assert(g_atActive == second && !strcmp(g_atTestCalls, want));
    g_atTestCalls[0] = 0;
    AtFollow(-1, 0);
    snprintf(want, sizeof want, "b%u-", second);
    assert(g_atActive == 0 && !strcmp(g_atTestCalls, want));
    AtTestBar(bar, HF_MENU_TABS_ARMORY_WEAPONS, strange, 2, 4); /* a label there that is not the tab's: nobody's */
    g_atTestCalls[0] = 0;
    AtFollow(AT_ARMORY, (uintptr_t)bar);
    assert(g_atActive == 0 && !g_atTestCalls[0]);

    /* the game's select runs for its own labels only: a mod's index is past the game's tab records */
    AtTestBar(bar, HF_MENU_TABS_ARMORY_WEAPONS, labels, 2, 3);
    g_atSelect = AtTestSelect; g_atTestSelects = 0;
    AtSelectDetour((uintptr_t)screen, 2);
    assert(g_atTestSelects == 1 && g_atTestSelected == 2 && g_atActive == first);
    AtSelectDetour((uintptr_t)screen, 3); AtSelectDetour((uintptr_t)screen, 7);
    assert(g_atTestSelects == 1);

    /* the Loadout: a bar of its own, two vanilla lists (2 labels, or the first alone), room for 6; its select is kept
     * from a mod's label too, and another screen's bar never matches its lists */
    static char ul[] = "l";
    uint32_t loadout = ApiAddMenuTab(&b, HF_MENU_TABS_LOADOUT, "MODS", AtTestTab, ul);
    assert(loadout != 0 && AtVanilla(HF_MENU_TABS_LOADOUT) == 2 && AtVanilla(HF_MENU_TABS_INFO_TERMINAL) == 1);
    uint8_t* deck = screen + kAtBars[AT_LOADOUT].bar;
    uint32_t mods[1] = {0};
    AtTabsOf(4, tabs); mods[0] = tabs[0].text;
    AtTestBar(deck, 5, mods, 1, 0); /* the one-label list, then the mod's; the game's label selected */
    assert(AtShown(AT_LOADOUT, (uintptr_t)deck, &count, ids) == 5 && count == 2);
    assert(AtShown(AT_ARMORY, (uintptr_t)deck, &count, ids) == -1);
    g_atLoadoutSelect = AtTestLoadoutSelect; g_atTestSelects = 0; g_atTestCalls[0] = 0;
    AtLoadoutSelectDetour((uintptr_t)screen, 0, 1); /* the game's own label: its select runs; the Armory's tab is left */
    assert(g_atTestSelects == 1 && g_atTestSelected == 0 && g_atActive == 0);
    AtTestBar(deck, 5, mods, 1, 1);
    AtLoadoutSelectDetour((uintptr_t)screen, 1, 1); /* the mod's: kept from the game's select */
    snprintf(want, sizeof want, "a%u-l%u+", first, loadout);
    assert(g_atTestSelects == 1 && g_atActive == loadout && !strcmp(g_atTestCalls, want));
    AtFollow(-1, 0);

    /* a mod taken out: its tabs go and the selection with them; the other mod's stay, and a new tab gets a new handle */
    AtForget(&a);
    assert(g_atActive == 0 && AtTabsOf(HF_MENU_TABS_ARMORY_WEAPONS, tabs) == 1 && tabs[0].handle == second && AtTabsOf(HF_MENU_TABS_ARMORY_COSMETICS, tabs) == 0);
    static char again[] = "a";
    uint32_t next = ApiAddMenuTab(&a, HF_MENU_TABS_ARMORY_WEAPONS, "SUPPORT", AtTestTab, again);
    assert(next > second && next != first && AtTabsOf(HF_MENU_TABS_ARMORY_WEAPONS, tabs) == 2 && tabs[1].text == labels[0]);

    VirtualFree((void*)g_atGame, 0, MEM_RELEASE); free(screen);
    g_atCount = 0; g_atActive = 0; g_atState = state; g_atGame = game; g_atSelect = select; g_atLoadoutSelect = loadoutSelect;
    strcpy(g_build, build);
    InterlockedExchange(&g_apiTextCount, texts);
    InterlockedExchange(&g_atTicking, ticking);
}
