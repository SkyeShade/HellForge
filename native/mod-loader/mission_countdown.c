/* Individual F8 mission durations. Use the game's committed mission row and the same private HiveMind deltas as
 * D11. A new launch starts with a new list; there is no armed ticket to leak between launches or on cancellation.
 * Included after difficulty_countdown.c and before packages.c; the preparation runs after attachments and D11. */
#include "mission_countdown_scope.h"

#define SCOPE_LAUNCH_ROW 0xAD0DB4u
#define SCOPE_LAUNCH_NEXT 0xAD0E5Au
static const uint8_t kScopeRowPin[22] = {0x49, 0x8B, 0x82, 0x88, 0xE2, 0x0A, 0, 0x0F, 0xB7, 0x88, 0x0A,
    0x01, 0, 0, 0xB8, 0xFF, 0xFF, 0, 0, 0x66, 0x3B, 0xC8};
static const uint8_t kScopeNextPin[] = { 0x41, 0x8B, 0xD4, 0x49, 0x8B, 0x7D, 0x48 };

typedef uint32_t (*ScopedEditorRead)(HfMissionCountdownValue* rows, uint32_t capacity, uint32_t* version);
static ScopedEditorRead g_scopedRead;
static SRWLOCK g_scopedLock = SRWLOCK_INIT;
static HfMissionCountdownValue g_scopedValues[HF_MISSION_COUNTDOWN_SCOPES];
static HfMissionCountdown g_scopedResolved[HF_MISSION_COUNTDOWN_SCOPES], g_scopedActive[HF_MISSION_COUNTDOWN_SCOPES];
static uint32_t g_scopedWanted, g_scopedCount, g_scopedVersion, g_scopedActiveVersion;
static uintptr_t g_scopedGame, g_scopedTable, g_scopedData;
static uint8_t* g_scopedStub;
static int g_scopedRefused;
static ULONGLONG g_scopedNextCheck;
/* The game can retain old array pointers. Cap the session's retained copies rather than free them under readers. */
#define SCOPE_DELTA_COPY_BUDGET ((size_t)64 * 1024 * 1024)
static size_t g_scopedCopyBytes;

static uintptr_t ScopedCurrentDeltaTable(uintptr_t game)
{
    uintptr_t holder, table;
    return !SafeRead(game + DIF_DELTA_TABLE, &holder, sizeof holder) && holder &&
        !SafeRead(holder + DIF_DELTA_HOLDER, &table, sizeof table) ? table : 0;
}

/* The live level's row number was read earlier in the *same* launch at 0xAD0DBB to append its stock delta. Neither a
 * preview, the HUD, nor an old backend receipt is consulted. A missing/currently replaced delta table is stock. */
static void ScopedAppend(uintptr_t world, uint32_t* count, uint64_t* list)
{
    uintptr_t level, table, data;
    uint16_t index;
    uint8_t difficulty, bytes[HF_MISSION_SCOPE_BYTES];
    uintptr_t game = g_scopedGame;
    if (*count >= HF_MISSION_DELTA_LIMIT || !world || SafeRead(world + 0xAE288, &level, sizeof level) || !level ||
        SafeRead(level + 0xF9, &difficulty, 1) || difficulty == 0 || difficulty > 10 ||
        SafeRead(level + 0x10A, &index, sizeof index) || index >= HF_MISSION_ROWS ||
        SafeRead(game + DIF_MISSIONS + (uintptr_t)index * DIF_MISSION_ROW, bytes, sizeof bytes)) return;
    uint64_t missionDelta;
    if (SafeRead(game + DIF_MISSIONS + (uintptr_t)index * DIF_MISSION_ROW + 0x360, &missionDelta, sizeof missionDelta)) return;
    HfMissionRawScope row = HfMissionReadScope(bytes);
    if (!TryAcquireSRWLockShared(&g_scopedLock)) return;
    if (g_scopedCount && g_scopedRead && g_scopedRead(NULL, 0, NULL) == g_scopedActiveVersion &&
        (table = ScopedCurrentDeltaTable(game)) != 0 && table == g_scopedTable &&
        !SafeRead(table + 0x40, &data, sizeof data) && data == g_scopedData)
        HfMissionCountdownAppend(&row, difficulty, missionDelta, g_scopedActive, g_scopedCount, count, list);
    ReleaseSRWLockShared(&g_scopedLock);
}

