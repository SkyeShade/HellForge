// Keeps game.dll off the 4 GB boundaries. With one at or below game.dll+0x3740000, as in every known crash, its copy
// protection leaves the pointers in it unmoved, and the game dies in game.dll's start-up, reading 0x182113AD8 or calling
// 0x18210EE10. Two starts with one further up went fine (docs/crash-guards.md). Windows picks the place before any code
// can see it, so 64 KB below each boundary is held until game.dll is mapped. Where its place is taken, Windows maps a
// DLL elsewhere.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <wchar.h>
#include "game_room.h"
#include "net_gate.h"

#define STEP 0x100000000ull
#define ROOM 0x10000u
#define DLLS_LOW 0x7FF000000000ull  // the boundaries where Windows places DLLs
#define DLLS_HIGH 0x7FFF00000000ull
#define ELSEWHERE 16                // and those above where it maps a DLL whose own place is taken
#define PROBE_BYTES 0x5000000u      // about game.dll's image: finds that place

static void *g_held[(DLLS_HIGH - DLLS_LOW) / STEP + 1 + ELSEWHERE];
static int g_heldCount;

// The last 64 KB below count boundaries from first on. One already in use keeps an image off its boundary too.
static void Hold(uintptr_t first, int count)
{
    for (int i = 0; i < count && g_heldCount < (int)(sizeof g_held / sizeof g_held[0]); i++)
    {
        void *at = VirtualAlloc((void *)(first + i * STEP - ROOM), ROOM, MEM_RESERVE, PAGE_NOACCESS);
        if (at) g_held[g_heldCount++] = at;
    }
}

static void HoldAll(void)
{
    Hold(DLLS_LOW, (int)((DLLS_HIGH - DLLS_LOW) / STEP) + 1);
    void *probe = VirtualAlloc(NULL, PROBE_BYTES, MEM_RESERVE, PAGE_NOACCESS);
    if (!probe) return;
    VirtualFree(probe, 0, MEM_RELEASE);
    Hold(((uintptr_t)probe / STEP + 1) * STEP, ELSEWHERE);
}

// Under the loader lock, with the DLL mapped and none of its code run.
static void OnDllLoaded(const wchar_t *name)
{
    if (_wcsicmp(name, L"game.dll")) return;
    while (g_heldCount > 0) VirtualFree(g_held[--g_heldCount], 0, MEM_RELEASE);
}

void GameRoomStart(void)
{
    if (!GetModuleHandleW(L"game.dll") && NetGateWatchLoads(OnDllLoaded)) HoldAll();
}
