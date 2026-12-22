/* The actual button, builder, registry and selector against a synthetic Weaponry screen. */
static uint32_t afIds[HF_ARMORY_MAX_ROWS], afCount, afSelection, afFault;
static AfClient afWindow = {1, 1920, 1080};
static char afLabel[40];

static void AfTestAppend(uintptr_t grid, uint32_t id, uint32_t group, uint8_t flag0, uint8_t flag1)
{
    assert(grid == g_afUi->key.projection && afCount < HF_ARMORY_MAX_ROWS);
    afIds[afCount++] = id;
}

static void AfTestBuild(uintptr_t panel, uint32_t type)
{
    uintptr_t grid = panel - AF_PANEL + WC_ARMORY_LIST;
    afCount = 0;
    AfAppend(grid, 30, 1, 0, 1); /* backport first in display order, last in the registry */
    if (afFault != 4) AfAppend(grid, 20, 1, 1, 0); /* copy can belong to another slot */
    AfAppend(grid, 10, afFault == 1 && g_afUi->phase == AF_APPLY ? 9 : 2, 1, 1); /* stock */
    if (afFault == 3) AfAppend(grid, 30, 1, 0, 1);
}

static void AfTestSelect(uintptr_t screen, uint32_t index)
{
    assert(index == g_afUi->page.index && screen == g_afUi->page.screen);
    AfBuild(screen + AF_PANEL, g_afUi->page.type);
}

static uint8_t AfTestFocus(uintptr_t grid, uint32_t id)
{
    if (afFault == 2) return 0;
    for (uint32_t i = 0; i < afCount; i++)
        if (afIds[i] == id) { afSelection = id; return 1; }
    return 0;
}

static void AfTestDetails(uintptr_t panel) { assert(panel == g_afUi->key.panel); }
static uint32_t AfTestRead(HfMod* owner, uint32_t* menu) { *menu = HF_MENU_ARMORY; return afSelection; }
static void AfTestShow(int id, int open) { assert(id == 1); }

static void AfTestRect(float x, float y, float r, float b, HfColour fill, HfColour edge, float thickness)
{
    assert(x < 968 && r > 968 && y < 147 && b > 147);
}

static float AfTestText(float x, float y, const char* text, float size, uint32_t face, uint32_t align, HfColour ink)
{
    snprintf(afLabel, sizeof afLabel, "%s", text);
    return 0;
}

static void AfTestBox(float x, float y, float r, float b) { assert(x > 871 && r < 1065 && y > 119 && b < 175); }

static void AfTestDraw(uint32_t down, uint32_t up, const char* label)
{
    HfDraw draw = {.size = sizeof draw, .width = 1920, .height = 1080, .pixels = 1,
        .rect = AfTestRect, .text = AfTestText, .take_clicks = AfTestBox};
    HfInput input = {.size = sizeof input, .x = 968, .y = 147, .pressed = down, .released = up};
    assert(AfRender(&g_afButton, &draw, &input, afWindow, 0.016f));
    assert(!strcmp(afLabel, label));
}

static void AfTestClick(const char* label)
{
    AfTestDraw(0, 0, label);
    AfTestDraw(HF_MOUSE_LEFT, 0, label);
    AfTestDraw(0, HF_MOUSE_LEFT, label);
    AfUpdate(g_afUi, afWindow);
}

