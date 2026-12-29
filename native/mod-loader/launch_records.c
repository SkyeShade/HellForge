/* A co-op launch holds until this game's record of every player is right, and the host files a record under the machine
 * that sent it: docs/multiplayer-in-game.md, "Player records at a launch". All of it runs on the game's thread but
 * LrReceive (the live pipe's). A player whose HellForge does not do this says nothing, and is left as the game has them.
 * Included by hellforge_modloader.c after world_calls.c. */

/* game.dll 25480438. The records: [game + LR_HISTORY], LR_RECORD bytes each. */
#define LR_HISTORY 0x347CE50u
#define LR_RECORD 0x1690u
#define LR_COUNT 0x2D200u
#define LR_MAX 32u
#define LR_SYNCED 0x2Cu
#define LR_WANTED 0x2Fu        /* its loadout is loaded, or on its way */
#define LR_READY 0x30u         /* and has arrived: the game's own tick sets it (0x135BAC2) */
#define LR_LOADOUT 0x38u       /* three weapons of LR_WEAPON bytes, then the stratagems; each begins with the item's id */
#define LR_LOADED_FOR 0xA1Cu   /* 1 the ship, 2 a mission; anything else: not loaded */
#define LR_LOADED 0xA28u       /* the loadout as it was loaded, which is what the game gives back */
#define LR_LOADOUT_BYTES 0x9F0u
#define LR_WEAPON 0x60u
#define LR_STRATAGEMS 0x188u
#define LR_STRATAGEM 0x30u
#define LR_STRATAGEM_COUNT 0x788u
#define LR_SWAPS 0x2D470u      /* how many weapon changes are on their way */
/* The session's players: [game + RPC_LOCAL_USER] + LR_PLAYERS of LR_PLAYER bytes, the id first. LR_CHECK passes over one
 * whose byte at +0x19 is 0. LR_RPC's (rpc.c) first argument is the id of the player the record is of. */
#define LR_PLAYER_COUNT 0x16390u
#define LR_PLAYERS 0x16398u
#define LR_PLAYER 0x20u
#define LR_CHECK 0x1366D20u    /* () -> 1 when every record it has of a player is synced */
#define LR_SEND_OWN 0x13620A0u /* (unused, to, loadout, synced): this player's record to `to`; to another machine it only sends */
#define LR_LOAD_ONE 0x1364C00u /* (record, for, ack, ack to, -1): loads a record's loadout, giving back what it had loaded */

#define LR_FIRST_MS 1000u
#define LR_EVERY_MS 1000u
#define LR_LOOK_MS 100u
#define LR_UNSYNCED_MS 2000u   /* a record that is there may still be on its way */
#define LR_SWAPS_MS 3000u      /* a weapon change on its way gets this long to arrive */
#define LR_BACKUP_ASKS 2u      /* this many went unanswered: the channel carries it too */
#define LR_HOLD_MS 10000u
#define LR_TOTAL_MS 30000u
#define LR_LATE_MS 120000u     /* after a launch, a late record is still loaded this long */
#define LR_PEOPLE 8u
#define LR_KEPT_STRATAGEMS 16u
#define LR_ENTRIES 400u
#define LR_PART 1000u
#define LR_PARTS 6u
#define LR_INBOX 64u

