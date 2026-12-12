/* HellForge mod loader (docs/modding/README.md, docs/internals.md): loaded into the copied game by the steam_api64.dll stand-in when a session has code
 * mods. It reads the session's plan (%HELLFORGE_MODLOADER_PLAN%, written by HellForge.Cli mods-stage for the session runner),
 * loads each enabled code mod and calls its hellforge_mod_init with the SDK (native/mod-sdk/hellforge_mod.h), then watches the game
 * start and delivers the SDK's events. Hooks use MinHook 1.3.4 (BSD-2, MinHook-LICENSE.txt).
 *
 * Plan lines, tab-separated:
 *   build <id>                              logs <folder>
 *   game_pin <module> <rva hex> <hex bytes> [<hex bytes> ...]       (any of them means "decoded"; the build's own by default)
 *   network_config <module> <rva hex>       ([[module+rva]] is the engine's network configuration)
 *   entity_region <size> <map header hex>
 *   component <name> <offset> <header hex> <index> <indices> <records> <record offset> <stride>
 *   mod <id> <folder> <dll> [live]           (live: SDK 16, it may be taken out while the game runs)
 *   mod_version <id> <version>              (a code mod's version, for modloader.log)
 *   stat <mod id> ...                       (stats.c)
 *   nettype <mod id> <name> <kind> <expect bits> <expect min> <bits>   (a mod's networkFieldTypes: nettypes.c)
 *   function <name> <module> <rva hex> <hook 0|1> <code pattern>  (a game function by name, added to the build's own)
 *   global <name> <module> <rva hex> <witness rva hex> <witness code>  (a game global by name, likewise) */
#define WIN32_LEAN_AND_MEAN
#define HF_MOD_LOADER
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <tlhelp32.h>
#include <dbghelp.h> /* MiniDumpWriteDump's types: the small crash dump (crash_notes.c) */
#include "hellforge_mod.h"
#include "MinHook.h"
#include "hde/hde64.h" /* MinHook's instruction decoder: FarHook */
#include "../common/hf_privacy.h"
#include "../common/hf_log_header.h"

#define MAX_MODS 192 /* code and stats mods from the plan, then Lua mods (lua_bridge.c) */
#define MAX_COMPONENTS 64
#define MAX_CALLBACKS 256
#define MAX_PINS 4
#define STATUS_MAX 192 /* a mod's status line with its 0 (SDK 16, set_status: mod_status.c) */

struct HfMod
{
    const HfApi* api; /* first, for HF_API(mod) (SDK 6) */
    char id[80];
    char folder[MAX_PATH * 3];
    wchar_t dll[MAX_PATH];
    HMODULE module;
    HANDLE log;
    int loaded;
    char last[512]; /* its last log line (last_log: why a call was refused) */
    int lua;        /* a Lua mod (lua.<name>), registered through the Lua bridge while the game runs (lua_bridge.c) */
    char name[128]; /* a Lua mod's name as its runtime gave it (SDK 10, mods) */
    int order;      /* its place in load order (0 loads first): its index, until a live change reorders (live_mods.c) */
    /* SDK 16, live mods (live_code.c): its manifest's "live": true (the plan's "live", or a live change's), so it may be
     * set up and taken out while the game runs; how it was set up (HF_LOAD_BOOT, HF_LOAD_LIVE); taken out, or being:
     * the API refuses what it would add then; its DLL's image (the writes and threads it started are known by address);
     * its optional hellforge_mod_unload. */
    int live;
    uint32_t phase;
    volatile LONG removing;
    int removed;
    int staging; /* a new version set up beside the running one until the change is made (live_mods.c) */
    int leftover; /* taken out with something of it possibly left (live_code.c CodeRemove): its entry is never set up again */
    uintptr_t imageBase, imageEnd;
    int (*unload)(const HfApi* api, HfMod* mod, uint32_t reason);
    char version[64]; /* a code mod's version, from the plan (mod_identity.c) */
    char status[STATUS_MAX];      /* its status line for the player (SDK 16, set_status), as the launcher shows it */
    char statusGiven[STATUS_MAX]; /* the text set_status was given last, to skip the same text again cheaply */
};

typedef struct Component
{
    char name[64];
    uint64_t offset;
    uint8_t header[28];
    uint32_t index, indices, records, recordOffset, stride;
} Component;

typedef struct Callback
{
    HfMod* mod;
    HfEvent event;
    HfEventCallback function;
    void* user;
} Callback;

static char g_build[32] = "unknown";
static wchar_t g_logs[MAX_PATH];
static HANDLE g_log = INVALID_HANDLE_VALUE;
static char g_pinModule[64];
static uint32_t g_pinRva;
static uint8_t g_pins[MAX_PINS][32];
static size_t g_pinLength[MAX_PINS];
static int g_pinCount;
static char g_networkModule[64];
static uint32_t g_networkRva;
static uint64_t g_regionSize;
static uint8_t g_mapHeader[28];
static Component g_components[MAX_COMPONENTS];
static int g_componentCount;
static HfMod g_mods[MAX_MODS];
static int g_modCount;
/* Code mods are set up (hellforge_mod_init) in the order of their ids, the same on every player's machine, so what they
 * register is numbered alike in co-op (stratagem types, abilities, behaviours, projectiles, damage types) whatever each
 * player's load order (2026-10-18: friends with the same mods in another order). g_mods stays in load order: the
 * deferred edits queued while they set up apply in it (fields.c), so the top mod still wins a conflict. */
static int g_modsSettingUp;
static void PlanModVersion(const char* id, const char* version); /* mod_identity.c */
static int ModLoadIndex(const HfMod* mod) { return mod >= g_mods && mod < g_mods + g_modCount ? mod->order : MAX_MODS; }
/* The code mods' set-up order: indices into g_mods by mod id. */
static void SetupOrder(int order[MAX_MODS])
{
    for (int i = 0; i < g_modCount; i++) order[i] = i;
    for (int i = 1; i < g_modCount; i++)
        for (int j = i; j > 0 && strcmp(g_mods[order[j - 1]].id, g_mods[order[j]].id) > 0; j--)
        {
            int t = order[j];
            order[j] = order[j - 1];
            order[j - 1] = t;
        }
}
static Callback g_callbacks[MAX_CALLBACKS];
static int g_callbackCount;
static SRWLOCK g_callbacksLock = SRWLOCK_INIT; /* a live change takes a mod's callbacks out (live_code.c) */
static volatile LONG g_fired[HF_EVENT_SESSION_END + 1];
/* The load events in the order they fired (a mod set up while the game runs hears them in it: live_code.c). */
static HfEvent g_fireOrder[4];
static volatile LONG g_fireCount;
/* The mod a live change is setting up (live_code.c): on() calls it back after its init, not inside it. */
static HfMod* g_liveSetup;
/* The mod whose hellforge_mod_init or event callback this thread is running, or NULL: a write's mod when the write was a
 * tail call (live_code.c ModOfWrite). */
static _Thread_local HfMod* g_callingMod;
/* A mod being taken out by a live change: what it asks to add is refused (live_code.c). */
static int ModGone(const HfMod* mod) { return mod != NULL && mod->removing; }
/* Numbered content a live set-up registers (live_content.c): the kinds numbered in call order, where a registration's
 * entry goes (the array's next one, or a stand-in for the entry of a mod the change takes out; NULL when the change's
 * numbering refuses it), and which entries a mod taken out left (tomb) or the change takes out (gone). */
enum { LC_STRATAGEM, LC_PROJECTILE, LC_DAMAGE, LC_BEHAVIOUR, LC_ABILITY, LC_KINDS, LC_WEAPON = LC_KINDS }; /* weapons: tombs only */
static void* LiveEntry(int kind, HfMod* mod, const char* name, uint32_t* index);
static int LiveTomb(int kind, uint32_t index);
static int LiveGone(int kind, uint32_t index);
static void LiveRefuse(HfMod* mod, const char* kind, const char* name, const char* why);
/* Where content installs write game memory: ApiWrite at boot, a live change's batch (live_content.c LivePut). */
typedef int (*PutFn)(uintptr_t address, const void* bytes, size_t size);
static uintptr_t g_region;
static SRWLOCK g_lock = SRWLOCK_INIT;
static int g_hooksReady;
static HfApi g_api;