static void AfTestSlot(uint8_t* screen, uint32_t index, uint32_t type)
{
    ArmoryPut32(screen, kAtBars[AT_ARMORY].bar + AT_BAR_INDEX, index);
    ArmoryPut32(screen, AF_SLOT + index * AF_STRIDE, type);
    memset(g_loadoutTable, 0, (size_t)SlotsOf(REG_LOADOUT) * 16);
    AlRecord(g_loadoutTable, 0, 10, type); AlRow(g_loadoutTable, 100, 0);
    AlRecord(g_loadoutTable, REG_LOADOUT_RECORDS, 20, type); AlRow(g_loadoutTable, 200, REG_LOADOUT_RECORDS);
    AlRecord(g_loadoutTable, REG_LOADOUT_RECORDS + 1, 30, type); AlRow(g_loadoutTable, 300, REG_LOADOUT_RECORDS + 1);
    ArmoryFill(g_armory, g_loadoutTable, g_loadoutRecords);
    afSelection = 10;
    g_afState.preferred = HF_ARMORY_VIEW_VANILLA;
    g_weapons[0].armoryType = g_weapons[1].armoryType = type;
    ArmoryRegistryPublish(1);
    AfBuild((uintptr_t)screen + AF_PANEL, type);
    AfUpdate(g_afUi, afWindow);
    assert(afCount == 3 && g_afOpen && g_afState.ready);
    AfTestDraw(0, 0, "ALL");
    AfUpdate(g_afUi, afWindow);
    assert(afCount == 2 && afIds[0] == 30 && afIds[1] == 10 && afSelection == 10);
    AfTestClick("VANILLA WEAPONS");
    assert(afCount == 1 && afIds[0] == 20 && afSelection == 20);
    AfTestDraw(HF_MOUSE_LEFT, 0, "MODDED WEAPONS");
    AfTestDraw(0, HF_MOUSE_LEFT, "MODDED WEAPONS");
    AfUpdate(g_afUi, afWindow);
    assert(afCount == 2 && afIds[0] == 30 && afIds[1] == 10 && afSelection == 30);
}

static void AfTestFailure(void)
{
    HfDraw draw = {.size = sizeof draw, .width = 2560, .height = 1080, .pixels = 1,
        .rect = AfTestRect, .text = AfTestText, .take_clicks = AfTestBox};
    HfInput input = {.size = sizeof input};
    HfDraw rounded = draw;
    rounded.width = 1080.0f * 1366 / 768;
    assert(AfDrawable(&rounded, (AfClient){1, 1366, 768}));
    assert(!AfDrawable(&rounded, (AfClient){1, 1920, 1200}));
    assert(!AfRender(&g_afButton, &draw, &input, afWindow, 0.016f));
    AfUpdate(g_afUi, afWindow);
    assert(afCount == 3 && g_afState.visible == HF_ARMORY_VIEW_ALL);
    AfTestDraw(0, 0, "ALL");
    AfUpdate(g_afUi, afWindow);
    assert(afCount == 2);
    AfTestDraw(0, 0, "VANILLA WEAPONS");
    AfTestDraw(HF_MOUSE_LEFT, HF_MOUSE_LEFT, "VANILLA WEAPONS");
    afSelection = 10; /* the release belonged to another card */
    AfUpdate(g_afUi, afWindow);
    assert(afCount == 2 && g_afState.visible == HF_ARMORY_VIEW_VANILLA);
    afFault = 1; /* append arguments changed during apply */
    AfTestClick("VANILLA WEAPONS");
    assert(afCount == 3 && g_afState.visible == HF_ARMORY_VIEW_ALL);
    afFault = 2; /* failed focus rolls back */
    AfTestClick("ALL");
    assert(afCount == 3 && g_afState.visible == HF_ARMORY_VIEW_ALL);
    afFault = 0;
    g_weapons[0].armoryBackport = 1;
    assert(AfClassify(&g_afUi->list, 4, 0) && g_afUi->list.groups[1] == HF_ARMORY_VIEW_MODDED);
    ArmoryRegistryPublish(1);
    AfChanged(NULL, HF_EVENT_MODS_CHANGED, NULL);
    AfUpdate(g_afUi, afWindow);
    assert(!g_afOpen && afCount == 3 && g_afState.visible == HF_ARMORY_VIEW_ALL);
    assert(!g_afState.ready && g_afState.preferred == HF_ARMORY_VIEW_VANILLA);
    g_weapons[0].armoryBackport = 0;
    g_weapons[0].armoryType = 1;
    ArmoryRegistryPublish(1);
    AfChanged(NULL, HF_EVENT_MODS_CHANGED, NULL);
    afFault = 4; /* the registered modded copy is not in this slot */
    AfTestSelect(g_afUi->page.screen, g_afUi->page.index);
    AfUpdate(g_afUi, afWindow);
    assert(g_afOpen && afCount == 2);
    AfTestDraw(0, 0, "ALL");
    AfUpdate(g_afUi, afWindow);
    AfTestClick("VANILLA WEAPONS");
    assert(afCount == 2 && g_afState.visible == HF_ARMORY_VIEW_ALL); /* empty group */
    AfTestClick("ALL");
    assert(afCount == 2 && g_afState.visible == HF_ARMORY_VIEW_VANILLA);
    afFault = 0;
    g_weapons[0].armoryType = 4;
    ArmoryRegistryPublish(1);
    AfTestSelect(g_afUi->page.screen, g_afUi->page.index);
    AfUpdate(g_afUi, afWindow);
    g_weapons[1].armoryBackport = 0;
    g_weapons[0].tomb = 1;
    ArmoryRegistryPublish(1);
    assert(!AfClassify(&g_afUi->list, 4, 0));
    g_weapons[0].tomb = 0;
    g_weapons[0].entity++;
    ArmoryRegistryPublish(1);
    assert(!AfClassify(&g_afUi->list, 4, 0));
    g_weapons[0].entity--;
    g_weapons[1].armoryBackport = 1;
    ArmoryRegistryPublish(1);
    afFault = 3;
    AfTestSelect(g_afUi->page.screen, g_afUi->page.index);
    AfUpdate(g_afUi, afWindow);
    assert(!g_afOpen && afCount == 4);
    afFault = 0;
}