static const uint8_t kLrCheckPin[] = {0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x7C,0x24,0x10,0x4C,0x8B,0x0D,0xBF,0x61,0x11,0x02,0x45,0x33,0xD2,0x4C,0x8B,0x1D,0x15,0x61,0x11,0x02};
static const uint8_t kLrPlayerCountPin[] = {0x41,0x8B,0xB9,0x90,0x63,0x01,0x00};
static const uint8_t kLrPlayersPin[] = {0x49,0x81,0xC1,0x98,0x63,0x01,0x00};
static const uint8_t kLrCountPin[] = {0x45,0x8B,0x83,0x00,0xD2,0x02,0x00};
static const uint8_t kLrStridePin[] = {0x48,0x69,0xD1,0x90,0x16,0x00,0x00,0x4A,0x39,0x1C,0x1A};
static const uint8_t kLrSyncedPin[] = {0x42,0x80,0x7C,0x1A,0x2C,0x00};
static const uint8_t kLrSendPin[] = {0x48,0x8B,0xC4,0x48,0x89,0x58,0x08,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8D,0xA8,0xD8,0xF5,0xFF,0xFF};
static const uint8_t kLrLoadPin[] = {0x40,0x55,0x56,0x41,0x57,0x48,0x83,0xEC,0x30,0x48,0x8B,0xF1,0x4C,0x89,0x4C,0x24,0x28,0x45,0x84,0xC0};
static const uint8_t kLrLoadedForPin[] = {0x44,0x39,0xB6,0x1C,0x0A,0x00,0x00};
static const uint8_t kLrLoadedPin[] = {0x48,0x8D,0x8E,0x28,0x0A,0x00,0x00,0x41,0xB8,0xF0,0x09,0x00,0x00,0x48,0x8D,0x56,0x38};
static const uint8_t kLrWantedPin[] = {0x66,0xC7,0x46,0x2F,0x01,0x00};
static const uint8_t kLrStratagemCountPin[] = {0x41,0x8B,0xB4,0x24,0x88,0x07,0x00,0x00};
static const uint8_t kLrStratagemsPin[] = {0x49,0x8D,0x94,0x24,0x8C,0x01,0x00,0x00};
static const uint8_t kLrStratagemPin[] = {0x48,0x83,0xC2,0x30};
static const struct { uint32_t at; const uint8_t* pin; size_t size; } kLrPins[] = {
    {LR_CHECK, kLrCheckPin, sizeof kLrCheckPin}, {0x1366D3Bu, kLrPlayerCountPin, sizeof kLrPlayerCountPin}, {0x1366D46u, kLrPlayersPin, sizeof kLrPlayersPin},
    {0x1366D57u, kLrCountPin, sizeof kLrCountPin}, {0x1366D72u, kLrStridePin, sizeof kLrStridePin},
    {0x1366D7Fu, kLrSyncedPin, sizeof kLrSyncedPin}, {LR_SEND_OWN, kLrSendPin, sizeof kLrSendPin}, {0x1362787u, kLrStratagemCountPin, sizeof kLrStratagemCountPin},
    {0x13627C0u, kLrStratagemsPin, sizeof kLrStratagemsPin}, {0x1362824u, kLrStratagemPin, sizeof kLrStratagemPin}, {LR_LOAD_ONE, kLrLoadPin, sizeof kLrLoadPin},
    {0x1364C9Du, kLrLoadedForPin, sizeof kLrLoadedForPin}, {0x1364CECu, kLrLoadedPin, sizeof kLrLoadedPin}, {0x1364D5Bu, kLrWantedPin, sizeof kLrWantedPin}};

typedef uint8_t (*LrCheckFn)(void);
typedef void (*LrSendOwnFn)(void* unused, uint64_t to, const uint8_t* loadout, uint8_t synced);
typedef void (*LrLoadOneFn)(uintptr_t record, uint32_t what, uint8_t ack, uint64_t ackTo, uint32_t none);

/* What a player carries. */
typedef struct LrCarried { uint32_t weapon[3], count, stratagem[LR_KEPT_STRATAGEMS]; } LrCarried;

/* The channel's messages: LR_SAY (an LrCarried to everyone), LR_ASK (send me your record; part 1: over the channel too)
 * and LR_GIVE (the record's message, in parts). */
#pragma pack(push, 1)
typedef struct LrHead { uint8_t version, op, part, parts; uint32_t number; } LrHead;
#pragma pack(pop)
#define LR_WIRE 1u
enum { LR_SAY = 1, LR_ASK = 2, LR_GIVE = 3 };
typedef struct LrLetter { uint64_t from; uint32_t bytes; uint8_t data[HF_MESSAGE_MAX]; } LrLetter;

enum { LR_RIGHT, LR_MISSING, LR_OTHER_GUN, LR_NOT_SYNCED };
static const char* const kLrWhat[] = {"is right", "is missing", "has other weapons", "is not synced"};

typedef struct LrPerson
{
    uint64_t id;
    LrCarried carries;           /* what their game says, once saidAt is set */
    ULONGLONG saidAt, askedAt, givenAt;
    uint32_t asks, arrived;      /* asked for since the launch; their records that came since the first */
    uint32_t looked, same, sent[3]; /* arrived when last looked at, how often in a row with the same other weapons, and which */
    int what, accepted, stratagemsAsked, late;
    uint32_t number, parts, have; /* the message in parts: its number, how many, which (bits) */
    uint32_t used;               /* the number of the last one handed to the game */
    uint32_t partBytes[LR_PARTS];
    uint8_t part[LR_PARTS][LR_PART];
} LrPerson;

static uintptr_t g_lrGame;
static volatile LONG g_lrState;    /* 0 waiting, 1 in place, -1 not; the live pipe's thread reads it too */
static LrCheckFn g_lrCheckNext;
static RpcSendFn g_lrSendNext;
static LrSendOwnFn g_lrSendOwn;    /* the game's, or the fixture's */
static LrLoadOneFn g_lrLoadOne;
static uint64_t (*g_lrClock)(void); /* the fixture's; NULL: GetTickCount64 */
static ULONGLONG g_lrAt, g_lrHeldAt, g_lrLookedAt, g_lrSaidAt; /* the launch; 0: none now */
static int g_lrPassed;             /* the mission may load, or was let through */
static LrPerson g_lrPeople[LR_PEOPLE];
static uint32_t g_lrNumber;
static SRWLOCK g_lrLock = SRWLOCK_INIT;
static LrLetter g_lrInbox[LR_INBOX];
static uint32_t g_lrInboxCount, g_lrInboxLost;
static int g_lrCopying;            /* LrSendDetour copies this player's record message */
static uint8_t g_lrCopy[LR_PARTS * LR_PART];
static uint32_t g_lrCopied;

