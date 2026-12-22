/* SPDX-License-Identifier: GPL-3.0-only
 * Built-in Weaponry control, adapted from Armory Filter 0.1.6. The overlay publishes input
 * only. The game thread owns the card list, its provenance, reselection and rollback. */
#include <stdbool.h>

typedef struct AfKey
{
    uintptr_t panel, projection;
    uint64_t generation;
    uint32_t slot;
} AfKey;

#include "armory_filter_button.c"
#include "armory_filter_art.c"
#include "armory_filter_list.c"
#include "armory_filter_host.c"

static HfMod g_afOwner = {.id = "hellforge.armory-filter"};
static AfButton g_afButton;
static SRWLOCK g_afLock = SRWLOCK_INIT;
static int g_afScreen, g_afOpen;
static volatile LONG64 g_afRevision = 1;
static uint64_t g_afSample;

typedef struct AfState
{
    uint64_t visit, revision;
    uint32_t preferred, visible;
    int attempted, ready, blocked, available;
} AfState;

static AfState g_afState = {.preferred = HF_ARMORY_VIEW_VANILLA};

static int AfDraw(void* user, const HfDraw* draw, const HfInput* input, float dt)
{
    AfClient window = AfWindow();
    AcquireSRWLockExclusive(&g_afLock);
    AfRender(&g_afButton, draw, input, window, dt);
    ReleaseSRWLockExclusive(&g_afLock);
    return input && input->size >= offsetof(HfInput, closing) + sizeof input->closing && !input->closing;
}

static void AfShow(int open)
{
    if (g_afOpen == open) return;
    g_afOpen = open;
    ApiScreenShow(&g_afOwner, g_afScreen, open);
}

static void AfHide(int left)
{
    if (!g_afOpen && !left) return;
    AcquireSRWLockExclusive(&g_afLock);
    if (left) AfVisit(&g_afButton, false);
    AfPublish(&g_afButton, (AfView){0});
    ReleaseSRWLockExclusive(&g_afLock);
    AfShow(0);
}

static uint32_t AfFocused(void)
{
    uint32_t menu = 0;
    uint32_t id = g_api.armory_weapon(&g_afOwner, &menu);
    return menu == HF_MENU_ARMORY ? id : 0;
}

static int AfVerified(AfHost* h, int verify)
{
    uintptr_t current;
    uint32_t count;
    return g_afState.revision == (uint64_t)g_afRevision && EvpPtr(g_game + REG_ARMORY_GLOBAL, &current) &&
        current == (uintptr_t)g_armory && LoadoutTable(EntityState(), &count) == g_loadoutTable &&
        AfClassify(&h->list, h->key.slot, verify) && g_afState.revision == (uint64_t)g_afRevision;
}

static int AfCommit(AfHost* h, uint32_t target)
{
    if (!target || !AfNormal(h) || !AfVerified(h, 1) || h->focus(h->key.projection, target) != 1) return 0;
    h->details(h->key.panel);
    return h->key.generation == g_afState.visit && AfCurrent(h) && AfFocused() == target;
}

/* A rejected or empty projection leaves the game's full list. If even the stock rebuild
 * cannot be proven, wait for a fresh builder invocation before accepting another click. */
static void AfRestore(AfHost* h)
{
    g_afState.visible = HF_ARMORY_VIEW_ALL;
    if (!AfPass(h, AF_RESTORE))
    {
        g_afState.blocked = 1;
        Note("Armory filter: stock refresh unconfirmed, waiting for a new list");
    }
}

static uint32_t AfRequest(AfHost* h, uint32_t view, uint32_t focused)
{
    if (h->busy || h->depth || !AfNormal(h) || focused != AfFocused()) return 0;
    if (!AfVerified(h, 1))
    {
        if (g_afState.visible != HF_ARMORY_VIEW_ALL) AfRestore(h);
        g_afState.ready = 0;
        return 0;
    }
    uint32_t target = AfTarget(&h->list, view, focused), selected = 0;
    h->busy = true;
    h->requested = view;
    if (!AfPass(h, AF_CAPTURE) || !AfVerified(h, 1)) AfRestore(h);
    else if (!target)
    {
        g_afState.visible = HF_ARMORY_VIEW_ALL;
        g_afState.preferred = view;
    }
    else if (AfPass(h, AF_APPLY) && AfCommit(h, target))
    {
        g_afState.visible = g_afState.preferred = view;
        selected = target;
    }
    else AfRestore(h);
    h->busy = false;
    return selected;
}

static void AfChanged(HfMod* mod, HfEvent event, void* user)
{
    InterlockedIncrement64(&g_afRevision);
}