static float afRimBorder[4], afRimScale;
static unsigned afRimEdges;

static void AfTestRimRect(float x, float y, float r, float b, HfColour fill, HfColour edge, float thickness)
{
    afRimBorder[0] = (x + thickness * .5f) * afRimScale; afRimBorder[1] = (y + thickness * .5f) * afRimScale;
    afRimBorder[2] = (r - thickness * .5f) * afRimScale; afRimBorder[3] = (b - thickness * .5f) * afRimScale;
}

static int AfTestRimOn(float value, unsigned edge)
{
    float delta = value * afRimScale - afRimBorder[edge];
    return delta > -.002f && delta < .002f;
}

static void AfTestRimLine(const HfPoint *p, uint32_t count, HfColour ink, float thickness, int closed)
{
    if ((ink & 0xFFFFFFu) != (HF_RGBA(255,246,102,255) & 0xFFFFFFu)) return;
    assert(count == 2);
    unsigned edge = 0;
    for (unsigned n = 0; n < 4; ++n)
        if (AfTestRimOn(n & 1 ? p[0].y : p[0].x, n) && AfTestRimOn(n & 1 ? p[1].y : p[1].x, n)) edge |= 1u << n;
    assert(edge);
    afRimEdges |= edge;
}

static void AfTestRim(void)
{
    const AfClient clients[] = {{1,1280,720},{1,1366,768},{1,1920,1080},{1,2560,1440}};
    for (unsigned n = 0; n < sizeof clients / sizeof clients[0]; ++n) {
        AfButton button = {0};
        AfVisit(&button, true);
        AfPublish(&button, (AfView){{1,2,3,1},HF_ARMORY_VIEW_VANILLA,1,1,10});
        afRimScale = clients[n].height / 1080.0f;
        HfDraw draw = {.size = sizeof draw, .width = clients[n].width / afRimScale, .height = 1080, .pixels = afRimScale,
            .rect = AfTestRimRect, .text = AfTestText, .lines = AfTestRimLine, .take_clicks = AfTestBox};
        HfInput input = {.size = sizeof input};
        afRimEdges = 0;
        for (unsigned frame = 0; frame < 100; ++frame) assert(AfRender(&button, &draw, &input, clients[n], .016f));
        assert(afRimEdges == 15);
    }
}