static ULONGLONG LrNow(void) { return g_lrClock ? g_lrClock() : GetTickCount64(); }

static uint32_t LrRole(void)
{
    AcquireSRWLockShared(&g_sessionLock);
    uint32_t role = g_session.role;
    ReleaseSRWLockShared(&g_sessionLock);
    return role;
}

static uintptr_t LrPointer(uintptr_t at)
{
    uintptr_t value = 0;
    return SafeRead(at, &value, 8) ? 0 : value;
}

static uint64_t LrNetworkId(uint32_t at)
{
    uint64_t id = 0;
    uintptr_t network = LrPointer(g_lrGame + RPC_LOCAL_USER);
    return network == 0 || SafeRead(network + at, &id, 8) ? 0 : id;
}
static uint64_t LrSelf(void) { return LrNetworkId(RPC_LOCAL_PEER); }

/* The record of a player, or 0. */
static uintptr_t LrFind(uint64_t id)
{
    uintptr_t records = LrPointer(g_lrGame + LR_HISTORY);
    uint32_t count = 0;
    if (records == 0 || id == 0 || SafeRead(records + LR_COUNT, &count, 4) || count > LR_MAX) return 0;
    for (uint32_t i = 0; i < count; i++)
    {
        uint64_t its = 0;
        if (!SafeRead(records + (uintptr_t)i * LR_RECORD, &its, 8) && its == id) return records + (uintptr_t)i * LR_RECORD;
    }
    return 0;
}

static int LrByte(uintptr_t at)
{
    uint8_t value = 0;
    return SafeRead(at, &value, 1) ? 0 : value;
}

static int LrWeapons(uintptr_t loadout, uint32_t weapon[3])
{
    for (uint32_t i = 0; i < 3; i++) if (SafeRead(loadout + i * LR_WEAPON, &weapon[i], 4)) return 0;
    return 1;
}

static int LrCarriedOf(uintptr_t record, LrCarried* out)
{
    uint32_t count = 0;
    memset(out, 0, sizeof *out);
    if (record == 0 || !LrWeapons(record + LR_LOADOUT, out->weapon) || SafeRead(record + LR_LOADOUT + LR_STRATAGEM_COUNT, &count, 4)) return 0;
    out->count = count < LR_KEPT_STRATAGEMS ? count : LR_KEPT_STRATAGEMS;
    for (uint32_t i = 0; i < out->count; i++)
        if (SafeRead(record + LR_LOADOUT + LR_STRATAGEMS + i * LR_STRATAGEM, &out->stratagem[i], 4)) return 0;
    return 1;
}

/* The same stratagems, in any order. */
static int LrSameStratagems(const LrCarried* a, const LrCarried* b)
{
    uint32_t used = 0;
    if (a->count != b->count) return 0;
    for (uint32_t i = 0; i < a->count; i++)
    {
        uint32_t k = 0;
        while (k < b->count && ((used >> k & 1) || b->stratagem[k] != a->stratagem[i])) k++;
        if (k == b->count) return 0;
        used |= 1u << k;
    }
    return 1;
}

static LrPerson* LrPersonOf(uint64_t id, int add)
{
    LrPerson* empty = NULL;
    for (uint32_t i = 0; i < LR_PEOPLE; i++)
    {
        if (g_lrPeople[i].id == id) return &g_lrPeople[i];
        if (g_lrPeople[i].id == 0 && empty == NULL) empty = &g_lrPeople[i];
    }
    if (!add || empty == NULL || id == 0) return NULL;
    memset(empty, 0, sizeof *empty);
    empty->id = id;
    return empty;
}

/* The session's other players: every one of the list, which has no empty places. The game's own check passes over one the
 * host has not announced yet (+0x19), so a missing record of theirs is seen here only. */
static uint32_t LrOthers(uint64_t out[LR_PEOPLE])
{
    uintptr_t network = LrPointer(g_lrGame + RPC_LOCAL_USER);
    uint64_t self = LrSelf();
    uint32_t count = 0, n = 0;
    if (network == 0 || SafeRead(network + LR_PLAYER_COUNT, &count, 4) || count > 16) return 0;
    for (uint32_t i = 0; i < count && n < LR_PEOPLE; i++)
    {
        uint64_t id = 0;
        uintptr_t entry = network + LR_PLAYERS + (uintptr_t)i * LR_PLAYER;
        if (!SafeRead(entry, &id, 8) && id != 0 && id != self) out[n++] = id;
    }
    return n;
}

static void LrForget(void)
{
    g_lrAt = g_lrHeldAt = g_lrLookedAt = g_lrSaidAt = 0;
    g_lrPassed = 0;
    memset(g_lrPeople, 0, sizeof g_lrPeople);
}

