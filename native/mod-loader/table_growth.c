/* Growing the game's entity component tables (a design by CowboyBingus:
 * https://github.com/SkyeShade/HellForge/pull/79#issuecomment-6424684734). A component table is an index of S rows
 * {u64 entity, u32 record, u32 0}, probed from entity mod S to the first empty row, then its records; S is compiled into
 * every lookup of it (a probe bound, a wrap, a modulus by multiply or mask, the records' place after the index, the
 * default record's address). When the entity data loads and a table has too few free rows for the entities mods add,
 * HellForge builds it again at a larger S', rewrites each of those constants at every site (each checked against the
 * reviewed bytes first, with the game's other threads paused) and points the game at the new table. A table grows only
 * when every one of its sites is known (table_growth_sites.h, generated from the scan in research\table-growth);
 * otherwise its entities are refused, as before. This file: the arithmetic, the checked patch, the rebuild, the choice of
 * S' and the tables grown (RegisterWeapons grows them before it adds the weapons). Included by hellforge_modloader.c
 * between registry.c and registry_load.c. */

/* How a constant's new value follows from the new slot count (table_growth_sites.h GrowthConstant.formula). */
enum
{
    GROW_S = 1,              /* the probe bound */
    GROW_S_MINUS_1,          /* the wrap compare */
    GROW_MASK,               /* S - 1 as an and-mask (S a power of two) */
    GROW_INDEX_SCALED,       /* 16 * S / m: where the records start, as the code scales it (m 1: bytes; the stride: records;
                             * the scale of a lea chain), m the constant's divisor */
    GROW_DEFAULT_OFFSET,     /* 16 * S + (R - 1) * stride: the default record (the last vanilla one) */
    GROW_RECORDS,            /* a record count, unchanged */
    GROW_MAGIC,              /* the u64 magic of x / S (mul-high, then shift): Magic64 */
    GROW_SHIFT,              /* its shift */
    GROW_MAGIC65,            /* the 65-bit form's magic of x / S: Magic65 */
    GROW_SHIFT65,            /* its final shift */
    GROW_RECORD_FIELD,       /* 16 * S + k: where a field k bytes into record 0 is (k the constant's divisor) */
    GROW_IMUL8,              /* a product the compiler made of a lea and a shift (`lea eax,[rdx+rdx*4]; shl eax,2`), 5 or 6
                              * bytes rewritten as a whole: imul eax,edx,S (S below 128) and nops */
};

/* The u64 magic number of division by d: x / d == (x * m) >> (64 + shift) for every 64-bit x, with m below 2^64 and the
 * smallest shift that allows it (Granlund-Montgomery: m = ceil(2^(64+s) / d) works when m * d - 2^(64+s) <= 2^s). 0 when
 * d needs a 65-bit magic (the compiler's other form) or is 0. */
static int Magic64(uint64_t d, uint64_t* magic, uint32_t* shift)
{
    if (d < 2) return 0;
    for (uint32_t s = 0; s < 64; s++)
    {
        unsigned __int128 power = (unsigned __int128)1 << (64 + s);
        unsigned __int128 m = (power + d - 1) / d;
        if (m >> 64) return 0; /* past 64 bits for this s, and for every larger one */
        if (m * d - power <= ((unsigned __int128)1 << s)) { *magic = (uint64_t)m; *shift = s; return 1; }
    }
    return 0;
}

/* The compiler's other form, for a divisor whose magic needs 65 bits: hi = (x * m) >> 64, then
 * ((x - hi) >> 1) + hi, shifted right by `shift` (game.dll+0x4FC706..0x4FC71F for table 107, 712 slots: m 0x702E05C0B81702E1,
 * shift 9). With l = ceil(log2 d): m = ceil(2^(64+l) / d) - 2^64 and shift = l - 1. It divides exactly for every d from 2,
 * so a table on this form can take any slot count. */