static void AfTestArtPaths(void)
{
    wchar_t path[400] = L"C:\\games\\hf\\app\\sdk-shims";
    assert(AfArtLeaf(path, 400, L"session\\armory-art\\test.rgba") &&
           !wcscmp(path, L"C:\\games\\hf\\app\\session\\armory-art\\test.rgba"));
    wcscpy(path, L"C:\\");
    for (unsigned i = 3; i < 290; ++i) path[i] = L'q';
    wcscpy(path + 290, L"\\plan.txt");
    assert(AfArtLeaf(path, 400, L"armory-skull.ref") && AfArtLongPath(path, 400) && !wcsncmp(path, L"\\\\?\\C:\\", 7));
    wcscpy(path, L"\\\\host\\share\\");
    for (unsigned i = (unsigned)wcslen(path); i < 290; ++i) path[i] = L'q';
    path[290] = 0;
    assert(!AfArtLongPath(path, 292) && AfArtLongPath(path, 400) && !wcsncmp(path, L"\\\\?\\UNC\\host\\share\\", 19));
}

static unsigned afImageTries, afImageFail, afImageFrees;
static HfImage *AfTestUpload(uint32_t width, uint32_t height, const void *pixels)
{
    return ++afImageTries <= afImageFail ? NULL : (HfImage *)(uintptr_t)1;
}
static void AfTestFree(HfImage *image) { ++afImageFrees; }
static void AfTestImage(HfImage *image, const HfRect *box, const HfRect *part, HfColour tint) { }
static float AfTestWidth(const char *label, float size, uint32_t face) { return 100.0f; }

static void AfTestEmblemRetry(void)
{
    HfDraw draw = {.size = sizeof draw, .image_create = AfTestUpload, .image_free = AfTestFree, .image = AfTestImage, .text_width = AfTestWidth};
    AfButton button = {0};
    afImageTries = afImageFrees = 0; afImageFail = 1;
    AfEmblem(&button, &draw, false, 0, 1.0f);
    assert(!afImageTries); /* No source pixels: no allocation. */
    AfEmblem(&button, &draw, true, 1, .016f);
    AfEmblem(&button, &draw, true, 1, .10f);
    assert(afImageTries == 1 && !button.emblems[1]);
    AfEmblem(&button, &draw, true, 1, .16f);
    assert(afImageTries == 2 && button.emblems[1]);
    for (int i = 0; i < 120; ++i) AfEmblem(&button, &draw, true, 1, .016f);
    AfReleaseImages(&button, &draw);
    assert(afImageTries == 2 && afImageFrees == 1 && !button.emblems[1]);
    afImageTries = 0; afImageFail = 10;
    for (int i = 0; i < 600; ++i) AfEmblem(&button, &draw, true, 1, .016f);
    assert(afImageTries == 3 && !button.emblems[1]);
}

static void AfTestCache(void)
{
    unsigned char *pixels = calloc(1, AF_SKULL_BYTES);
    unsigned char *decoded = malloc(AF_SKULL_BYTES);
    FILE *file = tmpfile();
    assert(file && pixels && decoded);
    AfSkull image = {0};
    pixels[3] = 97;
    assert(fwrite(pixels, 1, AF_SKULL_BYTES - 1, file) == AF_SKULL_BYTES - 1);
    rewind(file);
    assert(!AfReadSkull(file, decoded, &image) && !image.rgba);
    assert(fseek(file, 0, SEEK_END) == 0 && fputc(0, file) == 0);
    rewind(file);
    assert(AfReadSkull(file, decoded, &image) && image.rgba == decoded && image.width == 64 && image.height == 64);
    assert(!memcmp(pixels, decoded, AF_SKULL_BYTES));
    assert(fseek(file, 0, SEEK_END) == 0 && fputc(0, file) == 0);
    rewind(file);
    assert(!AfReadSkull(file, decoded, &image));
    fclose(file);
    free(decoded);
    free(pixels);
}