/* ---- logging ---------------------------------------------------------------------------------------------------- */

#include "logging.c" /* Note, NoteDiagnostic, OpenLog and ApiLog */

/* ---- patch sites (the difficulty diagnostics) ------------------------------------------------------------------- */

#include "patch_registry.c" /* B.2: the writes the difficulty install makes, for the site audit */

/* ---- arrays whose entries never move ---------------------------------------------------------------------------- */

#include "stable_array.c" /* the registry's and the definition blocks' growable arrays */

/* ---- memory ----------------------------------------------------------------------------------------------------- */

#include "perf_fixes.c" /* HELLFORGE_PERF_OFF: which performance fixes stay off */
#include "safe_read.c"  /* SafeRead: small reads copied in place, a fault turned into the failure return */

#include "index_rows.c"

/* Every range of game.dll HellForge has written (the Lua bridge's hellforge_lua_rewrites): its rva and size, a range
 * that touches the last one joined to it. A Lua runtime proving game code against reviewed bytes asks for them. A mod's
 * own writes (HfApi.write, g_modWriting) are not HellForge's: a pin over one reads as the difference it is. */
#define REWRITE_MAX 16384
static uint32_t g_rewriteRva[REWRITE_MAX], g_rewriteSize[REWRITE_MAX];
static int g_rewriteCount;
static SRWLOCK g_rewriteLock = SRWLOCK_INIT;
static _Thread_local int g_modWriting;
static void NoteRewrite(uintptr_t address, size_t size)
{
    HMODULE game = GetModuleHandleA("game.dll");
    if (game == NULL || size == 0 || g_modWriting) return;
    IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)((uint8_t*)game + ((IMAGE_DOS_HEADER*)game)->e_lfanew);
    uintptr_t base = (uintptr_t)game;
    if (address < base || address + size > base + nt->OptionalHeader.SizeOfImage) return;
    uint32_t rva = (uint32_t)(address - base);
    AcquireSRWLockExclusive(&g_rewriteLock);
    int last = g_rewriteCount - 1;
    if (last >= 0 && rva <= g_rewriteRva[last] + g_rewriteSize[last] && rva + size >= g_rewriteRva[last])
    {
        uint32_t start = rva < g_rewriteRva[last] ? rva : g_rewriteRva[last];
        uint32_t end = rva + (uint32_t)size > g_rewriteRva[last] + g_rewriteSize[last] ? rva + (uint32_t)size : g_rewriteRva[last] + g_rewriteSize[last];
        g_rewriteRva[last] = start;
        g_rewriteSize[last] = end - start;
    }
    else if (g_rewriteCount < REWRITE_MAX) { g_rewriteRva[g_rewriteCount] = rva; g_rewriteSize[g_rewriteCount++] = (uint32_t)size; }
    ReleaseSRWLockExclusive(&g_rewriteLock);
}

/* A live change's install of a boot-time patch (live_content.c, the difficulty's): that thread's writes are queued for the
 * change's freeze instead. */
static volatile DWORD g_writeQueueThread;
static int (*g_writeQueue)(uintptr_t address, const void* data, size_t size);

static int ApiWrite(uintptr_t address, const void* data, size_t size)
{
    if (g_writeQueueThread != 0 && g_writeQueueThread == GetCurrentThreadId()) return g_writeQueue(address, data, size);
    DWORD previous;
    if (!VirtualProtect((void*)address, size, PAGE_EXECUTE_READWRITE, &previous)) return 1;
    memcpy((void*)address, data, size);
    VirtualProtect((void*)address, size, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), (void*)address, size);
    NoteRewrite(address, size);
    RecordPatch(address, data, size);
    return 0;
}

static int ApiWriteU32If(HfMod* mod, uintptr_t address, uint32_t expect, uint32_t value)
{
    uint32_t current;
    if (address == 0 || SafeRead(address, &current, 4)) return 1;
    if (current == value) return 0;
    if (current != expect)
    {
        ApiLog(mod, "left alone: 0x%llx holds %u, expected %u", (unsigned long long)address, current, expect);
        return 1;
    }
    if (ApiWrite(address, &value, 4)) return 1;
    ApiLog(mod, "0x%llx: %u -> %u", (unsigned long long)address, expect, value);
    return 0;
}

static uintptr_t ApiModuleBase(const char* module, size_t* size)
{
    if (size != NULL) *size = 0;
    HMODULE handle = module != NULL ? GetModuleHandleA(module) : NULL;
    if (handle == NULL) return 0;
    if (size != NULL)
    {
        IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)handle;
        IMAGE_NT_HEADERS64* nt = (IMAGE_NT_HEADERS64*)((uint8_t*)handle + dos->e_lfanew);
        *size = nt->OptionalHeader.SizeOfImage;
    }
    return (uintptr_t)handle;
}

#include "patch_audit.c" /* B.2: the difficulty install's recorded sites and their byte audit */

static int Hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* An IDA-style pattern ("48 8B ?? 24 ?? E8"): its bytes and which of them count (0 for ? and ??). The number of bytes,
 * or 0 for an empty or malformed pattern. */
static size_t ParsePattern(const char* pattern, uint8_t bytes[256], uint8_t mask[256])
{
    size_t count = 0;
    for (const char* c = pattern; c != NULL && *c && count < 256;)
    {
        if (*c == ' ') { c++; continue; }
        if (c[0] == '?')
        {
            mask[count] = 0;
            bytes[count++] = 0;
            c += c[1] == '?' ? 2 : 1;
            continue;
        }
        int high = Hex(c[0]), low = c[1] ? Hex(c[1]) : -1;
        if (high < 0 || low < 0) return 0;
        mask[count] = 1;
        bytes[count++] = (uint8_t)(high << 4 | low);
        c += 2;
    }
    return count;
}

/* The pattern's first match in [from, to); 0 none. */
static uintptr_t FindPatternIn(uintptr_t from, uintptr_t to, const uint8_t* bytes, const uint8_t* mask, size_t count)
{
    for (uintptr_t p = from; p + count <= to; p++)
    {
        size_t i = 0;
        while (i < count && (!mask[i] || ((uint8_t*)p)[i] == bytes[i])) i++;
        if (i == count) return p;
    }
    return 0;
}

static uintptr_t ApiFindPattern(const char* module, const char* pattern)
{
    uint8_t bytes[256], mask[256];
    size_t count = ParsePattern(pattern, bytes, mask);
    size_t size;
    uintptr_t base = ApiModuleBase(module, &size);
    if (base == 0 || count == 0) return 0;
    uintptr_t at = base, end = base + size;
    while (at < end)
    {
        MEMORY_BASIC_INFORMATION info;
        if (!VirtualQuery((void*)at, &info, sizeof info)) break;
        uintptr_t regionEnd = (uintptr_t)info.BaseAddress + info.RegionSize;
        if (regionEnd > end) regionEnd = end;
        DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_WRITECOPY;
        uintptr_t found = info.State == MEM_COMMIT && (info.Protect & readable) && !(info.Protect & PAGE_GUARD) ?
            FindPatternIn(at, regionEnd, bytes, mask, count) : 0;
        if (found != 0) return found;
        at = regionEnd;
    }
    return 0;
}

/* game.dll's decoded code pages report PAGE_READWRITE, so MinHook refuses them as not executable (error 7). The page
 * holding a hook target is made executable (it runs as code already), and MinHook then hooks it like any other. */
static void MakeExecutable(uintptr_t target)
{
    MEMORY_BASIC_INFORMATION page;
    if (!VirtualQuery((void*)target, &page, sizeof page) || page.State != MEM_COMMIT) return;
    DWORD protect = page.Protect & 0xFF, previous;
    if (protect == PAGE_READWRITE || protect == PAGE_WRITECOPY) VirtualProtect((void*)target, 16, PAGE_EXECUTE_READWRITE, &previous);
    else if (protect == PAGE_READONLY) VirtualProtect((void*)target, 16, PAGE_EXECUTE_READ, &previous);
}