static int Magic65(uint64_t d, uint64_t* magic, uint32_t* shift)
{
    if (d < 2) return 0;
    uint32_t l = 0;
    while (l < 64 && ((uint64_t)1 << l) < d) l++;
    unsigned __int128 power = (unsigned __int128)1 << (64 + l);
    unsigned __int128 m = (power + d - 1) / d;
    *magic = (uint64_t)(m - ((unsigned __int128)1 << 64));
    *shift = l - 1;
    return 1;
}

/* The value a constant takes for a table of `slots` slots; 0 when the formula has none (stated by *ok). */
static uint64_t GrowthValue(uint8_t formula, uint32_t slots, uint32_t stride, uint32_t records, uint32_t divisor, int* ok)
{
    uint64_t magic = 0;
    uint32_t shift = 0;
    *ok = 1;
    switch (formula)
    {
    case GROW_S: return slots;
    case GROW_S_MINUS_1: return slots - 1u;
    case GROW_MASK: *ok = slots != 0 && (slots & (slots - 1)) == 0; return slots - 1u;
    case GROW_INDEX_SCALED: *ok = divisor != 0 && 16ull * slots % divisor == 0; return divisor != 0 ? 16ull * slots / divisor : 0;
    case GROW_DEFAULT_OFFSET: *ok = records != 0; return 16ull * slots + (uint64_t)(records - 1u) * stride;
    case GROW_RECORDS: return records;
    case GROW_MAGIC: *ok = Magic64(slots, &magic, &shift); return magic;
    case GROW_SHIFT: *ok = Magic64(slots, &magic, &shift); return shift;
    case GROW_MAGIC65: *ok = Magic65(slots, &magic, &shift); return magic;
    case GROW_SHIFT65: *ok = Magic65(slots, &magic, &shift); return shift;
    case GROW_RECORD_FIELD: return 16ull * slots + divisor;
    case GROW_IMUL8: *ok = slots <= 0x7F; return 0x9090909000C26Bull | (uint64_t)slots << 16;
    default: *ok = 0; return 0;
    }
}

/* Whether `value` fits an immediate of `size` bytes as the instruction reads it: imm8 and imm32 are sign-extended into
 * 64-bit operations (and compares), so a u32 compare against an imm8 reaches 127 and an imm32 0x7FFFFFFF; imm64 holds
 * anything, and so does a window of 5 or 6 bytes rewritten whole (GROW_IMUL8). */
static int ImmediateFits(uint64_t value, uint8_t size)
{
    return size == 8 || size == 5 || size == 6 || (size == 4 && value <= 0x7FFFFFFFull) || (size == 1 && value <= 0x7Full);
}

/* One rewrite: the instruction at `at` (its reviewed `length` bytes in `original`), its immediate at `immOffset`, of
 * `immSize` bytes, to become `value`. */
typedef struct GrowthPatch
{
    uintptr_t at;
    uint8_t length, immOffset, immSize;
    uint8_t original[15];
    uint64_t value;
} GrowthPatch;

/* Pauses every thread of this process but this one (up to `capacity`, their handles into `paused`); how many. */
static int PauseOtherThreads(HANDLE* paused, int capacity)
{
    int count = 0;
    DWORD self = GetCurrentThreadId(), process = GetCurrentProcessId();
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return -1;
    THREADENTRY32 entry = {sizeof entry};
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry))
    {
        if (entry.th32OwnerProcessID != process || entry.th32ThreadID == self) continue;
        if (count == capacity) { count = -1 - count; break; } /* too many to hold: undone by the caller */
        HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, entry.th32ThreadID);
        if (thread == NULL) continue; /* gone since the snapshot */
        if (SuspendThread(thread) == (DWORD)-1) { CloseHandle(thread); continue; }
        paused[count++] = thread;
    }
    CloseHandle(snapshot);
    return count;
}

static void ResumeThreads(HANDLE* paused, int count)
{
    for (int i = 0; i < count; i++) { ResumeThread(paused[i]); CloseHandle(paused[i]); }
}