/* Mid-function bridge. Preserve flags, the seven volatile integer registers, and XMM0..5 across a C call; align the
 * stack independently of the native frame, reserve Win64 shadow space, then replay the displaced continuation. */
static const uint8_t kScopeCall[] = {
    0x9C, 0x50, 0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,
    0x48, 0x89, 0xE0, 0x48, 0x83, 0xE4, 0xF0, 0x48, 0x81, 0xEC, 0x90, 0x00,
    0x00, 0x00, 0x48, 0x89, 0x84, 0x24, 0x80, 0x00, 0x00, 0x00, 0xF3, 0x0F,
    0x7F, 0x44, 0x24, 0x20, 0xF3, 0x0F, 0x7F, 0x4C, 0x24, 0x30, 0xF3, 0x0F,
    0x7F, 0x54, 0x24, 0x40, 0xF3, 0x0F, 0x7F, 0x5C, 0x24, 0x50, 0xF3, 0x0F,
    0x7F, 0x64, 0x24, 0x60, 0xF3, 0x0F, 0x7F, 0x6C, 0x24, 0x70, 0x4C, 0x89,
    0xD1, 0x48, 0x8D, 0x95, 0xD0, 0x08, 0x00, 0x00, 0x4C, 0x8D, 0x85, 0xD8,
    0x08, 0x00, 0x00, 0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0xFF, 0xD0, 0xF3, 0x0F, 0x6F, 0x44, 0x24, 0x20, 0xF3, 0x0F, 0x6F,
    0x4C, 0x24, 0x30, 0xF3, 0x0F, 0x6F, 0x54, 0x24, 0x40, 0xF3, 0x0F, 0x6F,
    0x5C, 0x24, 0x50, 0xF3, 0x0F, 0x6F, 0x64, 0x24, 0x60, 0xF3, 0x0F, 0x6F,
    0x6C, 0x24, 0x70, 0x48, 0x8B, 0xA4, 0x24, 0x80, 0x00, 0x00, 0x00, 0x41,
    0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59, 0x58, 0x9D,
};

static int ScopedPinned(uintptr_t game)
{
    uint8_t row[sizeof kScopeRowPin], tail[sizeof kScopeNextPin];
    return game && !g_scopedRefused && !strcmp(g_build, "25480438") &&
        !SafeRead(game + SCOPE_LAUNCH_ROW, row, sizeof row) && !memcmp(row, kScopeRowPin, sizeof row) &&
        (g_scopedStub || (!SafeRead(game + SCOPE_LAUNCH_NEXT, tail, sizeof tail) && !memcmp(tail, kScopeNextPin, sizeof tail)));
}

static int ScopedInstall(uintptr_t game)
{
    if (g_scopedStub) return 1;
    if (!ScopedPinned(game)) return 0;
    uint8_t* stub = AllocateNearGame(game, 0x1000);
    if (!stub) { g_scopedRefused = 1; return 0; }
    memcpy(stub, kScopeCall, sizeof kScopeCall);
    uintptr_t target = (uintptr_t)ScopedAppend;
    memcpy(stub + 89, &target, sizeof target);
    uint8_t* tail = stub + sizeof kScopeCall;
    memcpy(tail, kScopeNextPin, sizeof kScopeNextPin);
    uint8_t* back = tail + sizeof kScopeNextPin;
    back[0] = 0xE9;
    int32_t rel = DifficultyJumpRel((uintptr_t)back, game + SCOPE_LAUNCH_NEXT + sizeof kScopeNextPin);
    memcpy(back + 1, &rel, 4);
    DWORD previous;
    if (!VirtualProtect(stub, 0x1000, PAGE_EXECUTE_READ, &previous) ||
        !FlushInstructionCache(GetCurrentProcess(), stub, (SIZE_T)(back + 5 - stub)))
    {
        VirtualFree(stub, 0, MEM_RELEASE);
        g_scopedRefused = 1;
        return 0;
    }
    uint8_t jump[sizeof kScopeNextPin];
    memset(jump, 0x90, sizeof jump);
    jump[0] = 0xE9;
    rel = DifficultyJumpRel(game + SCOPE_LAUNCH_NEXT, (uintptr_t)stub);
    memcpy(jump + 1, &rel, 4);
    g_scopedGame = game;
    if (ApiWrite(game + SCOPE_LAUNCH_NEXT, jump, sizeof jump)) { g_scopedRefused = 1; return 0; }
    StorePatch(game + SCOPE_LAUNCH_NEXT, jump, sizeof jump);
    g_scopedStub = stub;
    return 1;
}

