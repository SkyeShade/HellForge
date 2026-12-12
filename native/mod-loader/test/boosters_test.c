/* New boosters (boosters.c) on a synthetic game image: the refusals, one site not as reviewed moving nothing, the move, the
 * bounds, the rows, content, find, the backend's entries and the base effect. Included by stats_test.c after
 * explosions_test.c. */

static uint32_t g_fakeActive; /* the value the stand-in IsBoosterActive answers 1 for */
static uint8_t FakeBoosterActive(uint64_t unused, uint32_t booster) { return booster == g_fakeActive; }

/* The synthetic image: the vanilla rows (id, a granted stratagem and a package on row 20, a tuning) and every site and
 * bound as the reviewed build has them. */
static uint8_t* BoosterGame(void)
{
    uint8_t* game = ContentGame(0x3800000);
    uintptr_t g = (uintptr_t)game;
    for (uint32_t i = 0; i < BOOSTER_ROWS; i++)
    {
        uint8_t* row = game + BOOSTER_TABLE + i * BOOSTER_ROW;
        memcpy(row, &kBoosterIds[i], 4);
        *(float*)(row + 8) = (float)i;
        row[BST_ENABLED] = 1;
        *(uint32_t*)(row + BST_TITLE) = 0x7000 + i;
        *(uint32_t*)(row + BST_DESCRIPTION) = 0x8000 + i;
        *(uint64_t*)(row + BST_ICON) = 0x5000000000ull + i;
        *(uint32_t*)(row + BST_NUMBER) = i == 13 ? 3 : 0;
    }
    *(uint32_t*)(game + BOOSTER_TABLE + 20 * BOOSTER_ROW + BST_GRANTS) = 15;
    *(uint32_t*)(game + BOOSTER_TABLE + 20 * BOOSTER_ROW + BST_PACKAGE) = 0xABCD;
    for (size_t i = 0; i < sizeof kBoosterSites / sizeof kBoosterSites[0]; i++)
        SiteAs(game, kBoosterSites[i].rva, kBoosterSites[i].dispAt, BoosterDisplacement(g + BOOSTER_TABLE, g, &kBoosterSites[i]));
    for (size_t i = 0; i < sizeof kBoosterBounds / sizeof kBoosterBounds[0]; i++)
        memcpy(game + kBoosterBounds[i].rva + kBoosterBounds[i].immAt, &kBoosterBounds[i].value, kBoosterBounds[i].width);
    return game;
}

