/* SPDX-License-Identifier: GPL-3.0-only
 * Armory Filter 0.1.6, Weaponry on build 25480438. The selector can also be in menu_tabs.c's
 * chain. Only a normal game tab may be reselected. No confirm or equip action is called. */
#define AF_BUILD 0x18D7360u
#define AF_APPEND 0x18D43A0u
#define AF_FOCUS 0x18D1280u
#define AF_DETAILS 0x18D7210u
#define AF_PANEL 0x7F718u
#define AF_SLOT 0x479C8u
#define AF_STRIDE 0x3010u

typedef void (*AfBuildFn)(uintptr_t panel, uint32_t type);
typedef void (*AfAppendFn)(uintptr_t grid, uint32_t id, uint32_t group, uint8_t flag0, uint8_t flag1);
typedef uint8_t (*AfFocusFn)(uintptr_t grid, uint32_t id);
typedef void (*AfDetailsFn)(uintptr_t panel);

typedef struct AfPage
{
    uintptr_t screen;
    uint32_t index, type;
} AfPage;

enum { AF_OBSERVE, AF_CAPTURE, AF_APPLY, AF_RESTORE };

typedef struct AfHost
{
    AfPage page;
    AfKey key;
    AfList list;
    uint64_t generation;
    uint32_t phase, depth, builds, cursor, requested;
    bool fault, busy;
    AtSelectFn select;
    AfFocusFn focus;
    AfDetailsFn details;
} AfHost;

static AfHost g_afHost;
static _Thread_local AfHost* g_afUi;
static AfBuildFn g_afBuild;
static AfAppendFn g_afAppend;
static uint32_t g_afLabels[3];

static uintptr_t AfWeaponry(void)
{
    uintptr_t menu, screen;
    uint8_t open;
    if (!EvpPtr(g_game + WC_MENU, &menu) || EvpU32(menu, 0) != HF_MENU_ARMORY ||
        !EvpPtr(menu + WC_ARMORY_SCREEN, &screen) || EvpU32(screen + 0x30, ~0u) != 0 ||
        SafeRead(screen + 0x34, &open, 1) || open != 1) return 0;
    return screen;
}

static int AfPageRead(uintptr_t screen, AfPage* page)
{
    if (!screen) return 0;
    uintptr_t bar = screen + kAtBars[AT_ARMORY].bar;
    uint32_t labels[3], count = EvpU32(bar + AT_BAR_COUNT, 0), index = EvpU32(bar + AT_BAR_INDEX, ~0u);
    if (count < 3 || count > AT_LABELS || index >= 3 || SafeRead(bar + AT_BAR_IDS, labels, sizeof labels) ||
        memcmp(labels, g_afLabels, sizeof labels)) return 0;
    uint32_t type = EvpU32(screen + AF_SLOT + AF_STRIDE * index, 0);
    if (!AfSlot(type)) return 0;
    *page = (AfPage){screen, index, type};
    return 1;
}

static int AfCurrent(const AfHost* h)
{
    AfPage p;
    return h->key.generation && AfPageRead(AfWeaponry(), &p) && p.screen == h->page.screen &&
        p.index == h->page.index && p.type == h->page.type;
}

static int AfNormal(const AfHost* h)
{
    uint8_t blocked;
    return AfCurrent(h) && EvpU32(h->key.panel + 0x178C88, ~0u) == 0 &&
        !SafeRead(h->key.panel + 0x178C8E, &blocked, 1) && !blocked;
}

static int AfSameCard(AfCard a, AfCard b)
{
    return a.id == b.id && a.group == b.group && a.flag0 == b.flag0 && a.flag1 == b.flag1;
}

/* Observe one outer builder. During a refresh, never drop a card until the capture pass
 * reproduced the ordered list. Any subsequent discrepancy requires a stock rebuild. */
static int AfKeep(AfHost* h, uintptr_t grid, AfCard card)
{
    if (!h || h->depth != 1 || h->fault || h->phase == AF_RESTORE) return 1;
    uint32_t i = h->cursor++;
    if (grid != h->key.projection || !card.id || i >= HF_ARMORY_MAX_ROWS)
    {
        h->fault = true;
        return 1;
    }
    if (h->phase == AF_OBSERVE)
    {
        h->list.cards[i] = card;
        return 1;
    }
    if (i >= h->list.count || card.id != h->list.cards[i].id)
    {
        h->fault = true;
        return 1;
    }
    /* Focus can change flags between the first draw and a click. Compare the two
     * synchronous passes with each other, not against flags from the first draw. */
    if (h->phase == AF_CAPTURE) h->list.cards[i] = card;
    else if (!AfSameCard(card, h->list.cards[i])) h->fault = true;
    return h->fault || h->phase != AF_APPLY || h->list.groups[i] == h->requested;
}