static int AfPrepare(AfHost* h)
{
    AfState* s = &g_afState;
    int available = ArmoryRegistryHasModded();
    if (s->visit == h->key.generation && s->revision == (uint64_t)g_afRevision && s->available == available) return s->ready && !s->blocked;
    if (s->visit == h->key.generation && s->visible != HF_ARMORY_VIEW_ALL) AfRestore(h);
    if (s->visit != h->key.generation) s->blocked = 0;
    s->visit = h->key.generation;
    s->revision = (uint64_t)g_afRevision;
    s->visible = HF_ARMORY_VIEW_ALL;
    s->attempted = 0;
    s->available = available;
    if (!available)
    {
        s->preferred = HF_ARMORY_VIEW_VANILLA;
        s->ready = 0;
        return 0;
    }
    s->ready = !s->blocked && AfVerified(h, 0);
    if (!s->ready) Note("Armory filter: unverified Weaponry list, leaving all cards visible");
    return s->ready;
}

static int AfPresent(AfHost* h, AfClient window, uint32_t focused, uint32_t* selected)
{
    AfState* s = &g_afState;
    AfView view = {h->key, s->visible, s->revision, ++g_afSample, focused}, intent;
    AcquireSRWLockExclusive(&g_afLock);
    AfVisit(&g_afButton, true);
    AfPublish(&g_afButton, view);
    int unsupported = g_afButton.unsupported;
    int drawn = AfSameView(view, g_afButton.shown.view) && AfSameWindow(window, g_afButton.shown.window);
    int click = AfTake(&g_afButton, window, &intent);
    ReleaseSRWLockExclusive(&g_afLock);
    AfShow(1);
    if (unsupported && s->visible != HF_ARMORY_VIEW_ALL)
    {
        AfRestore(h);
        s->attempted = 0;
        return 1;
    }
    /* Wait for a real draw at a supported resolution before hiding any weapons. */
    if (!drawn) return 0;
    if (!s->attempted)
    {
        s->attempted = 1;
        AfRequest(h, s->preferred, focused);
    }
    else if (click && AfSameView(view, intent))
    {
        uint32_t mode = s->preferred == HF_ARMORY_VIEW_MODDED ? HF_ARMORY_VIEW_VANILLA : HF_ARMORY_VIEW_MODDED;
        *selected = AfRequest(h, mode, focused);
    }
    else return 0;
    return 1;
}

static void AfUpdate(AfHost* h, AfClient window)
{
    if (!AfCurrent(h))
    {
        if (h->key.generation || g_afOpen) AfHide(!AfWeaponry());
        h->key.generation = 0;
        return;
    }
    if (!AfNormal(h) || !AfPrepare(h)) { AfHide(0); return; }
    uint32_t focused = AfFocused();
    if (!focused || !window.hwnd || AfTarget(&h->list, g_afState.visible, focused) != focused)
    {
        AfHide(0);
        return;
    }
    uint32_t selected = 0;
    if (!AfPresent(h, window, focused, &selected)) return;
    focused = AfFocused();
    if (!g_afState.ready || g_afState.blocked || !AfCurrent(h) || !focused) { AfHide(0); return; }
    AcquireSRWLockExclusive(&g_afLock);
    AfPublishResult(&g_afButton, (AfView){h->key, g_afState.visible, g_afState.revision, g_afSample, focused}, selected);
    ReleaseSRWLockExclusive(&g_afLock);
}

static void AfTick(HfMod* owner, float dt, void* user)
{
    static int installed;
    if (installed < 0 || !g_fired[HF_EVENT_ENTITIES_READY] || !g_game || !g_armory || !g_loadoutTable) return;
    if (!installed)
    {
        HfScreen screen = {.size = sizeof screen, .name = "Armory weapon filter", .draw = AfDraw};
        g_afScreen = ApiAddScreen(owner, &screen);
        installed = g_afScreen && AfAttach(owner) ? 1 : -1;
        Note("Armory filter: %s", installed > 0 ? "watching Weaponry" : "unavailable, keeping the game's list");
    }
    if (g_afUi && !g_afUi->busy && (g_afUi->key.generation || g_afOpen)) AfUpdate(g_afUi, AfWindow());
}

static void ArmoryFilterStart(void)
{
    if (strcmp(g_build, "25480438")) return;
    for (int i = 0; i < g_modCount; ++i)
        if (g_mods[i].loaded && !strcmp(g_mods[i].id, "local.private-armory-source"))
        {
            Note("Armory filter: disable the standalone Armory Filter to use the built-in button");
            return;
        }
    g_afOwner.api = &g_api;
    g_afOwner.loaded = 1;
    g_afOwner.log = g_log;
    AfLocalSkull(&g_afButton);
    if (ApiOn(&g_afOwner, HF_EVENT_MODS_CHANGED, AfChanged, NULL) || !ApiOnGameThread(&g_afOwner, AfTick, NULL))
        Note("Armory filter: unable to register for updates");
}