static void ArmoryFilterFixture(void)
{
    uintptr_t game = g_game;
    uint8_t *table = g_loadoutTable, *armory = g_armory;
    uint32_t count = g_loadoutRecords;
    int weapons = g_weaponCount;
    static ArmoryRegistration savedRegistry[REG_MAP_SLOTS];
    int savedRegistryCount = g_armoryRegistryCount, savedRegistryHasModded = g_armoryRegistryHasModded;
    memcpy(savedRegistry, g_armoryRegistry, sizeof savedRegistry);
    g_armoryRegistryCount = g_armoryRegistryHasModded = 0;
    Weapon saved[2];
    assert(WeaponRoom(2));
    memcpy(saved, g_weapons, sizeof saved);
    HfMod owner = {.id = "test"};
    g_weapons[0] = (Weapon){.id = 20, .base = 10, .entity = 200, .state = 1, .mod = &owner, .armoryType = 1};
    g_weapons[1] = (Weapon){.id = 30, .base = 10, .entity = 300, .state = 1, .mod = &owner, .armoryBackport = 1, .armoryType = 1};
    g_weaponCount = 2;
    ArmoryRegistryPublish(1);
    g_loadoutRecords = REG_LOADOUT_RECORDS + 2;
    g_loadoutTable = calloc(1, SlotsOf(REG_LOADOUT) * 16 + g_loadoutRecords * REG_LOADOUT_STRIDE);
    g_armory = calloc(1, ArmoryBytes());
    uint8_t* state = calloc(1, REG_TABLES + 8 * (REG_LOADOUT + 1));
    uint8_t* screen = calloc(1, AF_PANEL + 0x178C90);
    uint8_t menu[0x70] = {HF_MENU_ARMORY};
    g_game = (uintptr_t)calloc(1, WC_MENU + 8);
    assert(g_game && screen && state && g_armory && g_loadoutTable);
    ArmoryPut64((uint8_t*)g_game, WC_MENU, (uintptr_t)menu);
    ArmoryPut64((uint8_t*)g_game, REG_ARMORY_GLOBAL, (uintptr_t)g_armory);
    ArmoryPut64((uint8_t*)g_game, REG_STATE_GLOBAL, (uintptr_t)state);
    ArmoryPut64(state, REG_TABLES + 8 * REG_LOADOUT, (uintptr_t)g_loadoutTable);
    ArmoryPut64(menu, WC_ARMORY_SCREEN, (uintptr_t)screen);
    screen[0x34] = 1;
    ArmoryPut32(screen, kAtBars[AT_ARMORY].bar + AT_BAR_COUNT, 3);
    AfHost h = {.select = AfTestSelect, .focus = AfTestFocus, .details = AfTestDetails};
    g_afUi = &h;
    g_afAppend = AfTestAppend;
    g_afBuild = AfTestBuild;
    uint32_t (*read)(HfMod*, uint32_t*) = g_api.armory_weapon;
    g_api.armory_weapon = AfTestRead;
    HfOverlayShowFn show = g_overlayShow;
    int screens = g_overlayScreenCount;
    g_overlayShow = AfTestShow;
    g_afScreen = 1;
    g_overlayScreens[g_overlayScreenCount++] = (OverlayScreen){.mod = &g_afOwner, .id = 1};
    AfTestSlot(screen, 0, 1);
    AfTestSlot(screen, 1, 3);
    AfTestSlot(screen, 2, 4);
    AfTestFailure();
    AfTestCache();
    AfTestArtPaths();
    AfTestEmblemRetry();
    AfTestRim();
    g_overlayScreenCount = screens;
    g_overlayShow = show;
    g_api.armory_weapon = read;
    g_afUi = NULL;
    g_afAppend = NULL;
    g_afBuild = NULL;
    g_afButton = (AfButton){0};
    g_afState = (AfState){.preferred = HF_ARMORY_VIEW_VANILLA};
    g_afScreen = 0;
    free((void*)g_game); free(state); free(screen); free(g_loadoutTable); free(g_armory);
    g_game = game; g_loadoutTable = table; g_armory = armory; g_loadoutRecords = count;
    memcpy(g_weapons, saved, sizeof saved);
    g_weaponCount = weapons;
    memcpy(g_armoryRegistry, savedRegistry, sizeof savedRegistry);
    g_armoryRegistryCount = savedRegistryCount;
    g_armoryRegistryHasModded = savedRegistryHasModded;
    puts("PASS Armory filter: all three slots, backports, copies, mouse input, stale data, viewport, rollback and icon cache");
}
