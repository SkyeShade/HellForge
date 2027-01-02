/* A joiner's own mission rewards on their own screens (docs/multiplayer-in-game.md, "Mission results in co-op"). Only the host's
 * game asks its backend what a mission pays, and it sends the answer to every player's game, which shows it and adds it to
 * its own totals. A joiner's backend works out its own player's pay and tells this game over the live pipe (live.c):
 *   payout <seq> <mission id> <xp> <requisition> <medals> <multiplier effect id> <factor> <package:level:progress,... or ->
 * The host's result waits here until that line has come, and goes on with this player's numbers in it. The squad's samples
 * stay, and so does everything when no line comes in PAYOUT_WAIT_MS. The results screen waits 10 s for a result by itself.
 * Included by hellforge_modloader.c after live.c (the co-op role) and packages.c (PinMatches). */

/* game.dll 25480438. The result is one block of the game mode, [game + 0x347CEE8] + 0x416A18: the mission id first, a string
 * of 0x25 bytes. The message that brings it (0x392EB78D, the host's own too) fills it, sets the byte before it that says it
 * is there, and calls MP_APPLY (rcx: the player's totals, rdx: the block), which adds it to them. */
#define MP_APPLY 0x1370E90u
#define MP_MODE 0x347CEE8u
#define MP_BLOCK 0x416A18u
/* The players whose totals a result is added to: a pointer to their list, its count, and an entry of 16 bytes for each, a
 * pointer to the totals and the kind of entry. */
#define MP_PLAYERS 0x3326E68u
#define MP_PLAYER_COUNT 0x71E8u
#define MP_PLAYER_ENTRIES 0x71F0u
#define MP_PLAYER_TOTALS 0x116u
#define MP_READY 7u               /* before the block */
#define MP_XP 0x48u
/* a list is its count, then its numbers of 4 bytes: items and samples, 8 at most, and the difficulty's multiplier, 4 */
#define MP_ITEMS 0x4Cu
#define MP_AMOUNTS 0x70u
#define MP_MAX_ITEMS 8u
#define MP_EFFECTS 0x100u
#define MP_FACTORS 0x114u
/* weapon progress, 15 at most: the count and (at +8) accounts of 8 bytes, each package's row in the game's table, its level
 * and its progress */
#define MP_ACCOUNTS 0x128u
#define MP_ROWS 0x1A8u
#define MP_LEVELS 0x1E8u
#define MP_PROGRESS 0x228u
#define MP_MAX_PACKAGES 15u
#define MP_PACKAGES 0x347CE78u /* a pointer to the table: +8 its rows (+0 the id, +4 its number), +0x10 how many */
#define MP_PACKAGE_ROW 0x70u
#define MP_NETWORK 0x347CEF0u
#define MP_LOCAL_PEER 0xB398u
#define MP_REQUISITION 0xD7150EECu
#define MP_MEDALS 0x4C19589Fu      /* the medals a player holds */
#define MP_MEDAL_REWARD 0x3584C850u /* the reward item the game turns into them */
#define PAYOUT_WAIT_MS 3000u
#define PAYOUTS 4u

static const uint8_t kPayoutApplyPin[] = {0x40,0x56,0x57,0x41,0x54,0x41,0x55,0x48,0x81,0xec,0x58,0x03,0x00,0x00,0x48,0x8b,0x05,0x6b,0xb1,0x2c,0x01,0x48,0x33,0xc4,0x48,0x89,0x84,0x24,0x30,0x03};
/* what the offsets above were read from: the ready byte, the block, the players and an entry of theirs, the XP, an item and its amount, a package's row, the table's rows */
static const uint8_t kPayoutReadyPin[] = {0xc6,0x81,0x11,0x6a,0x41,0x00,0x01};
static const uint8_t kPayoutBlockPin[] = {0x48,0x8b,0x0d,0x97,0xf1,0x8d,0x02,0x48,0x8d,0x99,0x18,0x6a,0x41,0x00};
static const uint8_t kPayoutPlayersPin[] = {0x48,0x8b,0x35,0x76,0x91,0x78,0x02,0x33,0xff,0x39,0xbe,0xe8,0x71,0x00,0x00};
static const uint8_t kPayoutPlayerPin[] = {0x48,0x05,0x1f,0x07,0x00,0x00,0x48,0x03,0xc0,0x81,0x7c,0xc6,0x08,0x16,0x01,0x00,0x00};
static const uint8_t kPayoutXpPin[] = {0x8b,0x47,0x48,0x48,0x8b,0xce};
static const uint8_t kPayoutItemPin[] = {0x44,0x8b,0x44,0x87,0x74,0x8b,0x54,0x87,0x50};
static const uint8_t kPayoutRowPin[] = {0x42,0x8b,0x84,0x87,0xac,0x01,0x00,0x00};
static const uint8_t kPayoutTablePin[] = {0x48,0x6b,0xd1,0x70,0x45,0x39,0x14,0x11};