/* Whether a paused thread stands inside one of the instructions (it would resume on half an old instruction). */
static int ThreadInside(HANDLE thread, const GrowthPatch* patches, int count)
{
    CONTEXT context = {0};
    context.ContextFlags = CONTEXT_CONTROL;
    if (!GetThreadContext(thread, &context)) return 1; /* unknown: as inside */
    for (int i = 0; i < count; i++)
        if (context.Rip > patches[i].at && context.Rip < patches[i].at + patches[i].length) return 1;
    return 0;
}

#define GROWTH_MAX_THREADS 512
#define GROWTH_MAX_CONSTANTS 32 /* the most any table has (scripts/ExportTableGrowth.py) */

/* A write while the other threads are paused: system calls and a copy only. A paused thread may hold any user lock (the
 * heap's, HellForge's rewrite list), so nothing here may take one; ApplyGrowthPatches records the rewrites (NoteRewrite)
 * once they run again. */
static int PausedWrite(uintptr_t address, const void* data, size_t size)
{
    DWORD previous;
    if (!VirtualProtect((void*)address, size, PAGE_EXECUTE_READWRITE, &previous)) return 1;
    for (size_t i = 0; i < size; i++) ((volatile uint8_t*)address)[i] = ((const uint8_t*)data)[i];
    VirtualProtect((void*)address, size, previous, &previous);
    FlushInstructionCache(GetCurrentProcess(), (void*)address, size);
    return 0;
}

/* Whether every instruction holds its reviewed bytes and every value fits its immediate. */
static int GrowthPatchesReviewed(const GrowthPatch* patches, int count)
{
    for (int i = 0; i < count; i++)
    {
        uint8_t now[15];
        const GrowthPatch* p = &patches[i];
        if (p->length == 0 || p->length > 15 || p->immOffset + p->immSize > p->length || !ImmediateFits(p->value, p->immSize) ||
            SafeRead(p->at, now, p->length) || memcmp(now, p->original, p->length) != 0)
            return 0;
    }
    return 1;
}

/* A table pointer to change with the rewrites: the entity state's slot and the new table. */
typedef struct GrowthPointer { uintptr_t slot; const uint8_t* table; } GrowthPointer;

/* The rewrites and the pointers, the other threads paused: all, or (undone) none; 1 when all were written. */
static int WriteGrowthPaused(const GrowthPatch* patches, int count, const GrowthPointer* pointers, int pointerCount)
{
    int written = 0;
    while (written < count && !PausedWrite(patches[written].at + patches[written].immOffset, &patches[written].value, patches[written].immSize))
        written++;
    if (written < count) /* back to the reviewed bytes, before anything runs them half rewritten */
    {
        for (int i = 0; i < written; i++) PausedWrite(patches[i].at, patches[i].original, patches[i].length);
        return 0;
    }
    for (int i = 0; i < pointerCount; i++)
        *(const uint8_t* volatile*)pointers[i].slot = pointers[i].table; /* the entity state's table pointer: plain data, as the game writes it */
    return 1;
}

/* Every rewrite, or none: each instruction must hold its reviewed bytes and each value fit its immediate (1, nothing
 * written, otherwise). Done with the other threads paused, none of them inside a rewritten instruction (2 when one is:
 * try again later), and in the same pause each table pointer changes: no game thread sees the new constants with the old
 * table or the old ones with the new. One pause for every table: each of its own stopped the game about 150 ms. 0 when
 * written. */
static int ApplyGrowthPatches(const GrowthPatch* patches, int count, const GrowthPointer* pointers, int pointerCount)
{
    if (!GrowthPatchesReviewed(patches, count)) return 1;
    static HANDLE paused[GROWTH_MAX_THREADS];
    int held = PauseOtherThreads(paused, GROWTH_MAX_THREADS);
    if (held < 0) { ResumeThreads(paused, held == -1 ? 0 : -1 - held); return 1; }
    for (int t = 0; t < held; t++)
        if (ThreadInside(paused[t], patches, count)) { ResumeThreads(paused, held); return 2; }
    int done = WriteGrowthPaused(patches, count, pointers, pointerCount);
    ResumeThreads(paused, held);
    if (!done) return 1;
    for (int i = 0; i < count; i++) NoteRewrite(patches[i].at + patches[i].immOffset, patches[i].immSize);
    return 0;
}