/* A pointer-sized swap that another thread may read at the same time: atomic where it is aligned. */
static int SwapPointer(uintptr_t at, void* value, void** old)
{
    DWORD protect;
    if (!VirtualProtect((void*)at, 8, PAGE_EXECUTE_READWRITE, &protect)) return 1;
    /* the old pointer is handed back before the new one is in place: a call through it may come at once */
    memcpy(old, (void*)at, 8);
    if ((at & 7) == 0) InterlockedExchangePointer((void* volatile*)at, value);
    else memcpy((void*)at, &value, 8);
    VirtualProtect((void*)at, 8, protect, &protect);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, 16);
    NoteRewrite(at, 8);
    return 0;
}

#include "paid_guard.c" /* before hooks.c: what mods may not hook or write, and the backend's list of refused paid ids */
#include "hooks.c" /* every hook, a mod's or HellForge's own: one chain per function (SDK 13) */
#include "functions.c" /* after hooks.c: game functions by name (SDK 16) */
#include "globals.c" /* game globals by name (SDK 16) */
#include "overlay.c" /* SDK 17 screens, drawn by hellforge_overlay.dll */

/* ---- network field types ---------------------------------------------------------------------------------------- */

static uint64_t Murmur64A(const void* key, size_t length)
{
    const uint64_t m = 0xC6A4A7935BD1E995ull;
    uint64_t h = length * m;
    const uint8_t* data = (const uint8_t*)key;
    size_t whole = length / 8 * 8;
    for (size_t i = 0; i < whole; i += 8)
    {
        uint64_t k;
        memcpy(&k, data + i, 8);
        k *= m;
        k ^= k >> 47;
        h = (h ^ (k * m)) * m;
    }
    if (whole != length)
    {
        uint64_t tail = 0;
        for (size_t i = length; i > whole; i--) tail = (tail << 8) | data[i - 1];
        h = (h ^ tail) * m;
    }
    h ^= h >> 47;
    h *= m;
    return h ^ (h >> 47);
}

#include "nettypes.c" /* what mods ask of the field types: the plan's nettype lines, set_network_field_bits, live changes */

/* ---- entity component records ----------------------------------------------------------------------------------- */

/* Whether a region VirtualQuery describes is a whole private allocation, committed, read-only or read-write. */
static int PrivateAllocation(const MEMORY_BASIC_INFORMATION* info)
{
    return info->State == MEM_COMMIT && info->Type == MEM_PRIVATE && info->BaseAddress == info->AllocationBase &&
        (info->Protect == PAGE_READONLY || info->Protect == PAGE_READWRITE);
}

/* Whether the region is such an allocation of exactly the profile's size, starting with its map header. */
static int EntityRegionIs(const MEMORY_BASIC_INFORMATION* info)
{
    uint8_t header[28];
    return PrivateAllocation(info) && info->RegionSize == g_regionSize && !SafeRead((uintptr_t)info->BaseAddress, header, 28) &&
        memcmp(header, g_mapHeader, 28) == 0;
}

/* One private, committed allocation of exactly the profile's size starting with its map header; 0 if absent or not unique. */
static uintptr_t FindEntityRegion(void)
{
    if (g_regionSize == 0) return 0;
    uintptr_t found = 0, at = 0x10000;
    MEMORY_BASIC_INFORMATION info;
    while (VirtualQuery((void*)at, &info, sizeof info))
    {
        uintptr_t next = (uintptr_t)info.BaseAddress + info.RegionSize;
        if (EntityRegionIs(&info))
        {
            if (found) return 0;
            found = (uintptr_t)info.BaseAddress;
        }
        if (next <= at) break;
        at = next;
    }
    return found;
}

static uintptr_t RegisteredRecord(const Component* c, uint64_t resource, uint32_t* stride); /* registry.c */
static uintptr_t CurrentTableRecord(const Component* c, uint64_t resource, uint32_t* stride, int shared, int* used); /* registry.c */
static int CopiesBase(uint64_t entity); /* registry.c */

/* The plan's component of that name, the last one (registry.c's ComponentNamed takes the first). */
static const Component* LastComponentNamed(const char* name)
{
    const Component* c = NULL;
    for (int i = 0; i < g_componentCount && name != NULL; i++)
        if (strcmp(g_components[i].name, name) == 0) c = &g_components[i];
    return c;
}

/* The one vanilla record of the component the resource's index rows name: its index; -1 when none or several do, or a
 * row does not read as an index row. rows: the component's index rows (ReadIndexRows). */
static int64_t VanillaRecordOf(const Component* c, const uint8_t* rows, uint64_t resource)
{
    int64_t selected = -1;
    int owners = 0;
    for (uint32_t row = 0; row < c->indices; row++)
    {
        uint64_t id;
        uint32_t record, flags;
        IndexRowAt(rows, row, &id, &record, &flags);
        if (record >= c->records || flags != 0) return -1;
        if (id == resource) { owners++; selected = record; }
    }
    return owners == 1 ? selected : -1;
}

/* Whether another entity (not a copy of a base) names the selected record too: refused (1) unless `shared`. */
static int SharedRecordRefused(const Component* c, const uint8_t* rows, uint64_t resource, uint32_t selected, int shared)
{
    for (uint32_t row = 0, sharers = 0; row < c->indices; row++)
    {
        const uint8_t* entry = rows + (size_t)row * 16;
        uint64_t id;
        uint32_t record;
        memcpy(&id, entry, 8);
        memcpy(&record, entry + 8, 4);
        if (id != 0 && id != resource && record == selected && !CopiesBase(id) && ++sharers > 0 && !shared) return 1;
    }
    return 0;
}

/* An entity's record of a component: its own (a mod's entity), or the one vanilla record naming it; a record other
 * entities share too only with `shared` (for reading). */
static uintptr_t ComponentRecordOf(const char* name, uint64_t resource, uint32_t* stride, int shared)
{
    if (stride != NULL) *stride = 0;
    uintptr_t region = g_region;
    const Component* c = LastComponentNamed(name);
    if (region == 0 || c == NULL) return 0;
    uintptr_t own = RegisteredRecord(c, resource, stride); /* a weapon a mod added: its own record, in HellForge's table */
    if (own != 0) return own;
    /* The table the game reads now: once the registry has copied a table, the loaded region's is stale. */
    int used = 0;
    uintptr_t current = CurrentTableRecord(c, resource, stride, shared, &used);
    if (used) return current;
    if (c->recordOffset != c->indices * 16) return 0;
    uint8_t head[32];
    if (SafeRead(region + c->offset - 4, head, 32)) return 0;
    uint32_t index, extent;
    memcpy(&index, head, 4);
    memcpy(&extent, head + 20, 4);
    if (index != c->index || memcmp(head + 4, c->header, 28) != 0 || (uint64_t)c->recordOffset + (uint64_t)c->records * c->stride > extent) return 0;
    const uint8_t* rows = ReadIndexRows(region + c->offset + 28, c->indices);
    if (rows == NULL) return 0;
    int64_t selected = VanillaRecordOf(c, rows, resource);
    if (selected < 0 || SharedRecordRefused(c, rows, resource, (uint32_t)selected, shared)) return 0;
    if (stride != NULL) *stride = c->stride;
    return region + c->offset + 28 + c->recordOffset + (uintptr_t)selected * c->stride;
}

static uintptr_t ApiComponentRecord(const char* name, uint64_t resource, uint32_t* stride)
{
    return ComponentRecordOf(name, resource, stride, 0);
}

/* A content name's identity (SDK 6): a short name ("pelican_gatling", no '/' or ':') becomes "<mod id>:<name>"; a full
 * name ("my_name/my_mod/pelican") stays as it is, so content named before keeps its ids. */
static const char* Identity(HfMod* mod, const char* name, char* buffer, size_t size)
{
    if (mod == NULL || name == NULL || name[0] == 0 || strchr(name, '/') != NULL || strchr(name, ':') != NULL) return name;
    snprintf(buffer, size, "%s:%s", mod->id, name);
    return buffer;
}

/* ---- events ----------------------------------------------------------------------------------------------------- */