typedef void (*PayoutApplyFn)(uintptr_t totals, uint8_t* result);
typedef struct Payout
{
    char mission[40];
    uint32_t experience, requisition, medals, effect;
    float factor;
    uint32_t packageCount;
    struct { uint32_t id, level, progress; } packages[MP_MAX_PACKAGES];
} Payout;

static PayoutApplyFn g_payoutOriginal;
static uintptr_t g_payoutGame; /* game.dll */
static int g_payoutState;
static SRWLOCK g_payoutLock = SRWLOCK_INIT;
static Payout g_payouts[PAYOUTS]; /* the last lines, a ring */
static uint32_t g_payoutNext;
static struct { uintptr_t totals; uint8_t* result; ULONGLONG since; char mission[40]; } g_payoutHeld;

static int PayoutNumber(const char* text, uint32_t* out)
{
    char* end = NULL;
    if (text[0] < '0' || text[0] > '9' || strlen(text) > 10) return 0;
    unsigned long long value = strtoull(text, &end, 10);
    *out = (uint32_t)value;
    return *end == 0 && value <= 0xFFFFFFFFull;
}

/* "<id>:<level>:<progress>,..." or "-" */
static int PayoutPackages(char* list, Payout* p)
{
    if (!strcmp(list, "-")) return 1;
    for (char* item = list; item != NULL;)
    {
        char *next = strchr(item, ','), *level = strchr(item, ':'), *progress = level != NULL ? strchr(level + 1, ':') : NULL;
        if (next != NULL) *next++ = 0;
        if (progress == NULL || (next != NULL && progress >= next) || p->packageCount == MP_MAX_PACKAGES) return 0;
        *level++ = 0;
        *progress++ = 0;
        if (!PayoutNumber(item, &p->packages[p->packageCount].id) || !PayoutNumber(level, &p->packages[p->packageCount].level) ||
            !PayoutNumber(progress, &p->packages[p->packageCount].progress)) return 0;
        p->packageCount++;
        item = next;
    }
    return 1;
}

static int PayoutParse(char** f, Payout* p)
{
    char* end = NULL;
    memset(p, 0, sizeof *p);
    if (strlen(f[2]) != 36 || !PayoutNumber(f[3], &p->experience) || !PayoutNumber(f[4], &p->requisition) || !PayoutNumber(f[5], &p->medals) ||
        !PayoutNumber(f[6], &p->effect)) return 0;
    p->factor = strtof(f[7], &end);
    if (f[7][0] == 0 || *end != 0 || !(p->factor >= 0 && p->factor <= 1000)) return 0;
    memcpy(p->mission, f[2], 37);
    return PayoutPackages(f[8], p);
}

/* On the pipe's thread; the game's thread takes it (PayoutTick). */
static void PayoutLine(char* line, char* reply, size_t size)
{
    Payout p;
    char* f[10];
    int n = Split(line, f, 10);
    if (n != 9 || !PayoutParse(f, &p)) { snprintf(reply, size, "%s\trefused\tmalformed payout", n >= 2 ? f[1] : "-"); return; }
    AcquireSRWLockExclusive(&g_payoutLock);
    g_payouts[g_payoutNext++ % PAYOUTS] = p;
    ReleaseSRWLockExclusive(&g_payoutLock);
    snprintf(reply, size, "%s\tok\tnow", f[1]);
}

static int PayoutFor(const char* mission, Payout* out)
{
    int found = 0;
    AcquireSRWLockShared(&g_payoutLock);
    for (uint32_t i = 0; i < PAYOUTS && !found; i++)
        if (g_payouts[i].mission[0] && !strcmp(g_payouts[i].mission, mission)) { *out = g_payouts[i]; found = 1; }
    ReleaseSRWLockShared(&g_payoutLock);
    return found;
}

static uint32_t* PayoutList(uint8_t* result, uint32_t offset) { return (uint32_t*)(result + offset); }