/* A table built again at `slots` slots from `table` (its index pointer; `oldSlots` rows, then `tailBytes` of records and
 * whatever follows them), with `spareBytes` more room after: the 32-byte header, every row placed again with its record
 * number kept, the tail as it was, the header's size of what follows. NULL (nothing allocated) when a row has nowhere to
 * go. Returns the new index. */
static uint8_t* RebuildTable(const uint8_t* table, uint32_t oldSlots, uint32_t slots, size_t tailBytes, size_t spareBytes)
{
    size_t indexBytes = (size_t)slots * 16, recordBytes = tailBytes + spareBytes;
    uint8_t* block = (uint8_t*)VirtualAlloc(NULL, 32 + indexBytes + recordBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (block == NULL) return NULL;
    uint8_t* index = block + 32;
    memcpy(block, table - 32, 32);
    uint32_t size = (uint32_t)(indexBytes + recordBytes);
    memcpy(block + 32 - 12, &size, 4);
    for (uint32_t i = 0; i < oldSlots; i++)
    {
        uint64_t key;
        memcpy(&key, table + (size_t)i * 16, 8);
        if (key == 0) continue;
        uint8_t* row = FreeRow(index, slots, 16, key);
        if (row == NULL) { VirtualFree(block, 0, MEM_RELEASE); return NULL; }
        memcpy(row, table + (size_t)i * 16, 16);
    }
    memcpy(index + indexBytes, table + (size_t)oldSlots * 16, tailBytes);
    return index;
}

/* What a table's sites allow for its slot count (table_growth_sites.h GrowthTable). */
typedef struct GrowthRules
{
    uint32_t maxSlots;   /* the largest every immediate holds */
    uint32_t multipleOf; /* 16 * S / stride must be whole (1: any) */
    uint8_t pow2;        /* a mask modulus: a power of two */
    uint8_t magic64;     /* a u64 magic modulus: S must have one (Magic64) */
} GrowthRules;

/* Whether the rules allow a table of s slots. */
static int GrowthSlotsAllowed(uint64_t s, const GrowthRules* rules)
{
    uint64_t magic;
    uint32_t shift;
    return !(rules->pow2 && (s & (s - 1)) != 0) && !(rules->multipleOf > 1 && s % rules->multipleOf != 0) &&
        !(rules->magic64 && !Magic64(s, &magic, &shift));
}

/* The slot count for `rows` rows: at least twice as many, the smallest the rules allow; past their maximum, the largest
 * they allow, which holds fewer rows than asked (a table left at its vanilla size would hold fewer still, and adding
 * weapons would lower what fits). 0 when none does. */
static uint32_t GrowthSlots(uint32_t rows, const GrowthRules* rules)
{
    uint64_t want = 2ull * rows;
    if (want < 2) want = 2;
    for (uint64_t s = want; s <= rules->maxSlots; s++) if (GrowthSlotsAllowed(s, rules)) return (uint32_t)s;
    for (uint64_t s = rules->maxSlots < want ? rules->maxSlots : want; s >= 2; s--) if (GrowthSlotsAllowed(s, rules)) return (uint32_t)s;
    return 0;
}

/* A constant that encodes a table's slot count (table_growth_sites.h): its instruction's address and reviewed bytes,
 * where its immediate is, and how its new value follows (GrowthValue; divisor for GROW_INDEX_SCALED). */
typedef struct GrowthConstant
{
    uint32_t rva;
    uint8_t length, immOffset, immSize, formula;
    uint32_t divisor;
    uint8_t bytes[15];
} GrowthConstant;

#define GROWTH_NEEDS_ARMORY 1u    /* its armory builder holds its size too: only while HellForge's replaces it */
#define GROWTH_PROTECTED_MATCH 2u /* its slot offset appears as data in helldivers2.exe's protected code, not analysed */

/* A table HellForge may grow (table_growth_sites.h): its vanilla shape, its rules, its constants. */
typedef struct GrowthTable
{
    uint16_t component;
    uint8_t flags;
    uint32_t slots, records, stride;
    GrowthRules rules;
    uint16_t first, count; /* its constants in kGrowthConstants */
} GrowthTable;

#include "table_growth_sites.h"

/* A table's rewrites from `from` slots (the size its code holds now: the reviewed bytes at its vanilla size, those with
 * the immediate at `from` once grown) to `slots` (into `patches`, its count of them), at game.dll's base `game`; -1 when a
 * formula has no value for either size. */
static int GrowthPatchesFor(const GrowthTable* t, uint32_t from, uint32_t slots, uintptr_t game, GrowthPatch* patches)
{
    for (int i = 0; i < t->count; i++)
    {
        const GrowthConstant* c = &kGrowthConstants[t->first + i];
        int ok, wasOk;
        uint64_t value = GrowthValue(c->formula, slots, t->stride, t->records, c->divisor, &ok);
        uint64_t was = GrowthValue(c->formula, from, t->stride, t->records, c->divisor, &wasOk);
        if (!ok || !wasOk) return -1;
        patches[i] = (GrowthPatch){game + c->rva, c->length, c->immOffset, c->immSize, {0}, value};
        memcpy(patches[i].original, c->bytes, c->length);
        if (from != t->slots) memcpy(patches[i].original + c->immOffset, &was, c->immSize);
    }
    return t->count;
}

/* The tables grown this session: the slot count each one's code holds now, the table HellForge built for it, and the
 * size its vanilla table's header gives (a table the entity loader makes again has it). */
typedef struct GrownTable
{
    uint32_t component, slots, vanillaBytes;
    const uint8_t* index;
} GrownTable;
static GrownTable g_grown[sizeof kGrowthTables / sizeof kGrowthTables[0]];
static int g_grownCount;

/* The slot count table c's code holds once grown (SlotsOf asks first), or 0. */
static uint32_t GrownSlots(uint32_t component)
{
    for (int i = 0; i < g_grownCount; i++) if (g_grown[i].component == component) return g_grown[i].slots;
    return 0;
}

static const GrowthTable* GrowthTableOf(uint32_t component)
{
    for (size_t i = 0; i < sizeof kGrowthTables / sizeof kGrowthTables[0]; i++)
        if (kGrowthTables[i].component == component) return &kGrowthTables[i];
    return NULL;
}

/* The rows of an index in use. */
static uint32_t UsedRows(const uint8_t* index, uint32_t slots)
{
    uint32_t used = 0;
    for (uint32_t i = 0; i < slots; i++)
    {
        uint64_t key;
        memcpy(&key, index + (size_t)i * 16, 8);
        used += key != 0;
    }
    return used;
}

/* Whether a table with `used` of `slots` rows taken is to grow for `more`: past three quarters full, where a probe for an
 * entity it lacks walks ever longer (the vanilla tables are about half full). */
static int GrowthWanted(uint32_t used, uint32_t more, uint32_t slots)
{
    return more != 0 && (uint64_t)(used + more) * 4 > (uint64_t)slots * 3;
}

/* The profile's view of a grown table (hellforge_modloader.c Component: stats, Lua and own records read it): its slot
 * count, where its records start, and the size in its header. */
static void GrowComponentProfile(uint32_t component, uint32_t from, uint32_t slots, uint32_t size)
{
    for (int i = 0; i < g_componentCount; i++)
    {
        Component* p = &g_components[i];
        if (p->index != component || p->indices != from) continue;
        if (p->loadedSlots == 0) { p->loadedSlots = from; memcpy(&p->loadedSize, p->header + 16, 4); } /* LoadedComponentNamed */
        p->indices = slots;
        if (p->recordOffset == from * 16u) p->recordOffset = slots * 16u;
        memcpy(p->header + 16, &size, 4); /* the header's size: table - 12 */
    }
}

/* The component as the loaded entity data (g_region) has it, for code that reads the table there: a table HellForge grew
 * is another one, and the data keeps its vanilla layout. 1, or 0 without the component. */
static int LoadedComponentNamed(const char* name, Component* out)
{
    const Component* c = LastComponentNamed(name);
    if (c == NULL) return 0;
    *out = *c;
    if (c->loadedSlots == 0) return 1;
    if (c->recordOffset == c->indices * 16u) out->recordOffset = c->loadedSlots * 16u;
    out->indices = c->loadedSlots;
    memcpy(out->header + 16, &c->loadedSize, 4);
    return 1;
}

/* The rewrites applied, tried again while a game thread stands inside one of the instructions. */
static int ApplyGrowthRetrying(const GrowthPatch* patches, int count, const GrowthPointer* pointers, int pointerCount)
{
    int result = 2;
    for (int attempt = 0; attempt < 100 && result == 2; attempt++)
    {
        result = ApplyGrowthPatches(patches, count, pointers, pointerCount);
        if (result == 2) Sleep(1);
    }
    return result;
}

/* The checks before growing table c: it is one the scan covered, its armory builder replaced when it needs that, the
 * table in place and read. Its row and its size for `rows` rows (0 and logged when it cannot grow). */
static const GrowthTable* GrowthReady(uint8_t* state, uint32_t c, uint32_t rows, uint8_t** table, uint32_t* slots)
{
    const GrowthTable* t = GrowthTableOf(c);
    if (t == NULL) return NULL;
    if ((t->flags & GROWTH_NEEDS_ARMORY) && !g_armoryReplaced)
    {
        Note("growth: component %u's armory builder is the game's; not grown", c);
        return NULL;
    }
    *table = StatePointer(state, REG_TABLES + 8 * c);
    *slots = GrowthSlots(rows, &t->rules);
    if (*table == NULL || *slots <= SlotsOf(c))
    {
        Note("growth: component %u has no size for %u rows (largest %u); not grown", c, rows, t->rules.maxSlots);
        return NULL;
    }
    return t;
}

/* A table grown from `from` slots (its header's size `bytes`) to `slots`, at `index`: kept for SlotsOf and RegrowLoaded,
 * and the profile told. */
static void NoteGrown(const GrowthTable* t, uint32_t from, uint32_t slots, uint32_t bytes, const uint8_t* index)
{
    GrownTable* g = NULL;
    for (int i = 0; i < g_grownCount; i++) if (g_grown[i].component == t->component) g = &g_grown[i];
    if (g == NULL) { g = &g_grown[g_grownCount++]; *g = (GrownTable){t->component, 0, bytes, NULL}; }
    g->slots = slots;
    g->index = index;
    GrowComponentProfile(t->component, from, slots, bytes - from * 16u + slots * 16u);
}

/* A table to grow, and for how many rows. */
typedef struct GrowthWish { uint32_t component, rows; } GrowthWish;
#define GROWTH_TABLES (sizeof kGrowthTables / sizeof kGrowthTables[0])

/* One table's part of a batch: built, its rewrites at patches[first]. */
typedef struct GrowthBuilt { const GrowthTable* table; uint32_t from, slots, bytes; uint8_t* grown; } GrowthBuilt;

/* Table c built again at the size its rules allow, its rewrites added to `patches` (*count of them) and proven against the
 * code. 1 when it is ready; else 0, logged, nothing kept. */
static int GrowthBuild(uint8_t* state, GrowthWish wish, GrowthBuilt* built, GrowthPatch* patches, int* count)
{
    uint8_t* table;
    uint32_t c = wish.component, slots, bytes, from = SlotsOf(c);
    const GrowthTable* t = GrowthReady(state, c, wish.rows, &table, &slots);
    if (t == NULL) return 0;
    if (SafeRead((uintptr_t)table - 12, &bytes, 4) || bytes < from * 16u) { Note("growth: component %u's table is not readable", c); return 0; }
    uint8_t* grown = t->count <= GROWTH_MAX_CONSTANTS ? RebuildTable(table, from, slots, bytes - from * 16u, 0) : NULL;
    if (grown == NULL || GrowthPatchesFor(t, from, slots, g_game, patches + *count) != t->count)
    {
        if (grown != NULL) VirtualFree(grown - 32, 0, MEM_RELEASE);
        Note("growth: component %u could not be built again at %u slots", c, slots);
        return 0;
    }
    if (!GrowthPatchesReviewed(patches + *count, t->count))
    {
        VirtualFree(grown - 32, 0, MEM_RELEASE);
        Note("growth: component %u's code is not the reviewed build's; not grown", c);
        return 0;
    }
    *built = (GrowthBuilt){t, from, slots, bytes, grown};
    *count += t->count;
    return 1;
}

/* Grows the wished tables together: each built again at the size its rules allow, and every constant encoding a size
 * rewritten and the game pointed at the new tables in one pause. A table that cannot be built is logged and left out; a pause
 * that cannot be had leaves every table as it was. How many grew. */
static int GrowTables(uint8_t* state, const GrowthWish* wishes, int wishCount)
{
    static GrowthPatch patches[GROWTH_TABLES * GROWTH_MAX_CONSTANTS];
    static GrowthBuilt built[GROWTH_TABLES];
    static GrowthPointer pointers[GROWTH_TABLES];
    int ready = 0, count = 0;
    for (int i = 0; i < wishCount && ready < (int)GROWTH_TABLES; i++)
        if (GrowthBuild(state, wishes[i], &built[ready], patches, &count))
        {
            pointers[ready] = (GrowthPointer){(uintptr_t)state + REG_TABLES + 8 * built[ready].table->component, built[ready].grown};
            ready++;
        }
    if (ready == 0) return 0;
    int result = ApplyGrowthRetrying(patches, count, pointers, ready);
    for (int i = 0; i < ready; i++)
    {
        const GrowthBuilt* b = &built[i];
        const GrowthTable* t = b->table;
        if (result != 0)
        {
            VirtualFree(b->grown - 32, 0, MEM_RELEASE);
            Note(result == 2 ? "growth: component %u: a game thread stayed inside the code; not grown" : "growth: component %u's code is not the reviewed build's; not grown", t->component);
            continue;
        }
        NoteGrown(t, b->from, b->slots, b->bytes, b->grown);
        Note("growth: component %u grown from %u to %u slots (%d constants rewritten)%s", t->component, b->from, b->slots, t->count,
            (t->flags & GROWTH_PROTECTED_MATCH) ? "; helldivers2.exe's protected code names this table, not analysed: if the "
            "game crashes after this, report it" : "");
    }
    return result == 0 ? ready : 0;
}

/* After the entity loader: a grown table it made again (its vanilla size, while the code holds the grown one) built again
 * at the grown size before the game reads it. */
static void RegrowLoaded(uint8_t* state)
{
    for (int i = 0; i < g_grownCount; i++)
    {
        GrownTable* g = &g_grown[i];
        const GrowthTable* t = GrowthTableOf(g->component);
        uint8_t* table = StatePointer(state, REG_TABLES + 8 * g->component);
        uint32_t bytes = 0;
        if (table == NULL || table == g->index || SafeRead((uintptr_t)table - 12, &bytes, 4) || bytes != g->vanillaBytes) continue;
        uint8_t* grown = RebuildTable(table, t->slots, g->slots, bytes - t->slots * 16u, 0);
        if (grown == NULL) { Note("growth: component %u loaded again and could not be grown; the game will misread it", g->component); continue; }
        SetStatePointer(state, REG_TABLES + 8 * g->component, grown);
        g->index = grown;
        Note("growth: component %u loaded again; built at %u slots", g->component, g->slots);
    }
}
