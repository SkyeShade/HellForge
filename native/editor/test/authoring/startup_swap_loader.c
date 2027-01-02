/* Drive the loader's real lifecycle and registration logic with synthetic table outcomes. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "hellforge_mod.h"

typedef long LONG;
struct HfMod { int present; };
typedef struct Callback { HfMod* mod; HfEvent event; HfEventCallback function; void* user; } Callback;
enum { MAX_CALLBACKS = 8 };
static Callback g_callbacks[MAX_CALLBACKS];
static int g_callbackCount, g_callbacksLock;
static LONG g_fired[HF_EVENT_ENTITY_DELTA_UNAVAILABLE + 1], g_fireCount;
static HfEvent g_fireOrder[5];
static HfMod* g_liveSetup;
static int g_statsExtraDone[1];
static uintptr_t g_statsAllocations[1];

static void AcquireSRWLockExclusive(int* lock) { assert(!(*lock)++); }
static void ReleaseSRWLockExclusive(int* lock) { assert((*lock)-- == 1); }
static LONG InterlockedExchange(LONG* target, LONG value)
{ LONG old = *target; *target = value; return old; }
static int ModGone(HfMod* mod) { return !mod->present; }
static void StratagemPayloadsCheck(void) {}
static void ApplyFieldEdits(void) {}
static void OverlayStartIfReady(void) {}
static int StatsExtraKind(const char* kind) { assert(!strcmp(kind, "EntityDelta")); return 0; }
static void Deliver(HfEvent event)
{
    assert(!g_callbacksLock);
    for (int i = 0; i < g_callbackCount; i++)
        if (g_callbacks[i].event == event)
            g_callbacks[i].function(g_callbacks[i].mod, event, g_callbacks[i].user);
}

#include "startup-swap-loader.extracted.h"

static void Record(HfMod* mod, HfEvent event, void* user)
{
    assert(mod->present && !g_callbacksLock);
    *(HfEvent*)user = event;
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    const int enable = !strcmp(argv[1], "ready");
    HfMod early = {1}, late = {1};
    HfEvent first = 0, later = 0, wrong = 0;
    HfEvent expected = enable ? HF_EVENT_ENTITY_DELTA_READY : HF_EVENT_ENTITY_DELTA_UNAVAILABLE;
    HfEvent opposite = enable ? HF_EVENT_ENTITY_DELTA_UNAVAILABLE : HF_EVENT_ENTITY_DELTA_READY;
    assert(ApiOn(&early, expected, Record, &first) == 0);
    assert(ApiOn(&early, opposite, Record, &wrong) == 0);
    Fire(HF_EVENT_GAME_LOADED);
    Fire(HF_EVENT_ENTITIES_READY);
    Fire(HF_EVENT_PROJECTILES_READY);
    Fire(HF_EVENT_NETWORK_READY);
    WatchEntityDelta();
    assert(!first && !wrong && g_fireCount == 4);
    g_statsAllocations[0] = enable;
    WatchEntityDelta();
    assert(!first && !wrong && g_fireCount == 4);
    g_statsExtraDone[0] = 1;
    WatchEntityDelta();
    assert(first == expected && !wrong && g_fireCount == 5 && g_fireOrder[4] == expected);
    first = 0;
    WatchEntityDelta();
    assert(!first && !wrong && g_fireCount == 5);
    assert(ApiOn(&late, expected, Record, &later) == 0 && later == expected);
    assert(ApiOn(&late, opposite, Record, &wrong) == 0 && !wrong);
    printf("PASS loader EntityDelta outcome: %s, early and late subscribers\n", argv[1]);
}