static int StatsHasComponents(void);
static int StatsComponentsPending(void);
static void StatsApplyComponents(uint8_t* state);
static void StatsBeginComponents(void);
static void StatsFinishComponents(uint8_t* state);
/* Co-op diagnostics (coop_diag.c, after live.c): a line in coop-diagnostics.log, and a missile to follow after launch. */
static void CoopDiag(const char* format, ...);
static void CoopDiagMissile(uint32_t missile, const char* how);
/* The network apply switch extended to the added network types (netapply.c, after live.c: the co-op role). */
static int g_netSwitchState;
static int InstallNetSwitch(uintptr_t game, int pinsReady);
/* A friend's dead connection closed once the game session lets them go (netreap.c): rejoining after a crash. */
static int g_reapState;
static int InstallReaper(int pinsReady);
/* SDK 7 events (events.c, after abilities.c: the silo countdowns listen for a mission's end). */
static int ApiSubscribe(HfMod* mod, uint32_t kind, HfListener listener, void* user, int32_t priority);
/* SDK 16's mod channel (channel.c, after live.c): its game functions, once they read as reviewed. */
static void ChannelInstall(uintptr_t game);
#include "registry.c"
#include "table_growth.c" /* the component tables the registry grows */
#include "registry_fired.c" /* what a weapon fires: its beam or arc type, its spray damage */
#include "registry_load.c" /* the registry at work when the entity data loads */
#include "damage.c"
#include "beam_arc.c"
#include "explosions.c"
#include "state_moves.c" /* arrays moved out of the game state */
#include "projectiles.c"
#include "stratagems.c"
#include "difficulty.c"
#include "difficulty_ui.c" /* the level on the war table and in the HUD */
#include "difficulty_missions.c" /* its missions and objectives */
#include "difficulty_countdown.c" /* its mission countdown */
#include "difficulty_codes.c" /* a mixed mission's launch code */
#include "difficulty_cities.c" /* its larger structured maps and cities */
#include "difficulty_carvers.c" /* before difficulty_maps.c: NavRetile re-files the navmesh's carvers */
#include "entity_table.c" /* the entity records behind the Game block; PhysicsPools raises them */
#include "difficulty_maps.c" /* after difficulty_cities.c: its larger maps (the radii stub ends through the city copies) */
#include "difficulty_towns.c" /* after difficulty_maps.c: towns on larger maps, their counters and guards */
#include "difficulty_streets.c" /* after difficulty_towns.c: city streets on larger maps */
#include "difficulty_terrain.c" /* terrain heights on larger maps */
#include "difficulty_artillery.c" /* the SEAF Artillery's reach on larger maps */
#include "difficulty_block.c" /* the generation block's moved arrays */
#include "difficulty_diag.c" /* its diagnostics and their watch */
#include "difficulty_install.c" /* after every difficulty file: the checks and the install, in their order */
#include "director.c" /* after difficulty.c: its rosters and the difficulty copies; enemy_rosters.c with it */
#include "behaviours.c"
#include "behaviour_turret.c" /* right after behaviours.c: the turret behaviour (TurretUpdate) */
#include "crash_notes.c" /* after behaviours.c: the crash and freeze notes (BHV_CLOCK) */
#include "packages.c"
#include "loadout_preview.c"
#include "armory_diag.c" /* the Armory thumbnails' stalls, from packages.c's game-thread update */
#include "forge_credits.c"
#include "warbonds.c" /* after forge_credits.c: mods' warbonds in the game's warbond table */
#include "warbond_list.c" /* after warbonds.c: more than the game's 32 warbonds */
#include "warbond_pager.c" /* after warbond_list.c: the Acquisition Center's pager past 32 cards */
#include "warbond_texts.c" /* after warbond_list.c: the spent and unlock texts in a mod warbond's currency */
#include "warbond_showcase.c" /* after warbond_texts.c: the Helldiver and background beside a mod warbond's card */
#include "terminal_camera.c" /* before terminal.c: the terminal starts its glide */
#include "terminal.c"
#include "abilities.c"
#include "moved_fields.c" /* before events.c: the managers' fields a mod may move, where the game's code addresses them */
#include "events.c"
#include "stats.c"
#include "boosters.c" /* after stats.c (the booster table), before fields.c (content, find) */
#include "fields.c" /* after stats.c: it reports conflicts with stats edits */
#include "fields_live.c" /* right after fields.c: its live edits */
#include "refs.c"
#include "passives.c"
#include "perks.c"
#include "actions.c" /* after refs.c (packages) and events.c (the readers) */
#include "shots.c" /* after actions.c: the players (event_polls.c), RefCheck (refs.c), the field records (fields.c) */
#include "rounds.c" /* after shots.c: its players and wielders; the projectile and damage lists (projectiles.c, damage.c) */
#include "deploys.c" /* after rounds.c: RoundBase */
#include "shield_block.c" /* after event_polls.c: its readers; the game thread calls ShieldBlockTick */
#include "explosion_cover.c" /* an explosion's knockback waits for its damage's line of sight */
#include "render_guards.c" /* the renderer's freed-texture and full-job-pool crashes */
#include "perf_all.c" /* the performance fixes, after render_guards.c */

/* Set as the game quits (mod_status.c DllMain): its other threads are gone, and a lock one of them held stays held. */
static volatile LONG g_exiting;

/* An event to the mods registered for it (only: one mod's, a live set-up's replay), from a copy of the list taken
 * under its lock, so a callback may register more. As the game quits no lock is taken: no other thread is left to
 * change the list, and one that held a lock when it was ended would hold it for ever. */
static void DeliverTo(HfEvent event, const HfMod* only)
{
    static Callback copy[MAX_CALLBACKS];
    static SRWLOCK copying = SRWLOCK_INIT; /* the copy is one: the watch thread and a live change never deliver at once */
    int locked = !g_exiting;
    if (locked) AcquireSRWLockExclusive(&copying);
    int n = 0;
    if (locked) AcquireSRWLockShared(&g_callbacksLock);
    for (int i = 0; i < g_callbackCount; i++)
        if (g_callbacks[i].event == event && g_callbacks[i].mod->loaded && (only == NULL || g_callbacks[i].mod == only)) copy[n++] = g_callbacks[i];
    if (locked) ReleaseSRWLockShared(&g_callbacksLock);
    for (int i = 0; i < n; i++)
    {
        Note("event %d -> %s", (int)event, copy[i].mod->id);
        HfMod* outer = g_callingMod;
        g_callingMod = copy[i].mod;
        copy[i].function(copy[i].mod, event, copy[i].user);
        g_callingMod = outer;
    }
    if (locked) ReleaseSRWLockExclusive(&copying);
}

static void Deliver(HfEvent event) { DeliverTo(event, NULL); }

static void Fire(HfEvent event)
{
    if (event == HF_EVENT_ENTITIES_READY) StratagemPayloadsCheck(); /* nothing calls in an entity that is not there */
    if (event == HF_EVENT_ENTITIES_READY) ApplyFieldEdits(); /* SDK 6 deferred edits, before any mod hears of it */
    LONG at = g_fireCount; /* the load events only: a live set-up hears them again, never the session's end */
    if (!g_fired[event] && event <= HF_EVENT_PROJECTILES_READY && at < 4) { g_fireOrder[at] = event; InterlockedExchange(&g_fireCount, at + 1); }
    InterlockedExchange(&g_fired[event], 1);
    if (event == HF_EVENT_ENTITIES_READY) OverlayStartIfReady();
    Deliver(event);
}

static uint64_t ApiResourceHash(const char* name) { return name != NULL ? Murmur64A(name, strlen(name)) : 0; }

static int ApiOn(HfMod* mod, HfEvent event, HfEventCallback callback, void* user)
{
    if (mod == NULL || callback == NULL || event < HF_EVENT_GAME_LOADED || event > HF_EVENT_SESSION_END || ModGone(mod)) return 1;
    AcquireSRWLockExclusive(&g_callbacksLock);
    int ok = g_callbackCount < MAX_CALLBACKS;
    if (ok) g_callbacks[g_callbackCount++] = (Callback){mod, event, callback, user};
    ReleaseSRWLockExclusive(&g_callbacksLock);
    if (!ok) return 1;
    /* an event that fired already calls back at once, but not inside a live set-up: its replay delivers them in order */
    if (event != HF_EVENT_MODS_CHANGED && g_fired[event] && mod != g_liveSetup) callback(mod, event, user);
    return 0;
}