static int ScopedReadTable(uintptr_t table, DeltaTable* t)
{
    t->table = table;
    if (!table || !AttDeltasSettled(table) || SafeRead(table, t->arrays, sizeof t->arrays)) return 0;
    return CountdownTableBounds(t) && DeltaReach(t);
}

typedef struct ScopedDelta {
    uint64_t hash;
    uint32_t slot;
} ScopedDelta;

static ScopedDelta g_scopedNew[HF_MISSION_COUNTDOWN_SCOPES];
static float g_scopedSeconds[HF_MISSION_COUNTDOWN_SCOPES];

/* Check an existing immutable duration (e.g. after the attachment table is copied); reject a foreign hash collision. */
static uint64_t ScopedExistingDelta(const DeltaTable* t, uint64_t hash, uint64_t index, float expected)
{
    float seconds;
    const uint8_t* data = CountdownSeconds(t, index);
    return data && !SafeRead((uintptr_t)data, &seconds, sizeof seconds) && seconds == expected ? hash : 0;
}

static uint32_t ScopedReservedIndex(uint32_t slot, uint32_t added)
{
    uint32_t prior = 0;
    while (prior < added && g_scopedNew[prior].slot != slot) prior++;
    return prior;
}

static uint64_t ScopedReservedHash(uint32_t prior, float seconds)
{
    return g_scopedSeconds[prior] == seconds ? g_scopedNew[prior].hash : 0;
}

static uint64_t ScopedDurationHash(float seconds)
{
    uint32_t bits;
    memcpy(&bits, &seconds, sizeof bits);
    char name[48];
    int length = snprintf(name, sizeof name, "hellforge/mission/countdown/%08x", (unsigned)bits);
    return Murmur64A(name, (size_t)length);
}

/* Reserve free slots across a batch without publishing any name before its complete arrays exist. Reuse the same
 * duration hash across scopes and launches; earlier launches can still read their immutable entries. */
static uint64_t ScopedStageDelta(const DeltaTable* t, float seconds, uint32_t* added)
{
    uint64_t hash = ScopedDurationHash(seconds);
    if (!hash) return 0;
    uint32_t slot = (uint32_t)(hash % t->slots);
    for (uint32_t n = 0; n < t->slots; n++, slot = slot + 1 == t->slots ? 0 : slot + 1)
    {
        uint64_t pair[2];
        if (SafeRead(t->arrays[0] + (uintptr_t)slot * 16, pair, sizeof pair)) return 0;
        if (pair[0] == hash) return ScopedExistingDelta(t, hash, pair[1], seconds);
        if (pair[0]) continue;
        uint32_t prior = ScopedReservedIndex(slot, *added);
        if (prior == *added)
        {
            g_scopedNew[*added] = (ScopedDelta){hash, slot};
            g_scopedSeconds[(*added)++] = seconds;
            return hash;
        }
        if (g_scopedNew[prior].hash == hash) return ScopedReservedHash(prior, seconds);
    }
    return 0;
}

