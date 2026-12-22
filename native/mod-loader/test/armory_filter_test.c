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
    AfAppend(grid, 20, 1, 1, 0); /* copy */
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
    AfTestDraw(0, 0, "ALL");
    AfUpdate(g_afUi, afWindow);
    AfTestClick("VANILLA WEAPONS");
    assert(afCount == 3 && g_afState.visible == HF_ARMORY_VIEW_ALL); /* empty group */
    AfTestClick("ALL");
    assert(afCount == 3 && g_afState.visible == HF_ARMORY_VIEW_VANILLA);
    g_weapons[0].tomb = 1;
    ArmoryRegistryPublish(1);
    assert(!AfClassify(&g_afUi->list, 4, 0));
    g_weapons[0].tomb = 0;
    g_weapons[0].entity++;
    ArmoryRegistryPublish(1);
    assert(!AfClassify(&g_afUi->list, 4, 0));
    g_weapons[0].entity--;
    ArmoryRegistryPublish(1);
    afFault = 3;
    AfTestSelect(g_afUi->page.screen, g_afUi->page.index);
    AfUpdate(g_afUi, afWindow);
    assert(!g_afOpen && afCount == 4);
    afFault = 0;
}

static void AfTestCache(void)
{
    unsigned char* cache = calloc(1, HGS_CACHE_BYTES);
    unsigned char* pixels = malloc(ARMORY_F11_SKULL_BYTES);
    assert(cache && pixels);
    AfSkull image;
    memcpy(cache, "HGSART2", 8);
    cache[8] = 1 << HGS_SKULL;
    assert(!AfDecodeSkull(cache, HGS_CACHE_BYTES, pixels, &image));
    cache[HGS_SKULL_OFFSET + HGS_STRIDE + 3] = 255;
    assert(AfDecodeSkull(cache, HGS_CACHE_BYTES, pixels, &image));
    assert(image.rgba == pixels && image.width == 64 && image.height == 64 && pixels[HGS_STRIDE + 3] == 255);
    assert(!AfDecodeSkull(cache, HGS_CACHE_BYTES - 1, pixels, &image));
    cache[HGS_SKULL_OFFSET] = 1;
    assert(!AfDecodeSkull(cache, HGS_CACHE_BYTES, pixels, &image));
    free(cache);
    free(pixels);
}

static void ArmoryFilterFixture(void)
{
    uintptr_t game = g_game;
    uint8_t *table = g_loadoutTable, *armory = g_armory;
    uint32_t count = g_loadoutRecords;
    int weapons = g_weaponCount;
    static ArmoryRegistration savedRegistry[REG_MAP_SLOTS];
    int savedRegistryCount = g_armoryRegistryCount;
    memcpy(savedRegistry, g_armoryRegistry, sizeof savedRegistry);
    g_armoryRegistryCount = 0;
    Weapon saved[2];
    assert(WeaponRoom(2));
    memcpy(saved, g_weapons, sizeof saved);
    HfMod owner = {.id = "test"};
    g_weapons[0] = (Weapon){.id = 20, .base = 10, .entity = 200, .state = 1, .mod = &owner};
    g_weapons[1] = (Weapon){.id = 30, .base = 10, .entity = 300, .state = 1, .mod = &owner, .armoryBackport = 1};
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
    puts("PASS Armory filter: all three slots, backports, copies, mouse input, stale data, viewport, rollback and icon cache");
}