/* A launch: this player's game sent the record it launches with, or a mission is loading and nothing was seen sent. */
static void LrLaunched(const char* how)
{
    if (g_lrState != 1 || LrRole() == HF_SESSION_SOLO) return;
    /* what a player's game said a moment ago holds for this launch: it may have launched first */
    struct { uint64_t id; LrCarried carries; ULONGLONG saidAt; } said[LR_PEOPLE];
    ULONGLONG now = LrNow();
    uint32_t n = 0;
    for (uint32_t i = 0; i < LR_PEOPLE; i++)
        if (g_lrPeople[i].saidAt && now - g_lrPeople[i].saidAt < 3 * LR_EVERY_MS)
        { said[n].id = g_lrPeople[i].id; said[n].carries = g_lrPeople[i].carries; said[n++].saidAt = g_lrPeople[i].saidAt; }
    LrForget();
    for (uint32_t i = 0; i < n; i++) { g_lrPeople[i].id = said[i].id; g_lrPeople[i].carries = said[i].carries; g_lrPeople[i].saidAt = said[i].saidAt; }
    g_lrAt = now;
    NoteDiagnostic("player records: a launch (%s): each player's record is checked", how);
}

/* 1 when the line was queued. */
static int LrPost(uint64_t to, uint8_t op, uint8_t part, uint8_t parts, uint32_t number, const void* body, uint32_t bytes)
{
    uint8_t data[HF_MESSAGE_MAX];
    char hex[HF_MESSAGE_MAX * 2 + 1], line[64 + sizeof hex];
    LrHead head = {LR_WIRE, op, part, parts, number};
    if (sizeof head + bytes > sizeof data) return 0;
    memcpy(data, &head, sizeof head);
    if (bytes) memcpy(data + sizeof head, body, bytes);
    ChannelHex(data, (uint32_t)sizeof head + bytes, hex);
    if (to == 0) snprintf(line, sizeof line, "send\t%s\tall\t%s", LR_CHANNEL, hex);
    else snprintf(line, sizeof line, "send\t%s\t%016llx\t%s", LR_CHANNEL, (unsigned long long)to, hex);
    return LiveQueue(line);
}

/* On the pipe's thread. */
static void LrReceive(uint64_t from, const uint8_t* data, uint32_t bytes)
{
    if (g_lrState != 1 || bytes < sizeof(LrHead) || bytes > HF_MESSAGE_MAX || data[0] != LR_WIRE) return;
    AcquireSRWLockExclusive(&g_lrLock);
    if (g_lrInboxCount < LR_INBOX)
    {
        LrLetter* letter = &g_lrInbox[g_lrInboxCount++];
        letter->from = from;
        letter->bytes = bytes;
        memcpy(letter->data, data, bytes);
    }
    else g_lrInboxLost++;
    ReleaseSRWLockExclusive(&g_lrLock);
}

/* ---- the record's message, packed: for each entry its kind and size, then its value (an array's: its count) ---- */

/* The entries of a record's list, by the message's declaration and `most` at most, or 0. A list the game sends comes with
 * the count of its arguments, an array's elements left out; one it received, with the count of its entries. */
static uint32_t LrEntries(const HfRpcArg* args, uint32_t most)
{
    const SdkRpc* rpc = RpcFind(LR_RPC);
    uint32_t n = 0;
    if (rpc == NULL || args == NULL) return 0;
    if (most > LR_ENTRIES) most = LR_ENTRIES;
    for (uint32_t i = 0; i < rpc->count; i++)
    {
        const SdkRpcArg* declared = &kSdkRpcArgs[rpc->first + i];
        HfRpcArg arg;
        if (n >= most || SafeRead((uintptr_t)&args[n], &arg, sizeof arg) || arg.kind != declared->kind) return 0;
        n++;
        if (arg.kind != HF_RPC_KIND_ARRAY) continue;
        if ((uintptr_t)arg.value > declared->max) return 0;
        n += (uint32_t)(uintptr_t)arg.value;
    }
    return n <= most ? n : 0;
}

static uint32_t LrPack(const HfRpcArg* args, uint8_t* out, uint32_t capacity)
{
    uint32_t at = 0, entries = LrEntries(args, LR_ENTRIES);
    for (uint32_t i = 0; i < entries; i++)
    {
        uint32_t array = args[i].kind == HF_RPC_KIND_ARRAY, size = array ? 4 : args[i].size, count = (uint32_t)(uintptr_t)args[i].value;
        if (size == 0 || size > 8 || at + 2 + size > capacity || (!array && args[i].value == NULL)) return 0;
        out[at++] = (uint8_t)args[i].kind;
        out[at++] = (uint8_t)size;
        memcpy(out + at, array ? (const void*)&count : args[i].value, size);
        at += size;
    }
    return at;
}

/* How many entries `data` has, as args with their values in `values` (8 bytes each; none of this message's is longer), or 0. */
static uint32_t LrUnpack(const uint8_t* data, uint32_t bytes, HfRpcArg* args, uint64_t* values)
{
    uint32_t at = 0, n = 0;
    while (at < bytes)
    {
        if (n == LR_ENTRIES || bytes - at < 2) return 0;
        uint32_t kind = data[at], size = data[at + 1];
        at += 2;
        if (size == 0 || size > 8 || bytes - at < size) return 0;
        values[n] = 0;
        memcpy(&values[n], data + at, size);
        at += size;
        if (kind == HF_RPC_KIND_ARRAY) args[n] = (HfRpcArg){kind, 0, (const void*)(uintptr_t)(uint32_t)values[n]};
        else args[n] = (HfRpcArg){kind, size, &values[n]};
        n++;
    }
    return n;
}