static const char* ApiBuildId(void) { return g_build; }
static const char* ApiModId(HfMod* mod) { return mod != NULL ? mod->id : ""; }
static const char* ApiModFolder(HfMod* mod) { return mod != NULL ? mod->folder : ""; }

/* SDK 6: the mod's last log line, and the session's logs folder (UTF-8; modloader.log and every mod-<id>.log). */
static const char* ApiLastLog(HfMod* mod) { return mod != NULL ? mod->last : ""; }
static const char* ApiLogsFolder(HfMod* mod)
{
    static char folder[MAX_PATH * 3];
    if (!folder[0] && g_logs[0]) WideCharToMultiByte(CP_UTF8, 0, g_logs, -1, folder, sizeof folder, NULL, NULL);
    return folder;
}

static int LiveExtraBefore(uintptr_t address, uint32_t* before);
static const char* LiveExtraHolder(uintptr_t address, uint32_t* value);

/* get_stat's values of the field a probe found, now and its base, into out (with the mod holding it). 0 when it does not
 * read. Called with g_statsLock held. */
static int StatValuesAt(const StatEdit* e, uint32_t type, HfLiveValue* out)
{
    uint32_t now = 0, base;
    if (SafeRead(e->address, &now, StatSize(e))) return 0;
    base = now;
    LiveExtraBefore(e->address, &base);
    for (int j = 0; j < g_statCount; j++)
    {
        const StatEdit* s = &g_stats[j];
        if (!s->applied || s->address != e->address || s->mod == NULL) continue;
        if (IsLocalStats(s->mod)) base = s->original;
        else out->mod = s->mod->id;
    }
    /* a Lua or code mod's live value of an entity delta or status multiplier is another mod's value too */
    uint32_t held;
    const char* holder = LiveExtraHolder(e->address, &held);
    if (holder != NULL) { out->mod = holder; base = held; }
    ValueOf(type, now, &out->now);
    ValueOf(type, base, &out->base);
    return 1;
}

/* SDK 6, get_stat: a stats field the snapshot found, read now; its base is the value without the Local Stats mod's edit
 * (another mod's, else the game's), as get_live's: a live write's (set_stat, the pipe) value from before it, live.c. */
static int ApiGetStat(HfMod* mod, const HfStat* stat, HfLiveValue* out)
{
    if (out == NULL) return 0;
    memset(out, 0, sizeof *out);
    if (mod == NULL || stat == NULL || stat->kind == NULL || stat->component == NULL) return 0;
    const char* component = stat->component[0] ? stat->component : "-"; /* the plan's "-": no component */
    uint32_t type = stat->type == HF_TYPE_F32 || stat->type == HF_TYPE_I32 || stat->type == HF_TYPE_U8 ? stat->type : HF_TYPE_U32;
    int result = 0;
    uintptr_t address = 0;
    uint32_t size = 4;
    AcquireSRWLockShared(&g_statsLock);
    for (int i = 0; i < g_statsProbeCount && !result; i++)
    {
        const StatEdit* e = &g_statsProbes[i];
        if (e->offset != stat->offset || e->resource != stat->resource || e->record != stat->record || !e->address ||
            strcmp(e->kind, stat->kind) || strcmp(e->component, component)) continue;
        if (!StatValuesAt(e, type, out)) break;
        address = e->address;
        size = StatSize(e);
        result = 1;
    }
    ReleaseSRWLockShared(&g_statsLock);
    /* a Lua or code mod's live edit there is another mod's value too */
    uint32_t value = 0;
    const char* holder = result ? LiveHolderAt(address, size, &value) : NULL;
    if (holder != NULL) { out->mod = holder; ValueOf(type, value, &out->base); }
    return result;
}

#include "decode_top.c" /* when game.dll counts as decoded: the top of each section unpacked */

static int GameLoaded(void)
{
    uintptr_t base = ApiModuleBase(g_pinModule, NULL);
    if (base == 0) return 0;
    if (g_pinCount == 0) return 1;
    for (int i = 0; i < g_pinCount; i++)
    {
        uint8_t bytes[32];
        if (!SafeRead(base + g_pinRva, bytes, g_pinLength[i]) && memcmp(bytes, g_pins[i], g_pinLength[i]) == 0) return DecodedToTheTop(base);
    }
    return 0;
}

/* game.dll loaded and decoded: what must come before the game's own set-up, then HF_EVENT_GAME_LOADED. */
static void WatchLoaded(void)
{
    if (g_fired[HF_EVENT_GAME_LOADED] || !GameLoaded()) return;
    Note("game.dll loaded and decoded");
    ReserveNearGame(ApiModuleBase("game.dll", NULL)); /* before the game's own allocations fill the 2 GB around it */
    PhysicsPools(ApiModuleBase("game.dll", NULL)); /* before the plugin setup builds the physics pools */
    RecordHashInstall(); /* before the plugin setup builds the destruction-record map */
    StateMoves(ApiModuleBase("game.dll", NULL)); /* before the plugin setup allocates the game state */
    KnnGridInstall(); /* before any level is generated */
    StartCrashWorker(); /* crash_notes.c: the thread that notes a stack overflow */
    AddVectoredExceptionHandler(0, CrashNote); /* after other vectored handlers; it only logs and passes the fault on */
    InstallFailFastNote();
    InstallLuaErrorNote(); /* crash_notes.c: a Lua error's message in its note */
    InstallBehaviours(ApiModuleBase("game.dll", NULL)); /* before the entity data loads: copies name them */
    MoveGenerationBlockEarly(ApiModuleBase("game.dll", NULL)); /* before the mods' handlers: the game makes the block with its world (#422) */
    StartRegistry();
    StartProjectiles();
    Fire(HF_EVENT_GAME_LOADED);
}

static void WatchProjectiles(void)
{
    if (g_fired[HF_EVENT_GAME_LOADED] && !g_fired[HF_EVENT_PROJECTILES_READY] && g_projectileState >= 0 && InstallProjectiles() &&
        g_projectileState == 1)
    {
        Note("projectile list ready");
        StatsTablesReady(ApiModuleBase("game.dll", NULL));
        Fire(HF_EVENT_PROJECTILES_READY);
        WantBlastPackages();
    }
}

/* game.dll fills its difficulty tables when it loads; code still being decoded gets 20 s. */
static void WatchDifficulty(void)
{
    if (!g_fired[HF_EVENT_GAME_LOADED] || g_difficultyState != 0) return;
    static ULONGLONG difficultySeen;
    uintptr_t game = ApiModuleBase("game.dll", NULL);
    if (game == 0) return;
    if (difficultySeen == 0) { difficultySeen = GetTickCount64(); g_difficultySeen = difficultySeen; }
    if (g_game == 0) g_game = game;
    InstallDifficultyPolled(game, GetTickCount64() - difficultySeen >= 20000);
}

/* The stats passes over the game's tables, and the per-player shots. */
static void WatchStats(void)
{
    if ((g_statCount || g_statsProbeCount) && !(g_statsTablesDone[0] && g_statsTablesDone[1] && g_statsTablesDone[2]) && g_fired[HF_EVENT_GAME_LOADED])
        StatsTablesReady(ApiModuleBase("game.dll", NULL));
    if (g_fired[HF_EVENT_PROJECTILES_READY]) StatsExtraReady();
    if (g_fired[HF_EVENT_GAME_LOADED]) { InstallBoosters(); StatsBoostersReady(); StatsMeleeReady(); WatchEnemyRosters(); StatsDirectorReady(); SummonsTick(); EnemyLimitsTick(); DeathExplosionsTick(); SpawnGuardsWatch(); VehicleBoxWatch(); EdgeBatchWatch(); MotionGridWatch(); AiQueryChunksWatch(); EdgeJoinLateWatch(); SteerLodWatch(); ShotsTick(); RoundsTick(); DeploysTick(); }
}