static void BoostersFixture(void)
{
    ContentEventsSave();
    InterlockedExchange(&g_fired[HF_EVENT_GAME_LOADED], 0);
    char build[sizeof g_build];
    memcpy(build, g_build, sizeof build);
    strcpy(g_build, "25480438");
    uint8_t* game = BoosterGame();
    uintptr_t g = (uintptr_t)game;
    HfMod* m = &g_mods[0];

    /* the refusals */
    HfBooster wrong = {sizeof wrong, .base = 0, .name = "x"};
    assert(ApiAddBooster(m, &wrong) == 0);
    wrong.base = BOOSTER_ROWS;
    assert(ApiAddBooster(m, &wrong) == 0);
    wrong.base = 1; wrong.flags = 2;
    assert(ApiAddBooster(m, &wrong) == 0);
    wrong.flags = 0; wrong.size = 8;
    assert(ApiAddBooster(m, &wrong) == 0 && g_boosterCount == 0);

    HfBooster medic = {sizeof medic, .base = HF_BOOSTER_VITALITY_ENHANCEMENT, .name = "medic", .title = "Field Medic",
        .description = "Heals.", .icon = 0x1234567890ull, .flags = HF_BOOSTER_BASE_EFFECT};
    HfBooster eat = {sizeof eat, .base = HF_BOOSTER_SURPLUS_EAT_ALLOCATION, .name = "eat"};
    HfBooster eatToo = {sizeof eatToo, .base = HF_BOOSTER_SURPLUS_EAT_ALLOCATION, .name = "eat_too", .flags = HF_BOOSTER_BASE_EFFECT};
    assert(ApiAddBooster(m, &medic) == BST_FIRST && ApiAddBooster(m, &eat) == BST_FIRST + 1 && ApiAddBooster(m, &eatToo) == BST_FIRST + 2);
    assert(ApiAddBooster(m, &medic) == 0); /* the name is taken */
    assert(BoosterNamed(g_boosters[1].name) == BST_FIRST + 1 && BoosterNamed("none") == 0);

    /* the backend's entries: each a copy of its base's item */
    static char text[65536];
    RegisteredItemsText(text, sizeof text);
    char entry[256];
    snprintf(entry, sizeof entry, "{\"kind\":\"booster\",\"mixId\":%u,\"copyOf\":%u,\"copyOfValue\":1,", g_boosters[0].id, kBoosterIds[1]);
    assert(strstr(text, entry) != NULL);

    /* one site not as reviewed: nothing moves and the boosters are refused */
    int32_t* site = (int32_t*)(game + kBoosterSites[40].rva + kBoosterSites[40].dispAt);
    int32_t kept = *site;
    *site = kept + 8;
    assert(InstallBoostersAt(g) == 1 && g_boosterState == -1 && g_boosterMoved == NULL);
    assert(*(int32_t*)(game + kBoosterSites[0].rva + kBoosterSites[0].dispAt) == BoosterDisplacement(g + BOOSTER_TABLE, g, &kBoosterSites[0]));
    assert(game[kBoosterBounds[0].rva + kBoosterBounds[0].immAt] == kBoosterBounds[0].value);
    RegisteredItemsText(text, sizeof text);
    assert(strstr(text, "\"kind\":\"booster\"") == NULL);
    assert(BoosterNamed(g_boosters[1].name) == 0);
    *site = kept;

    /* the move */
    g_boosterState = 0;
    assert(InstallBoostersAt(g) == 1 && g_boosterState == 1 && g_boosterMoved != NULL);
    uintptr_t table = (uintptr_t)g_boosterMoved;
    for (size_t i = 0; i < sizeof kBoosterSites / sizeof kBoosterSites[0]; i++)
        assert(*(int32_t*)(game + kBoosterSites[i].rva + kBoosterSites[i].dispAt) == BoosterDisplacement(table, g, &kBoosterSites[i]));
    for (size_t i = 0; i < sizeof kBoosterBounds / sizeof kBoosterBounds[0]; i++)
    {
        uint32_t bound = 0;
        memcpy(&bound, game + kBoosterBounds[i].rva + kBoosterBounds[i].immAt, kBoosterBounds[i].width);
        assert(bound == kBoosterBounds[i].value + 11);
    }
    assert(*(uint32_t*)(game + 0x146E6E3) == BST_ROWS); /* the pick's clamp (mov ebp, 32): a new booster is sent as itself */
    assert(memcmp(g_boosterMoved, game + BOOSTER_TABLE, (size_t)BOOSTER_ROWS * BOOSTER_ROW) == 0);
    static const uint8_t empty[BOOSTER_ROW];
    assert(memcmp(g_boosterMoved + BST_SENTINEL * BOOSTER_ROW, empty, BOOSTER_ROW) == 0);
    assert(memcmp(g_boosterMoved + (BST_FIRST + 3) * BOOSTER_ROW, empty, BOOSTER_ROW) == 0);

    /* the rows: own id, text and icon; the base's tuning; the base's stratagem and package only with its effect */
    const uint8_t* row = g_boosterMoved + BST_FIRST * BOOSTER_ROW;
    assert(*(uint32_t*)row == g_boosters[0].id && row[BST_ENABLED] == 1 && *(float*)(row + 8) == 1.0f);
    assert(*(uint32_t*)(row + BST_TITLE) == g_boosters[0].text[0] && *(uint32_t*)(row + BST_NAME) == g_boosters[0].text[0]);
    assert(*(uint32_t*)(row + BST_DESCRIPTION) == g_boosters[0].text[1] && *(uint32_t*)(row + BST_NUMBER) == 0);
    assert(*(uint64_t*)(row + BST_ICON) == 0x1234567890ull && !strcmp(ModTextOf(g_boosters[0].text[0]), "Field Medic"));
    row = g_boosterMoved + (BST_FIRST + 1) * BOOSTER_ROW;
    assert(*(uint32_t*)(row + BST_TITLE) == 0x7000 + 20 && *(uint32_t*)(row + BST_DESCRIPTION) == 0x8000 + 20);
    assert(*(uint64_t*)(row + BST_ICON) == 0x5000000000ull + 20);
    assert(*(uint32_t*)(row + BST_GRANTS) == 0 && *(uint32_t*)(row + BST_PACKAGE) == 0);
    row = g_boosterMoved + (BST_FIRST + 2) * BOOSTER_ROW;
    assert(*(uint32_t*)(row + BST_GRANTS) == 15 && *(uint32_t*)(row + BST_PACKAGE) == 0xABCD);

    /* the rows through the table lookups: the vanilla ones, the mods', not the sentinel's nor an unused one */
    assert(BoosterTable() == table && BoosterRow(1) == table + BOOSTER_ROW && BoosterRow(BST_FIRST + 2) == table + (BST_FIRST + 2) * BOOSTER_ROW);
    assert(BoosterRow(BST_SENTINEL) == 0 && BoosterRow(BST_FIRST + 3) == 0 && BoosterRow(0) == 0);
    HfContent shown;
    assert(ContentOfKind(HF_KIND_BOOSTER, BST_FIRST, &shown) && shown.base == 1 && !strcmp(shown.title, "Field Medic"));
    assert(ContentOfKind(HF_KIND_BOOSTER, BST_FIRST + 1, &shown) && shown.title == NULL && !strcmp(shown.name, g_boosters[1].name));
    assert(ApiFind(HF_KIND_BOOSTER, g_boosters[2].name) == BST_FIRST + 2 && ApiFind(HF_KIND_BOOSTER, "Vitality Enhancement") == 1);

    /* the base effect: a base counts as active while a copy with its effect is, not while one without is */
    g_boosterActive = FakeBoosterActive;
    g_fakeActive = BST_FIRST;
    assert(BoosterActiveDetour(0, 1) == 1 && BoosterActiveDetour(0, BST_FIRST) == 1 && BoosterActiveDetour(0, 2) == 0);
    g_fakeActive = BST_FIRST + 1;
    assert(BoosterActiveDetour(0, 20) == 0);
    g_fakeActive = BST_FIRST + 2;
    assert(BoosterActiveDetour(0, 20) == 1 && BoosterActiveDetour(0, 1) == 0);
    g_fakeActive = 0;
    assert(BoosterActiveDetour(0, 0) == 1 && BoosterActiveDetour(0, 1) == 0);

    /* too late, and full */
    g_boosterState = 0;
    HfBooster later = {sizeof later, .base = 2, .name = "later"};
    InterlockedExchange(&g_fired[HF_EVENT_GAME_LOADED], 1);
    assert(ApiAddBooster(m, &later) == 0);
    InterlockedExchange(&g_fired[HF_EVENT_GAME_LOADED], 0);
    g_boosterCount = BST_MAX_NEW;
    assert(ApiAddBooster(m, &later) == 0);

    g_boosterCount = 0; g_boosterState = 0; g_boosterMoved = NULL; g_boosterRowsUsed = 0; g_boosterActive = NULL;
    memcpy(g_build, build, sizeof build);
    ContentEventsRestore();
    VirtualFree(game, 0, MEM_RELEASE);
    printf("boosters: refusals, an unreviewed site moves nothing, the move (%zu sites, %zu bounds), the rows, content, the base effect\n",
        sizeof kBoosterSites / sizeof kBoosterSites[0], sizeof kBoosterBounds / sizeof kBoosterBounds[0]);
}