static void AfAppend(uintptr_t grid, uint32_t id, uint32_t group, uint8_t flag0, uint8_t flag1)
{
    if (AfKeep(g_afUi, grid, (AfCard){id, group, flag0, flag1}))
        g_afAppend(grid, id, group, flag0, flag1);
}

static void AfObserve(AfHost* h, uintptr_t panel, uint32_t type)
{
    uintptr_t screen = AfWeaponry();
    if (!screen || panel != screen + AF_PANEL)
    {
        h->fault = true;
        g_afBuild(panel, type);
        return;
    }
    h->key = (AfKey){panel, screen + WC_ARMORY_LIST, 0, type};
    h->cursor = 0;
    h->fault = false;
    g_afBuild(panel, type);
    if (h->fault || !h->cursor || h->generation == UINT64_MAX || screen != AfWeaponry() ||
        !AfPageRead(screen, &h->page) || h->page.type != type) return;
    h->list.count = h->cursor;
    h->key.generation = ++h->generation;
}

static void AfBuild(uintptr_t panel, uint32_t type)
{
    AfHost* h = g_afUi;
    if (!h) { g_afBuild(panel, type); return; }
    ++h->depth;
    if (h->depth > 1)
    {
        h->fault = true;
        g_afBuild(panel, type);
    }
    else if (h->phase == AF_OBSERVE) AfObserve(h, panel, type);
    else
    {
        if (++h->builds != 1 || panel != h->key.panel || type != h->key.slot || !AfCurrent(h)) h->fault = true;
        g_afBuild(panel, type);
    }
    --h->depth;
}

static int AfPass(AfHost* h, uint32_t phase)
{
    if (!AfNormal(h) || h->depth) return 0;
    h->phase = phase;
    h->builds = h->cursor = 0;
    h->fault = false;
    h->select(h->page.screen, h->page.index);
    h->phase = AF_OBSERVE;
    return !h->fault && !h->depth && h->builds == 1 && AfCurrent(h) &&
        (phase == AF_RESTORE || h->cursor == h->list.count);
}

static int AfPinCheck(uintptr_t game)
{
    static const struct { uint32_t rva; const char* pattern; } pins[] = {
        {AF_BUILD, "48 89 4C 24 08 53 55 56 57 41 55 41 56 41 57 48 83 EC 60"},
        {AF_APPEND, "40 53 48 83 EC 20 44 8B 99 84 29 09 00 41 8B D8 4C 8B D1"},
        {AT_ARMORY_SELECT, "48 89 5C 24 18 57 48 83 EC 20 80 79 34 00 48 8B F9 8B DA"},
        {AF_FOCUS, "48 89 5C 24 18 55 56 57 48 83 EC 20 44 8B 89 14"},
        {0x18D12C3u, "39 94 87 90 29 09 00 74 1F"},
        {AF_DETAILS, "40 57 48 83 EC 20 83 B9 88 8C 17 00 01 48 8B F9 75 61"},
        {0x18D7283u, "80 B9 8E 8C 17 00 00 75 3E"}
    };
    for (size_t i = 0; i < sizeof pins / sizeof pins[0]; ++i)
        if (!ApiCodeMatches(game + pins[i].rva, pins[i].pattern)) return 0;
    return !SafeRead(game + 0x33108B0u, g_afLabels, sizeof g_afLabels);
}

static int AfAttach(HfMod* owner)
{
    if (!AfPinCheck(g_game)) return 0;
    if (ApiHookEx(owner, g_game + AF_APPEND, (void*)AfAppend, (void**)&g_afAppend, 0)) return 0;
    if (!g_afAppend || ApiHookEx(owner, g_game + AF_BUILD, (void*)AfBuild, (void**)&g_afBuild, 0) || !g_afBuild)
    {
        HookRemoveMod(owner);
        return 0;
    }
    g_afHost.select = (AtSelectFn)(g_game + AT_ARMORY_SELECT);
    g_afHost.focus = (AfFocusFn)(g_game + AF_FOCUS);
    g_afHost.details = (AfDetailsFn)(g_game + AF_DETAILS);
    g_afUi = &g_afHost;
    return 1;
}