static void WatchInstalls(void)
{
    if (g_fired[HF_EVENT_GAME_LOADED] && g_tickState == 0) TickInstall();
    if (g_fired[HF_EVENT_GAME_LOADED]) PerfCorpseFreezeWatch();
    HeapTrimInstall();
    if (g_fired[HF_EVENT_GAME_LOADED]) { InstallLoadoutPreview(); InstallPreviewFit(); }
    if (g_fired[HF_EVENT_GAME_LOADED]) { InstallForgeCreditsColour(); InstallForgeCreditsRoll(); }
    if (g_fired[HF_EVENT_GAME_LOADED]) InstallLockedWarbonds();
    if (g_fired[HF_EVENT_GAME_LOADED]) { InstallModWarbonds(); CustomizeListInstall(); CustomizeGuardsWatch(); ApiTextsInstall(); }
    if (g_fired[HF_EVENT_GAME_LOADED]) { InstallTerminal(); InstallTerminalCamera(); }
    if (g_fired[HF_EVENT_GAME_LOADED]) { ShieldBlockInstall(); EventsInstall(); RearmInstall(); ExplosionCoverInstall(); }
    ExplosionCoverReport();
    AiPathBudgetWatch();
    if (g_fired[HF_EVENT_GAME_LOADED]) PerfSpreadSortInstall();
    EarlyStampPackagesInstall();
    RenderGuardsWatch(); /* from the start: the shader build runs before the game has loaded */
    if (g_fired[HF_EVENT_GAME_LOADED]) OverlapGridWatch();
    PerfSpeedTreeWatch();
    RenderJobCopiesWatch(); /* from the start too: the render jobs run from the first frame */
    RenderVersionRehashWatch();
    PerfScatterCamerasWatch();
    TreeLimitsWatch();
    SpanRescueInstall();
    if (g_fired[HF_EVENT_GAME_LOADED]) ChannelInstall(ApiModuleBase("game.dll", NULL));
    FnHooksTick(); /* functions.c: hooks by name waiting for their code */
    if (g_fired[HF_EVENT_GAME_LOADED] && g_abilityState == 0) InstallAbilities(ApiModuleBase("game.dll", NULL));
}

/* Once the added network types exist; code still being decoded gets 20 s. */
static void WatchNetSwitch(void)
{
    if (!g_fired[HF_EVENT_GAME_LOADED] || g_netSwitchState != 0 || g_networkTypesAdded != 2) return;
    static ULONGLONG netSeen;
    uintptr_t game = ApiModuleBase("game.dll", NULL);
    if (game == 0) return;
    if (netSeen == 0) netSeen = GetTickCount64();
    InstallNetSwitch(game, GetTickCount64() - netSeen >= 20000);
}

/* the transport's code is the exe's; it gets the same 20 s as game.dll's */
static void WatchReaper(void)
{
    if (!g_fired[HF_EVENT_GAME_LOADED] || g_reapState != 0 || strcmp(g_build, "25480438")) return;
    static ULONGLONG reapSeen;
    if (reapSeen == 0) reapSeen = GetTickCount64();
    InstallReaper(GetTickCount64() - reapSeen >= 20000);
}

static void WatchNetwork(void)
{
    uintptr_t rows;
    uint32_t count;
    if (g_fired[HF_EVENT_NETWORK_READY] || FieldTypes(&rows, &count)) return;
    Note("network configuration ready (%u field types)", count);
    RegisterNetworkTypes();
    NetApplyAll(); /* the mods' networkFieldTypes (nettypes.c) */
    WidenStratagemField(); /* stratagems.c: before any session, as every peer with these mods does */
    Fire(HF_EVENT_NETWORK_READY);
}

/* The entity data's region now: the one known while it still holds the map header, else found again. */
static uintptr_t CurrentRegion(void)
{
    uintptr_t region = g_region;
    uint8_t header[28];
    if (region != 0 && (SafeRead(region, header, 28) || memcmp(header, g_mapHeader, 28) != 0)) region = 0;
    if (region == 0) region = FindEntityRegion();
    return region;
}

/* The entity data (re)loaded at `region`: HF_EVENT_ENTITIES_READY, the component stats edits refused first when their
 * load-time pass did not run. */
static void EntitiesReady(uintptr_t region)
{
    Note("entity data ready at 0x%llx%s", (unsigned long long)region, g_region ? " (reloaded)" : "");
    g_region = region;
    if (StatsHasComponents() && !g_statsComponentsReady)
    {
        for (int i = 0; i < g_statCount; i++) if (!strcmp(g_stats[i].kind, "component"))
            StatsRefuse(&g_stats[i], "entity load-time pass was unavailable");
        InterlockedExchange(&g_statsComponentsReady, 1);
    }
    Fire(HF_EVENT_ENTITIES_READY);
}

/* The entity data's region, each second (each pass while there is none). */
static void WatchRegion(ULONGLONG elapsed)
{
    static ULONGLONG lastRegionCheck;
    if (g_regionSize == 0 || (g_region != 0 && elapsed - lastRegionCheck <= 1000)) return;
    lastRegionCheck = elapsed;
    uintptr_t region = CurrentRegion();
    /* Mods' weapons first: they are added right after the game's loader, and ENTITIES_READY promises them. */
    static ULONGLONG waitStarted;
    if (region != 0 && region != g_region && (RegistryPending() || StatsComponentsPending()))
    {
        if (waitStarted == 0) waitStarted = elapsed;
        if (elapsed - waitStarted < 20000) region = g_region;
        else Note("registry: the weapons were not added 20 s after the entity data loaded");
    }
    if (region != 0 && region != g_region) EntitiesReady(region);
}

/* The edits, row copies and references waiting for the entity data or a table. */
static void WatchWaiting(void)
{
    if (g_fired[HF_EVENT_ENTITIES_READY] && g_stratagemState == 1 && !g_packagesInferred) InferStratagemPackages();
    if (g_editsWaiting) ApplyWaitingEdits();
    if (g_rowCopiesWaiting) RowCopiesTick();
    if (StatsRefsWaiting()) StatsRefsTick();
}

/* The passes that follow the game while it runs. */
static void WatchRunning(void)
{
    if (g_behaviourState == 1) BehaviourWatch();
    if (g_fired[HF_EVENT_GAME_LOADED]) UnitCopiesTick(ApiModuleBase("game.dll", NULL));
    if (g_fired[HF_EVENT_GAME_LOADED]) FreezeWatch();
    if (g_fired[HF_EVENT_GAME_LOADED] && g_physicsPools == 0) PhysicsPools(ApiModuleBase("game.dll", NULL));
    if (g_fired[HF_EVENT_GAME_LOADED]) { StateMoves(ApiModuleBase("game.dll", NULL)); StateMovesWatch(ApiModuleBase("game.dll", NULL)); }
    if (g_difficultyState == 1) DifficultyWatch();
    FieldWatchTick(); /* B.4b: off once the watchpoints' log is full, even after the level notes stop */
    if (g_difficultyState == 1) DifficultyArtillery();
    if (g_difficultyState == 1 && g_game != 0 && g_tickState != 1) DifficultyDelta(g_game); /* else on the game thread (TickDetour) */
    if (g_difficultyCapPending) DifficultyCapTick(g_game); /* a live level 11 (live_content.c) */
    if (g_fired[HF_EVENT_NETWORK_READY] && g_difficultyState == 1) DifficultyNetwork();
    if (g_fired[HF_EVENT_NETWORK_READY]) NetShieldHealth();
    AuditPatchSites(); /* also while the level was refused: its earlier steps' patches are still live */
    if (g_fired[HF_EVENT_ENTITIES_READY]) StatsSnapshotReady(ApiModuleBase("game.dll", NULL));
}

#include "mod_status.c" /* SDK 16: set_status, and the session's end (WatchPause) */

