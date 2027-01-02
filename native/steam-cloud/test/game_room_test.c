// game_room.c: while its places are held nothing the size of game.dll fits across a 4 GB boundary, and a real DLL load
// named game.dll lets them go. Usage: game_room_test.exe <any DLL> <folder to copy it to as game.dll>
#include "../game_room.c"
#include <stdio.h>

typedef struct { USHORT length, capacity; PWSTR text; } Name;
typedef struct { ULONG flags; const Name *full, *base; PVOID image; ULONG size; } Loaded;
typedef VOID (CALLBACK *Notice)(ULONG reason, const Loaded *data, PVOID context);
static void (*g_loaded)(const wchar_t *);
static VOID CALLBACK OnNotice(ULONG reason, const Loaded *data, PVOID context)
{
    wchar_t name[64] = {0};
    (void)context;
    if (reason != 1 || data->base->length >= sizeof name) return;
    memcpy(name, data->base->text, data->base->length);
    g_loaded(name);
}
bool NetGateWatchLoads(void (*loaded)(const wchar_t *name)) // net_gate.c's, without the gate
{
    PVOID cookie;
    LONG(NTAPI *watch)(ULONG, Notice, PVOID, PVOID *) = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification");
    g_loaded = loaded;
    return watch && watch(0, OnNotice, NULL, &cookie) == 0;
}

#define IMAGE 0x4744000u // game.dll, build 25480438
#define CHECK(what) do { if (!(what)) { printf("FAIL game room: %s (line %d)\n", #what, __LINE__); return 1; } } while (0)
static bool Fits(uintptr_t at)
{
    void *block = VirtualAlloc((void *)at, IMAGE, MEM_RESERVE, PAGE_NOACCESS);
    if (block) VirtualFree(block, 0, MEM_RELEASE);
    return block == (void *)at;
}

int wmain(int argc, wchar_t **argv)
{
    CHECK(argc == 3);
    // the boundaries Windows' own DLLs leave free, tried where game.dll lay in two crashes and right above, where it
    // must still fit once the places are held
    uintptr_t open[32];
    int count = 0;
    for (uintptr_t at = DLLS_LOW; at <= DLLS_HIGH; at += STEP)
        if (Fits(at - 0x2CA0000) && Fits(at - 0x28A0000) && Fits(at)) open[count++] = at;
    CHECK(count > 0);

    GameRoomStart();
    CHECK(g_heldCount >= count);
    for (int i = 0; i < count; i++) CHECK(!Fits(open[i] - 0x2CA0000) && !Fits(open[i] - 0x28A0000) && Fits(open[i]));

    wchar_t path[MAX_PATH];
    swprintf(path, MAX_PATH, L"%ls\\other.dll", argv[2]);
    CHECK(CopyFileW(argv[1], path, FALSE) && LoadLibraryW(path));
    CHECK(g_heldCount >= count);
    swprintf(path, MAX_PATH, L"%ls\\game.dll", argv[2]);
    CHECK(CopyFileW(argv[1], path, FALSE) && LoadLibraryW(path));
    CHECK(g_heldCount == 0);
    for (int i = 0; i < count; i++) CHECK(Fits(open[i] - 0x2CA0000));
    printf("PASS game room: %d open boundaries kept clear until game.dll was mapped\n", count);
    return 0;
}