/* ---- the game's thread ---- */

/* Every RPC this machine sends. Only the launch sends a record to everyone else from the ship (0x1467790 when the pods
 * close); joining sends it to the whole session, and a player who joins a mission under way to the host alone. */
static void LrSendDetour(uint32_t hash, uint64_t target, const HfRpcArg* args, uint32_t entries)
{
    if (hash == LR_RPC)
    {
        if (g_lrCopying) g_lrCopied = LrPack(args, g_lrCopy, sizeof g_lrCopy);
        else if (target == RPC_TO_OTHERS && ReadState(g_lrGame) == HF_STATE_SHIP) LrLaunched("this player's record was sent");
    }
    g_lrSendNext(hash, target, args, entries);
}

/* This player's record to one machine again: over the network, and over the channel when it asks for that. */
static void LrGive(LrPerson* person, int backup)
{
    static uint8_t loadout[LR_LOADOUT_BYTES];
    ULONGLONG now = LrNow();
    uint32_t state = ReadState(g_lrGame);
    if (person->givenAt && now - person->givenAt < LR_EVERY_MS / 2) return;
    if (state != HF_STATE_SHIP && state != HF_STATE_PREPARE_MISSION && state != HF_STATE_MISSION) return;
    uintptr_t record = LrFind(LrSelf());
    if (record == 0 || SafeRead(record + LR_LOADOUT, loadout, sizeof loadout))
    {
        Note("player records: player ...%05u's game asks for this player's record, and this game has none", (unsigned)(person->id % 100000u));
        person->givenAt = now;
        return;
    }
    person->givenAt = now;
    g_lrCopying = backup;
    g_lrCopied = 0;
    g_lrSendOwn(NULL, person->id, loadout, 1);
    g_lrCopying = 0;
    uint32_t parts = (g_lrCopied + LR_PART - 1) / LR_PART, number = ++g_lrNumber, posted = 0;
    for (uint32_t i = 0; i < parts; i++)
    {
        uint32_t bytes = g_lrCopied - i * LR_PART < LR_PART ? g_lrCopied - i * LR_PART : LR_PART;
        posted += LrPost(person->id, LR_GIVE, (uint8_t)i, (uint8_t)parts, number, g_lrCopy + i * LR_PART, bytes) != 0;
    }
    Note("player records: this player's record was sent to player ...%05u's game again%s", (unsigned)(person->id % 100000u),
        !backup ? "" : parts && posted == parts ? ", over HellForge's connection too" : " (not over HellForge's connection: it could not be copied or queued)");
}

/* A record's message the channel carried, whole: to the game's receiver, as the network would have brought it. */
static void LrDeliver(LrPerson* person)
{
    static uint8_t data[LR_PARTS * LR_PART];
    static HfRpcArg args[LR_ENTRIES];
    static uint64_t values[LR_ENTRIES];
    char why[160] = "it is malformed";
    const SdkRpc* rpc = RpcFind(LR_RPC);
    uint32_t bytes = 0;
    for (uint32_t i = 0; i < person->parts; i++)
    {
        memcpy(data + bytes, person->part[i], person->partBytes[i]);
        bytes += person->partBytes[i];
    }
    person->parts = person->have = 0;
    person->used = person->number;
    uint32_t entries = LrUnpack(data, bytes, args, values);
    if (rpc == NULL || g_rpcState != 1 || entries == 0 || !RpcArgsMatch(rpc, args, entries, why, sizeof why))
    {
        Note("player records: player ...%05u's record over HellForge's connection is refused: %s", (unsigned)(person->id % 100000u), g_rpcState != 1 ? "the RPC dispatch is not hooked" : why);
        return;
    }
    values[0] = person->id; /* the record is the sender's own, whatever id it names */
    Note("player records: player ...%05u's record came over HellForge's connection", (unsigned)(person->id % 100000u));
    RpcDispatchDetour(person->id, LR_RPC, (uint32_t)(rpc - kSdkRpcs), args, entries);
}

/* A part of a record's message: one this game asked for over the channel, and not older than what it has. */
static void LrPart(LrPerson* person, const LrHead* head, const uint8_t* body, uint32_t bytes)
{
    if (person->asks <= LR_BACKUP_ASKS || LrNow() - person->askedAt >= 10000) return;
    if (head->parts < 1 || head->parts > LR_PARTS || head->part >= head->parts || bytes < 1 || bytes > LR_PART) return;
    if (head->number <= person->used || head->number < person->number) return;
    if (person->number != head->number || person->parts != head->parts) { person->number = head->number; person->parts = head->parts; person->have = 0; }
    memcpy(person->part[head->part], body, bytes);
    person->partBytes[head->part] = bytes;
    person->have |= 1u << head->part;
    if (person->have == (1u << head->parts) - 1) LrDeliver(person);
}