/* The result's requisition and medals become this player's; every other item (the squad's samples) stays. */
static void PayoutItems(uint8_t* result, const Payout* p)
{
    uint32_t *ids = PayoutList(result, MP_ITEMS), *amounts = PayoutList(result, MP_AMOUNTS), kept = 0;
    uint32_t count = ids[0] < MP_MAX_ITEMS ? ids[0] : MP_MAX_ITEMS;
    const uint32_t own[2][2] = {{MP_REQUISITION, p->requisition}, {MP_MEDALS, p->medals}};
    for (uint32_t i = 1; i <= count; i++)
    {
        if (ids[i] == MP_REQUISITION || ids[i] == MP_MEDALS || ids[i] == MP_MEDAL_REWARD) continue;
        kept++;
        ids[kept] = ids[i];
        amounts[kept] = amounts[i];
    }
    for (uint32_t i = 0; i < 2; i++)
    {
        if (own[i][1] == 0 || kept == MP_MAX_ITEMS) continue;
        kept++;
        ids[kept] = own[i][0];
        amounts[kept] = own[i][1];
    }
    ids[0] = amounts[0] = kept;
}

/* The row of a package in the game's table, by its id; 0 when it has none (a mod weapon's package). */
static int PayoutPackageRow(uintptr_t game, uint32_t id, uint32_t* row)
{
    uintptr_t table = 0, rows = 0;
    uint32_t count = 0;
    if (SafeRead(game + MP_PACKAGES, &table, 8) || table == 0 || SafeRead(table + 8, &rows, 8) || rows == 0 || SafeRead(table + 0x10, &count, 4)) return 0;
    for (uint32_t i = 0; i < count && i < 4096; i++)
    {
        uint32_t entry[2];
        if (SafeRead(rows + (uintptr_t)i * MP_PACKAGE_ROW, entry, 8)) return 0;
        if (entry[0] == id) { *row = entry[1]; return entry[1] < count; }
    }
    return 0;
}

/* This player's weapons are added behind the ones the result names, which are the host's. */
static void PayoutWeapons(uintptr_t game, uint8_t* result, const Payout* p)
{
    uintptr_t network = 0;
    uint64_t local = 0;
    uint32_t *count = PayoutList(result, MP_ACCOUNTS), *rows = PayoutList(result, MP_ROWS);
    uint32_t *levels = PayoutList(result, MP_LEVELS), *progress = PayoutList(result, MP_PROGRESS);
    if (SafeRead(game + MP_NETWORK, &network, 8) || network == 0 || SafeRead(network + MP_LOCAL_PEER, &local, 8) || local == 0 || *count > MP_MAX_PACKAGES) return;
    for (uint32_t i = 0; i < *count; i++)
    {
        uint64_t account = 0;
        memcpy(&account, result + MP_ACCOUNTS + 8 + (size_t)i * 8, 8);
        if (account == local) return; /* named already */
    }
    for (uint32_t i = 0; i < p->packageCount && *count < MP_MAX_PACKAGES; i++)
    {
        uint32_t row = 0;
        if (!PayoutPackageRow(game, p->packages[i].id, &row)) continue;
        memcpy(result + MP_ACCOUNTS + 8 + (size_t)*count * 8, &local, 8);
        rows[1 + *count] = row;
        levels[1 + *count] = p->packages[i].level;
        progress[1 + *count] = p->packages[i].progress;
        rows[0] = levels[0] = progress[0] = ++*count;
    }
}

static void PayoutWrite(uintptr_t game, uint8_t* result, const Payout* p)
{
    memcpy(result + MP_XP, &p->experience, 4);
    PayoutItems(result, p);
    uint32_t multipliers = p->effect != 0;
    PayoutList(result, MP_EFFECTS)[0] = PayoutList(result, MP_FACTORS)[0] = multipliers;
    if (multipliers)
    {
        PayoutList(result, MP_EFFECTS)[1] = p->effect;
        memcpy(result + MP_FACTORS + 4, &p->factor, 4);
    }
    PayoutWeapons(game, result, p);
    Note("mission rewards: this player's own are shown: %u XP, %u requisition, %u medals, x%.2f, %u weapon(s)", p->experience, p->requisition, p->medals,
        multipliers ? p->factor : 1.0f, p->packageCount);
}

/* The game mode's result, or NULL without a game mode. */
static uint8_t* PayoutBlock(void)
{
    uintptr_t mode = 0;
    return SafeRead(g_payoutGame + MP_MODE, &mode, 8) || mode == 0 ? NULL : (uint8_t*)(mode + MP_BLOCK);
}