static DWORD WINAPI Watch(void* parameter)
{
    ULONGLONG started = GetTickCount64();
    Note("watch thread %lu", GetCurrentThreadId()); /* the crash notes name their thread: is it this one? */
    for (;;)
    {
        WatchLoaded();
        WatchProjectiles();
        WatchStratagems();
        WatchDifficulty();
        WatchStats();
        WatchInstalls();
        WatchNetSwitch();
        WatchReaper();
        if (g_fired[HF_EVENT_ENTITIES_READY]) PassivesTick(ApiModuleBase("game.dll", NULL));
        BehaviourSeenTick(); /* co-op diagnostics (behaviours.c) */
        if (g_fired[HF_EVENT_ENTITIES_READY]) StatsPerksReady();
        WatchNetwork();
        ULONGLONG elapsed = GetTickCount64() - started;
        WatchRegion(elapsed);
        WatchWaiting();
        WatchRunning();
        WatchPause(elapsed < 180000 ? 5 : 250); /* ends early when the session runner stops the session */
    }
    return 0;
}

/* ---- plan and loading ------------------------------------------------------------------------------------------- */

static size_t ParseHex(const char* text, uint8_t* out, size_t capacity)
{
    size_t n = 0;
    while (text[0] && text[1] && n < capacity)
    {
        int high = Hex(text[0]), low = Hex(text[1]);
        if (high < 0 || low < 0) break;
        out[n++] = (uint8_t)(high << 4 | low);
        text += 2;
    }
    return n;
}

static int Split(char* line, char** fields, int capacity)
{
    int count = 0;
    char* context = NULL;
    for (char* field = strtok_s(line, "\t", &context); field != NULL && count < capacity; field = strtok_s(NULL, "\t", &context)) fields[count++] = field;
    return count;
}

static void Utf8ToWide(const char* text, wchar_t* out, int capacity)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, text, -1, out, capacity)) out[0] = 0;
}

/* Why the plan was refused: its line number and the line (logged once the log is open). */
static int g_planLine;
static char g_planBad[160];

/* The plan's text, NUL-terminated (the caller frees it); NULL when it is missing, empty, 16 MiB or more, or unreadable. */
static char* ReadPlanText(const wchar_t* path)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    DWORD size = GetFileSize(file, NULL), read = 0;
    char* text = size > 0 && size < (16u << 20) ? (char*)malloc(size + 1) : NULL;
    int ok = text != NULL && ReadFile(file, text, size, &read, NULL) && read == size;
    CloseHandle(file);
    if (!ok) { free(text); return NULL; }
    text[size] = 0;
    return text;
}

/* stats_schema: 64 hex digits. 1 when it is not (the plan is refused). */
static int PlanSchema(const char* hex)
{
    if (strlen(hex) != 64) return 1;
    for (int i = 0; i < 64; i++) if (Hex(hex[i]) < 0) return 1;
    memcpy(g_statsSchema, hex, 64);
    return 0;
}

/* The game's lines: its build, the logs folder, game.dll's pins and the network configuration. 0 when the line is
 * none of them. */
static int PlanGame(char** f, int n)
{
    if (n == 2 && strcmp(f[0], "build") == 0) { snprintf(g_build, sizeof g_build, "%s", f[1]); return 1; }
    if (n == 2 && strcmp(f[0], "logs") == 0) { Utf8ToWide(f[1], g_logs, MAX_PATH); return 1; }
    if (FnPlanLine(f, n) || GlPlanLine(f, n) || WarbondPlanLine(f, n) || PackagePlanLine(f, n) || PaidGuardPlanLine(f, n)) return 1;
    if (n == 2 && strcmp(f[0], "forge_credits_chance") == 0) { int p = atoi(f[1]); g_forgeCreditChance = p < 0 ? 0 : p > 100 ? 100 : p; return 1; }
    if (n >= 4 && strcmp(f[0], "game_pin") == 0)
    {
        snprintf(g_pinModule, sizeof g_pinModule, "%s", f[1]);
        g_pinRva = (uint32_t)strtoul(f[2], NULL, 16);
        for (int i = 3; i < n && g_pinCount < MAX_PINS; i++, g_pinCount++) g_pinLength[g_pinCount] = ParseHex(f[i], g_pins[g_pinCount], 32);
        return 1;
    }
    if (n == 3 && strcmp(f[0], "network_config") == 0)
    {
        snprintf(g_networkModule, sizeof g_networkModule, "%s", f[1]);
        g_networkRva = (uint32_t)strtoul(f[2], NULL, 16);
        return 1;
    }
    return 0;
}

/* The entity data's lines (its region, its components) and the mods. */
static void PlanData(char** f, int n)
{
    if (n == 3 && strcmp(f[0], "entity_region") == 0)
    {
        g_regionSize = strtoull(f[1], NULL, 10);
        if (ParseHex(f[2], g_mapHeader, 28) != 28) g_regionSize = 0;
    }
    else if (n == 9 && strcmp(f[0], "component") == 0 && g_componentCount < MAX_COMPONENTS)
    {
        Component* c = &g_components[g_componentCount];
        snprintf(c->name, sizeof c->name, "%s", f[1]);
        c->offset = strtoull(f[2], NULL, 10);
        c->index = (uint32_t)strtoul(f[4], NULL, 10);
        c->indices = (uint32_t)strtoul(f[5], NULL, 10);
        c->records = (uint32_t)strtoul(f[6], NULL, 10);
        c->recordOffset = (uint32_t)strtoul(f[7], NULL, 10);
        c->stride = (uint32_t)strtoul(f[8], NULL, 10);
        if (ParseHex(f[3], c->header, 28) == 28 && c->offset >= 4) g_componentCount++;
    }
    else if ((n == 4 || (n == 5 && !strcmp(f[4], "live"))) && strcmp(f[0], "mod") == 0 && g_modCount < MAX_MODS)
    {
        HfMod* mod = &g_mods[g_modCount];
        mod->order = g_modCount++;
        snprintf(mod->id, sizeof mod->id, "%s", f[1]);
        snprintf(mod->folder, sizeof mod->folder, "%s", f[2]);
        Utf8ToWide(f[3], mod->dll, MAX_PATH);
        mod->live = n == 5; /* SDK 16: it may be taken out while the game runs */
        mod->version[0] = 0;
    }
    else if (n == 3 && strcmp(f[0], "mod_version") == 0) PlanModVersion(f[1], f[2]);
}

/* One line of the plan. 1 when it refuses the plan. */
static int PlanLine(char* line)
{
    char* f[16];
    int n = Split(line, f, 16);
    if (n > 0 && !strcmp(f[0], "stat")) return StatsParse(f, n) != 0;
    if (n > 0 && !strcmp(f[0], "nettype")) return NetParse(f, n) != 0;
    /* an observation only feeds the editors' values: one that cannot be read is skipped, not the session's mods */
    if (n > 0 && !strcmp(f[0], "observe")) { if (StatsParseProbe(f, n)) g_statsProbesSkipped++; return 0; }
    if (n == 2 && !strcmp(f[0], "stats_schema")) return PlanSchema(f[1]);
    if (!PlanGame(f, n)) PlanData(f, n);
    return 0;
}

static int ReadPlan(const wchar_t* path)
{
    char* text = ReadPlanText(path);
    if (text == NULL) return 1;
    char* context = NULL;
    for (char* line = strtok_s(text, "\r\n", &context); line != NULL; line = strtok_s(NULL, "\r\n", &context))
    {
        g_planLine++;
        snprintf(g_planBad, sizeof g_planBad, "%s", line);
        if (PlanLine(line)) { free(text); return 1; }
    }
    free(text);
    /* game.dll is decoded once the routing site reads as the original or the session's routing patch: the reviewed pin
     * of the build, unless the plan names one. */
    if (g_pinCount == 0 && strcmp(g_build, "25480438") == 0)
    {
        static const char* const kPins[] = {"7575488b15fafc06024881c2e4030000", "6690488d153a1084000f1f8000000000"};
        snprintf(g_pinModule, sizeof g_pinModule, "%s", "game.dll");
        g_pinRva = 0x12b663d;
        g_decodeTop = 1;
        for (int i = 0; i < 2; i++, g_pinCount++) g_pinLength[g_pinCount] = ParseHex(kPins[i], g_pins[g_pinCount], 32);
    }
    return 0;
}

#include "live.c"
#include "channel.c" /* after live.c: its queued lines and the session's role */
#include "netapply.c" /* after live.c: the co-op role */
#include "lua_bridge.c"
#include "live_mods.c" /* after lua_bridge.c: it adds mods under the bridge's lock; after netapply.c: live weapons extend its switch */
#include "world_calls.c" /* SDK 22: after channel.c (its live pipe lines), actions.c and event_polls.c (their reads) */
#include "netreap.c"
#include "coop_diag.c" /* after live.c: the co-op role */