static void LrRead(const LrLetter* letter)
{
    LrHead head;
    memcpy(&head, letter->data, sizeof head);
    const uint8_t* body = letter->data + sizeof head;
    uint32_t bytes = letter->bytes - (uint32_t)sizeof head;
    LrPerson* person = LrPersonOf(letter->from, 1);
    if (person == NULL || letter->from == LrSelf()) return;
    if (head.op == LR_SAY && bytes == sizeof(LrCarried))
    {
        LrCarried carries;
        memcpy(&carries, body, sizeof carries);
        if (carries.count > LR_KEPT_STRATAGEMS) return;
        if (memcmp(carries.weapon, person->carries.weapon, sizeof carries.weapon)) person->accepted = person->same = 0; /* other weapons now: what was taken as it is was for the old ones */
        person->carries = carries;
        person->saidAt = LrNow();
    }
    else if (head.op == LR_ASK && bytes == 0 && g_lrAt != 0) LrGive(person, head.part); /* only around a launch of this player's own */
    else if (head.op == LR_GIVE) LrPart(person, &head, body, bytes);
}

/* What is wrong with this game's record of a player, by what their game says. */
static int LrLook(const LrPerson* person)
{
    LrCarried here;
    uintptr_t record = LrFind(person->id);
    if (!LrCarriedOf(record, &here)) return LR_MISSING;
    if (memcmp(here.weapon, person->carries.weapon, sizeof here.weapon)) return LR_OTHER_GUN;
    return LrByte(record + LR_SYNCED) ? LR_RIGHT : LR_NOT_SYNCED;
}

/* A weapon change on its way to every game: neither what a player carries nor their record is settled yet. */
static int LrSwapping(ULONGLONG now)
{
    uint32_t swaps = 0;
    uintptr_t records = LrPointer(g_lrGame + LR_HISTORY);
    return now - g_lrAt < LR_SWAPS_MS && records != 0 && !SafeRead(records + LR_SWAPS, &swaps, 4) && swaps != 0;
}

/* A record of other weapons that came after they were asked for: whether the one before it had the same. */
static int LrSentAgain(LrPerson* person)
{
    LrCarried here;
    if (person->asks == 0 || person->arrived == person->looked || !LrCarriedOf(LrFind(person->id), &here)) return 0;
    person->looked = person->arrived;
    if (person->same == 0 || memcmp(person->sent, here.weapon, sizeof here.weapon)) person->same = 0;
    memcpy(person->sent, here.weapon, sizeof here.weapon);
    return ++person->same >= 2;
}

static void LrAsk(LrPerson* person, ULONGLONG now, const char* what)
{
    int backup = person->asks >= LR_BACKUP_ASKS;
    if (person->askedAt && now - person->askedAt < (person->asks < 30 ? LR_EVERY_MS : 5 * LR_EVERY_MS)) return;
    if (person->asks == 0) person->arrived = person->looked = person->same = 0;
    person->askedAt = now;
    person->asks++;
    int posted = LrPost(person->id, LR_ASK, (uint8_t)backup, 1, 0, NULL, 0);
    if (person->asks <= 3 || person->asks % 10 == 0)
        Note("player records: this game's record of player ...%05u %s; their game is asked for it (%u)%s", (unsigned)(person->id % 100000u), what, person->asks,
            posted ? "" : ", but the backend is not connected");
}

/* Acceptance holds only while the record still carries the weapons that earned it (person->sent). It is checked
 * wherever acceptance is used, not only in LrJudge, because the launch gate (LrWrong) and the late loader run between
 * judge passes; a record that has since changed to other weapons drops it and must earn it again. */
static int LrAcceptable(LrPerson* person)
{
    LrCarried here;
    if (!person->accepted) return 0;
    if (LrCarriedOf(LrFind(person->id), &here) && !memcmp(here.weapon, person->sent, sizeof here.weapon)) return 1;
    person->accepted = person->same = 0;
    return 0;
}

/* One player: asked for again when this game's record of them is wrong. */
static void LrJudge(LrPerson* person, ULONGLONG now)
{
    if (person->saidAt == 0) return; /* their HellForge does not say, or not yet */
    int was = person->what, what = LrLook(person);
    if (what == LR_NOT_SYNCED && now - g_lrAt < LR_UNSYNCED_MS) return;
    /* asked, their own game sent these weapons twice in a row: it is what they say that is off */
    if (what == LR_OTHER_GUN && !LrAcceptable(person) && LrSentAgain(person))
    {
        person->accepted = 1;
        Note("player records: player ...%05u's game sent the same weapons again; their record is taken as it is", (unsigned)(person->id % 100000u));
    }
    if (what == LR_OTHER_GUN && LrAcceptable(person)) what = LR_RIGHT;
    person->what = what;
    if (what != LR_RIGHT) { LrAsk(person, now, kLrWhat[what]); return; }
    if (was != LR_RIGHT) Note("player records: this game's record of player ...%05u is right now, %llu ms after the launch", (unsigned)(person->id % 100000u), now - g_lrAt);
    /* stratagems: asked for once, and nothing waits for them */
    LrCarried here;
    if (g_lrPassed || person->stratagemsAsked || !LrCarriedOf(LrFind(person->id), &here) || LrSameStratagems(&here, &person->carries)) return;
    person->stratagemsAsked = 1;
    LrAsk(person, now, "has other stratagems");
}