/* Whether the totals are still a player's: they are gone once this player left the host's session. */
static int PayoutTotalsThere(uintptr_t totals)
{
    uintptr_t players = 0;
    uint32_t count = 0;
    if (SafeRead(g_payoutGame + MP_PLAYERS, &players, 8) || players == 0 || SafeRead(players + MP_PLAYER_COUNT, &count, 4)) return 0;
    for (uint32_t i = 0; i < count && i < 256; i++)
    {
        uint64_t entry[2];
        if (SafeRead(players + MP_PLAYER_ENTRIES + (uintptr_t)i * 16, entry, 16)) return 0;
        if (entry[0] == totals && (uint32_t)entry[1] == MP_PLAYER_TOTALS) return 1;
    }
    return 0;
}

static void PayoutApplyDetour(uintptr_t totals, uint8_t* result)
{
    Payout p;
    HfSession session;
    char mission[40] = "";
    ApiSession(NULL, &session);
    int known = result != NULL && result == PayoutBlock() && SafeRead((uintptr_t)result, mission, 36) == 0;
    if (!known || session.role != HF_SESSION_JOINER || mission[0] == 0) { g_payoutOriginal(totals, result); return; }
    if (PayoutFor(mission, &p))
    {
        PayoutWrite(g_payoutGame, result, &p);
        g_payoutOriginal(totals, result);
        return;
    }
    if (g_tickState != 1) { g_payoutOriginal(totals, result); return; } /* nothing would let a held one go on */
    /* the line is on its way: the screen waits for the result while the byte says there is none */
    result[-(int)MP_READY] = 0;
    g_payoutHeld.totals = totals;
    g_payoutHeld.result = result;
    g_payoutHeld.since = GetTickCount64();
    memcpy(g_payoutHeld.mission, mission, sizeof mission);
}

/* On the game's thread, every update: a held result goes on once this player's numbers are here or the wait is over. It is
 * dropped, and nothing of it touched, when this player left meanwhile (the game mode or the totals are gone) or the block has
 * another mission by now (a new one began, and the game cleared it). */
static void PayoutTick(void)
{
    if (g_payoutHeld.result == NULL) return;
    Payout p;
    char mission[40] = "";
    uint8_t* result = g_payoutHeld.result;
    if (result != PayoutBlock() || !PayoutTotalsThere(g_payoutHeld.totals) || SafeRead((uintptr_t)result, mission, 36) || strcmp(mission, g_payoutHeld.mission))
    {
        g_payoutHeld.result = NULL;
        return;
    }
    int found = PayoutFor(mission, &p);
    if (!found && GetTickCount64() - g_payoutHeld.since < PAYOUT_WAIT_MS) return;
    g_payoutHeld.result = NULL;
    if (found) PayoutWrite(g_payoutGame, result, &p);
    else Note("mission rewards: this player's own did not come in %u ms; the host's are shown", PAYOUT_WAIT_MS);
    result[-(int)MP_READY] = 1;
    g_payoutOriginal(g_payoutHeld.totals, result);
}

static int PayoutPins(uintptr_t game)
{
    return PinMatches(game + MP_APPLY, kPayoutApplyPin, sizeof kPayoutApplyPin) && PinMatches(game + 0xB9E03Fu, kPayoutReadyPin, sizeof kPayoutReadyPin) &&
        PinMatches(game + 0xB9DD4Au, kPayoutBlockPin, sizeof kPayoutBlockPin) && PinMatches(game + 0xB9DCEBu, kPayoutPlayersPin, sizeof kPayoutPlayersPin) &&
        PinMatches(game + 0xB9DD22u, kPayoutPlayerPin, sizeof kPayoutPlayerPin) &&
        PinMatches(game + 0x1370EF3u, kPayoutXpPin, sizeof kPayoutXpPin) && PinMatches(game + 0x1371032u, kPayoutItemPin, sizeof kPayoutItemPin) &&
        PinMatches(game + 0x13710B1u, kPayoutRowPin, sizeof kPayoutRowPin) && PinMatches(game + 0x10400A6u, kPayoutTablePin, sizeof kPayoutTablePin);
}

static void InstallMissionPayout(void)
{
    if (g_payoutState) return;
    uintptr_t game = ApiModuleBase("game.dll", NULL);
    g_payoutState = -1;
    if (strcmp(g_build, "25480438") || !game) return;
    if (!PayoutPins(game)) { Note("mission rewards: a joiner sees the host's; the result's code does not match the reviewed build"); return; }
    g_payoutGame = game;
    if (LoaderHook("mission rewards", game + MP_APPLY, (void*)PayoutApplyDetour, (void**)&g_payoutOriginal)) { Note("mission rewards: a joiner sees the host's; the function could not be hooked"); return; }
    g_payoutState = 1;
}