static int ScopedPublishDeltas(DeltaTable* t, uint32_t added)
{
    uint8_t* moved[4];
    uint64_t first = t->deltas;
    if (!added) return 1;
    size_t bytes = (size_t)(t->deltas + added) * 8 + (size_t)(t->components + added) * 12 +
        (size_t)(t->members + added) * 12 + (size_t)t->at + 4 * added + 64;
    if (bytes > SCOPE_DELTA_COPY_BUDGET - g_scopedCopyBytes || !MoveDeltaArrays(t, g_scopedSeconds, added, moved)) return 0;
    g_scopedCopyBytes += bytes;
    if (!PublishDeltaArrays(t, moved, added)) return 0;
    for (uint32_t i = 0; i < added; i++)
    {
        uintptr_t at = t->arrays[0] + (uintptr_t)g_scopedNew[i].slot * 16;
        uint64_t index = first + i;
        if (ApiWrite(at + 8, &index, 8) || ApiWrite(at, &g_scopedNew[i].hash, 8)) return 0;
    }
    return 1;
}

static void ScopedPublish(ScopedEditorRead reader, const DeltaTable* t, uint32_t count)
{
    AcquireSRWLockExclusive(&g_scopedLock);
    g_scopedRead = reader;
    g_scopedTable = t ? t->table : 0;
    g_scopedData = t ? (uintptr_t)t->arrays[8] : 0;
    g_scopedCount = count;
    g_scopedActiveVersion = g_scopedVersion;
    if (count) memcpy(g_scopedActive, g_scopedResolved, (size_t)count * sizeof *g_scopedActive);
    ReleaseSRWLockExclusive(&g_scopedLock);
}

static ScopedEditorRead ScopedReader(void)
{
    /* The bundled editor is boot-only; don't cache a callback from a replaceable live module. */
    for (int i = 0; i < g_modCount; i++)
        if (g_mods[i].loaded && !g_mods[i].live && g_mods[i].module && !strcmp(g_mods[i].id, "hellforge.editor"))
            return (ScopedEditorRead)(void*)GetProcAddress(g_mods[i].module, "hf_editor_mission_countdowns");
    return NULL;
}

static int ScopedPrepareDeltas(DeltaTable* t)
{
    uint32_t added = 0;
    for (uint32_t i = 0; i < g_scopedWanted; i++)
    {
        HfMissionCountdownValue value = g_scopedValues[i];
        uint64_t hash = HfMissionCountdownSeconds(value.seconds) ? ScopedStageDelta(t, value.seconds, &added) : 0;
        g_scopedResolved[i] = (HfMissionCountdown){value, hash};
    }
    return ScopedPublishDeltas(t, added);
}

static void ScopedCountdownTick(uintptr_t game)
{
    ULONGLONG now = GetTickCount64();
    if (now < g_scopedNextCheck) return;
    g_scopedNextCheck = now + 250;
    ScopedEditorRead reader = ScopedReader();
    if (reader != g_scopedRead)
    {
        g_scopedVersion = 0;
        g_scopedWanted = 0;
        ScopedPublish(reader, NULL, 0);
    }
    if (!reader || !ScopedPinned(game)) return;
    uint32_t found = g_scopedRead(g_scopedValues, HF_MISSION_COUNTDOWN_SCOPES, &g_scopedVersion);
    if (found != UINT32_MAX)
    {
        g_scopedWanted = found <= HF_MISSION_COUNTDOWN_SCOPES ? found : 0;
        ScopedPublish(reader, NULL, 0); /* changed or removed: don't use the old preferences if the new table is not ready */
    }
    if (!g_scopedWanted) return;
    uintptr_t table = ScopedCurrentDeltaTable(game), data;
    if (table && table == g_scopedTable && !SafeRead(table + 0x40, &data, sizeof data) && data == g_scopedData) return;

    DeltaTable t = {0};
    if (!ScopedReadTable(table, &t) || !ScopedInstall(game)) return;
    if (ScopedPrepareDeltas(&t)) ScopedPublish(reader, &t, g_scopedWanted);
    else
    {
        ScopedPublish(reader, NULL, 0);
        g_scopedNextCheck = now + 1000;
    }
}