/* A record that came after the game had loaded everyone's: its loadout is loaded too, once what was loading for it has
 * arrived. The player is done when the game has the record's weapons loaded. */
static void LrLoadLate(LrPerson* person)
{
    uint32_t weapon[3], loaded[3], none = 0;
    uintptr_t record = LrFind(person->id);
    if (record == 0 || !LrWeapons(record + LR_LOADOUT, weapon) || !LrWeapons(record + LR_LOADED, loaded)) return;
    if (memcmp(weapon, person->carries.weapon, sizeof weapon) && !LrAcceptable(person)) return; /* still the wrong one */
    int wanted = LrByte(record + LR_WANTED);
    if (wanted && !memcmp(weapon, loaded, sizeof weapon)) { person->late = 0; return; }
    if (wanted && !LrByte(record + LR_READY)) return;
    if (wanted) memcpy((void*)(record + LR_LOADED_FOR), &none, 4); /* loaded, but other weapons: the game loads it anew and gives the old one back */
    g_lrLoadOne(record, 2, 0, 0, 0xFFFFFFFFu);
    Note("player records: player ...%05u's record came after the loadouts were loaded; it is loaded now", (unsigned)(person->id % 100000u));
}

/* What came over the channel since the last update; without a session it is dropped. */
static void LrInbox(int read)
{
    static LrLetter letters[LR_INBOX];
    AcquireSRWLockExclusive(&g_lrLock);
    uint32_t count = read ? g_lrInboxCount : 0;
    if (count) memcpy(letters, g_lrInbox, count * sizeof letters[0]);
    uint32_t lost = g_lrInboxLost;
    g_lrInboxCount = g_lrInboxLost = 0;
    ReleaseSRWLockExclusive(&g_lrLock);
    if (read && lost) Note("player records: %u message(s) lost, as too many came at once; a record is asked for again", lost);
    for (uint32_t i = 0; i < count; i++) LrRead(&letters[i]);
}

/* Whether a launch is still one: called off, or its mission well under way, ends it. */
static int LrStill(uint32_t state, ULONGLONG now)
{
    if (now - g_lrAt > LR_LATE_MS) return 0;
    if (state == HF_STATE_SHIP) return now - g_lrAt <= LR_TOTAL_MS;
    return state == HF_STATE_PREPARE_MISSION || state == HF_STATE_MISSION;
}

/* Tells everyone what this player carries, once a second. */
static void LrSay(ULONGLONG now)
{
    LrCarried own;
    if (g_lrSaidAt != 0 && now - g_lrSaidAt < LR_EVERY_MS) return;
    if (LrCarriedOf(LrFind(LrSelf()), &own)) LrPost(0, LR_SAY, 0, 1, 0, &own, sizeof own);
    g_lrSaidAt = now;
}

/* The other players' records, while the launch waits for them; then the late ones. */
static void LrOthersTick(uint32_t state, int swapping, ULONGLONG now)
{
    uint64_t others[LR_PEOPLE];
    uint32_t count = LrOthers(others);
    for (uint32_t i = 0; i < count; i++)
    {
        LrPerson* person = LrPersonOf(others[i], 1);
        if (person == NULL || (g_lrPassed && !person->late)) continue;
        if (!swapping) LrJudge(person, now);
        if (g_lrPassed && state != HF_STATE_SHIP) LrLoadLate(person);
    }
}

/* From TickDetour, every update, the mission's loading included. */
static void LaunchRecordsTick(void)
{
    if (g_lrState != 1) return;
    int session = LrRole() != HF_SESSION_SOLO;
    LrInbox(session);
    if (!session) { if (g_lrAt) LrForget(); return; }
    ULONGLONG now = LrNow();
    uint32_t state = ReadState(g_lrGame);
    if (g_lrAt == 0 || now - g_lrLookedAt < LR_LOOK_MS) return;
    g_lrLookedAt = now;
    if (!LrStill(state, now)) { LrForget(); return; }
    if (now - g_lrAt < LR_FIRST_MS && state == HF_STATE_SHIP) return;
    int swapping = LrSwapping(now);
    if (state != HF_STATE_MISSION && !swapping) LrSay(now);
    LrOthersTick(state, swapping, now);
}