#include "mod_identity.c" /* the version, SHA-256 and load error of each code mod */

typedef int (*InitFunction)(const HfApi* api, HfMod* mod);

/* A mod's DLL that LoadLibrary refused: Windows' error, and when code integrity refused it (4551, 577 and the reputation
   codes: Smart App Control does so to an unsigned DLL, SmartAppControl.cs), that too. */
static void NoteLoadFailure(const HfMod* mod, DWORD loadError)
{
    int blocked = loadError == 4551 || loadError == 577 || (loadError >= 4556 && loadError <= 4559) || (loadError >= 4580 && loadError <= 4582);
    if (blocked)
    {
        Note("%s: not loaded (the DLL could not be loaded: Windows error %lu, an Application Control policy such as Smart App "
            "Control blocked it)", mod->id, (unsigned long)loadError);
        return;
    }
    char error[288]; /* "error 126: The specified module could not be found." (mod_identity.c) */
    LoadError(loadError, error, sizeof error);
    Note("%s: not loaded (the DLL could not be loaded: Windows %s)", mod->id, error);
}

/* The SDK's table of functions, handed to every mod. */
static void ApiInit(void)
{
    g_api = (HfApi){HF_MOD_SDK_VERSION, sizeof(HfApi), ApiLog, ApiBuildId, ApiModId, ApiModFolder, ApiOn, ApiModuleBase, ApiFindPattern,
        SafeRead, ApiModWrite, ApiModWriteU32If, ApiHook, ApiNetworkFieldType, ApiSetNetworkFieldBits, ApiComponentRecord, ApiAddWeapon, ApiWeaponEntity, ApiAddProjectile, ApiProjectileRow, ApiAddDamage, ApiDamageRow, ApiResourceHash,
        ApiAddStratagem, ApiStratagemRow, ApiAddEntity, ApiAddBehaviour, ApiAddDifficulty, ApiDifficultyRow,
        ApiRegisterEntity, ApiCopyField, ApiSetField, ApiSetTag, ApiMount, ApiRecord, ApiFind, ApiEditEntity, ApiSetLive, ApiGetLive, ApiSetPassives, ApiGetPassives,
        ApiOnGameThread, ApiLoadPackage, ApiLastLog, ApiLogsFolder, ApiGetStat, ApiSession, ApiSubscribe, ApiGameState, ApiContent, ApiAddAbility, ApiAddStratagemCategory, ApiSetStat, ApiCopyRow, ApiMods,
        ApiHeal, ApiHealLimb, ApiInjure, ActLimbState, ApiApplyStatus, ApiAddVelocity, ApiResupply, ApiSpawnExplosion, ApiSpawnProjectile,
        ApiCreditToPlayer, ApiFreezeTimer, ApiSpawnPelican, ApiModifyShots, ApiHoming, ApiStopShots, ApiNotice, ApiHookEx, ApiCodeMatches, ApiReadCode, ApiSyncState, ApiSyncMod, ApiSyncAnswer, ApiStatsSource,
        ApiBrowseState, ApiBrowseLobby, ApiBrowseAsk, ApiFunction, ApiHookFunction, ApiGlobal, ApiSetStatus,
        ApiIsAuthority, ApiEntityOfNetwork, ApiSend, ApiShareSet, ApiShareGet, ApiShareRow,
        ApiLoadPhase, ApiUnhook, ApiAddExplosion, ApiExplosionRow, ApiAddBeam, ApiBeamRow, ApiAddArc, ApiArcRow, ApiAddAttachment, ApiAddEnemy, ApiAddEnemySwap, ApiAddEnemySquad, ApiRpcListen, ApiRpcSend,
        ApiAddScreen, ApiScreenShow, ApiGenerationCapacity, ApiAddPattern, ApiUiOpen, ApiUiSet, ApiUiOn, ApiUiClose, ApiAddBooster, ApiBoosterActive, ApiPlayEffect, ApiStopEffect, ApiFindEntities, ApiArmoryWeapon, ApiAddText, ApiSetText, ApiAddMenuTab, ApiPlaceStratagem, ApiSetStratagemIcon, ApiItemPick, ApiSetItemPick, LF_API, PF_API};
}

/* One mod of the plan set up: its log opened, then a code mod's DLL loaded and its hellforge_mod_init called. */
static void SetupMod(HfMod* mod)
{
    mod->api = &g_api;
    wchar_t logName[128];
    swprintf(logName, 128, L"mod-%hs.log", mod->id);
    mod->log = OpenLog(logName);
    if (!wcscmp(mod->dll, L"-")) { mod->loaded = 1; Note("%s: data-only stats mod loaded", mod->id); return; }
    NoteModIdentity(mod);
    mod->module = LoadLibraryExW(mod->dll, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    DWORD loadError = mod->module == NULL ? GetLastError() : 0;
    ModImage(mod); /* live_code.c: its image, and its unload export */
    InitFunction init = mod->module != NULL ? (InitFunction)(void*)GetProcAddress(mod->module, "hellforge_mod_init") : NULL;
    /* Mods built before the rename (HD2 Beyond The Stars) export bts_mod_init; the API is the same. */
    if (init == NULL && mod->module != NULL) init = (InitFunction)(void*)GetProcAddress(mod->module, "bts_mod_init");
    if (init == NULL)
    {
        if (mod->module == NULL) NoteLoadFailure(mod, loadError);
        else Note("%s: not loaded (it exports no hellforge_mod_init)", mod->id);
        if (mod->module != NULL) FreeLibrary(mod->module);
        return;
    }
    Note("%s: initializing", mod->id);
    mod->loaded = 1;
    g_callingMod = mod;
    int result = init(&g_api, mod);
    g_callingMod = NULL;
    if (result != 0)
    {
        mod->loaded = 0;
        Note("%s: declined to load (hellforge_mod_init returned %d)", mod->id, result);
        return;
    }
    Note("%s: loaded", mod->id);
}

__declspec(dllexport) int hellforge_loader_start(const wchar_t* plan)
{
    if (plan == NULL || ReadPlan(plan))
    {
        if (g_logs[0])
        {
            g_log = OpenLog(L"modloader.log");
            Note("HellForge mod loader: the session plan was refused at line %d (%s); no mods load", g_planLine, g_planBad);
        }
        return 1;
    }
    g_log = OpenLog(L"modloader.log");
    if (g_statsProbesSkipped) Note("stats: %d observation(s) in the plan could not be read and are not shown", g_statsProbesSkipped);
    Note("HellForge mod loader, SDK %d, game build %s: %d code mod(s)", HF_MOD_SDK_VERSION, g_build, g_modCount);
    FnStart(); /* functions.c: the session's functions by name, before any mod asks (after the log opens) */
    GlStart(); /* globals.c: and its globals */
    ApiInit();
    int setupOrder[MAX_MODS];
    SetupOrder(setupOrder);
    if (g_modCount > 1) Note("code mods are set up in the order of their ids (the same on every machine); their edits apply in load order");
    g_modsSettingUp = 1;
    for (int k = 0; k < g_modCount; k++) SetupMod(&g_mods[setupOrder[k]]);
    g_modsSettingUp = 0;
    StatsResolveAll(); /* stats.c: the plan's names of mods' content, now that the mods added it */
    FinishSetupEdits(); /* fields.c: the edits queued while the mods set up, reported and applied in load order */
    CoopDiagStart(); /* coop_diag.c: before the event sources install (they hook the kinds someone listens to) */
    OpenSessionEnd(); /* mod_status.c: the session runner's stop, which the watch thread waits on */
    HANDLE thread = CreateThread(NULL, 0, Watch, NULL, 0, NULL);
    if (thread != NULL) CloseHandle(thread);
    HANDLE live = g_logs[0] ? CreateThread(NULL, 0, LiveWatch, NULL, 0, NULL) : NULL; /* the launcher's live editor */
    if (live != NULL) CloseHandle(live);
    return 0;
}