/* How many players' records are wrong as the mission would load; with `over` it loads all the same, and they are late. */
static uint32_t LrWrong(int over, uint32_t* count, uint32_t* unsaid)
{
    uint64_t others[LR_PEOPLE];
    uint32_t wrong = 0;
    *count = LrOthers(others);
    *unsaid = 0;
    for (uint32_t i = 0; i < *count; i++)
    {
        LrPerson* person = LrPersonOf(others[i], 0);
        if (person == NULL || person->saidAt == 0) { ++*unsaid; continue; }
        int what = LrLook(person);
        if (what == LR_RIGHT || (what == LR_OTHER_GUN && LrAcceptable(person))) continue;
        wrong++;
        if (!over) continue;
        person->late = 1;
        Note("player records: the mission starts though this game's record of player ...%05u %s (asked for %u times): their samples and weapon XP may be lost if this is the host",
            (unsigned)(person->id % 100000u), kLrWhat[what], person->asks);
    }
    return wrong;
}

/* The game's "may the loadouts load?", asked as a mission begins to load and at every update until it says 1. The first
 * comes before LaunchRecordsTick runs in that state, so a launch nothing was seen of begins here. */
static uint8_t LrCheckDetour(void)
{
    uint8_t synced = g_lrCheckNext();
    uint32_t count, unsaid;
    if (LrRole() == HF_SESSION_SOLO || g_tickState != 1) return synced;
    if (g_lrAt == 0) LrLaunched("a mission is loading");
    if (!synced || g_lrPassed || g_lrAt == 0) return synced;
    ULONGLONG now = LrNow();
    if (g_lrHeldAt == 0) g_lrHeldAt = now;
    int over = now - g_lrHeldAt >= LR_HOLD_MS || now - g_lrAt >= LR_TOTAL_MS;
    uint32_t wrong = LrWrong(over, &count, &unsaid);
    if (wrong && !over) return 0;
    g_lrPassed = 1;
    if (now - g_lrHeldAt >= LR_LOOK_MS) Note("player records: the mission's loading waited %llu ms for them", now - g_lrHeldAt);
    else if (!wrong) Note("player records: %u other player(s) at the launch, all right%s", count, unsaid ? ", but not every game said what its player carries" : "");
    return synced;
}

/* From RpcDispatchDetour, before the game's receiver. The host files a record under the machine it came from: `args` as it
 * is, or a copy with that id. */
static const HfRpcArg* LaunchRecordsReceived(uint64_t sender, const HfRpcArg* args, uint32_t count)
{
    static HfRpcArg copy[LR_ENTRIES];
    static uint64_t from;
    uint64_t id = 0, self = LrSelf();
    uint32_t entries = g_lrState == 1 ? LrEntries(args, count) : 0;
    if (entries == 0 || SafeRead((uintptr_t)args[0].value, &id, 8)) return args;
    LrPerson* person = LrPersonOf(id == sender || self != LrNetworkId(RPC_HOST_PEER) ? id : sender, 0);
    if (person != NULL) person->arrived++;
    if (id == sender || sender == 0 || sender == self || self == 0 || self != LrNetworkId(RPC_HOST_PEER)) return args;
    Note("player records: player ...%05u's game sent a record under another id (%016llx); it is filed under theirs", (unsigned)(sender % 100000u), (unsigned long long)id);
    memcpy(copy, args, entries * sizeof *copy);
    from = sender;
    copy[0].value = &from;
    return copy;
}

/* The watch loop, after HF_EVENT_GAME_LOADED: once the game thread's update and the RPC dispatch are hooked. */
static void InstallLaunchRecords(void)
{
    if (g_lrState || !g_fired[HF_EVENT_GAME_LOADED] || g_tickState == 0 || g_rpcState == 0) return;
    uintptr_t game = ApiModuleBase("game.dll", NULL);
    g_lrState = -1;
    if (strcmp(g_build, SDK_RPCS_BUILD) || !game) return;
    if (g_tickState != 1 || g_rpcState != 1) { Note("player records: not checked at a launch; the game thread's update or the RPC dispatch is not hooked"); return; }
    for (size_t i = 0; i < sizeof kLrPins / sizeof kLrPins[0]; i++)
        if (!PinMatches(game + kLrPins[i].at, kLrPins[i].pin, kLrPins[i].size))
        { Note("player records: not checked at a launch; the game's code at game.dll+0x%x is not the reviewed one", kLrPins[i].at); return; }
    if (!PinMatches(game + RPC_SEND, kRpcSendPin, sizeof kRpcSendPin)) { Note("player records: not checked at a launch; the game's RPC send is not the reviewed one"); return; }
    g_lrGame = game;
    g_lrSendOwn = (LrSendOwnFn)(game + LR_SEND_OWN);
    g_lrLoadOne = (LrLoadOneFn)(game + LR_LOAD_ONE);
    if (LoaderHook("player records", game + RPC_SEND, (void*)LrSendDetour, (void**)&g_lrSendNext) ||
        LoaderHook("player records", game + LR_CHECK, (void*)LrCheckDetour, (void**)&g_lrCheckNext))
    { Note("player records: not checked at a launch; a function could not be hooked"); return; }
    g_lrState = 1;
    Note("player records: checked at every co-op launch");
}
