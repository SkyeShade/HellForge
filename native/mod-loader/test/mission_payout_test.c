/* A joiner's own mission rewards in place of the host's (mission_payout.c), on a fake game: the line before the result and
 * after it, no line at all, a new mission while one is held, a player who leaves while one is held, and a host's or a lone
 * player's result, which stays as it is. Included by stats_test.c. */
#define MP_TEST_MISSION "0f8fad5b-d9cb-469f-a165-70867728950e"
static int g_mpApplied;
static uint32_t g_mpXp;
static void MpOriginal(uintptr_t totals, uint8_t* result) { assert(totals == 77); memcpy(&g_mpXp, result + MP_XP, 4); g_mpApplied++; }

/* The host's result: 500 XP, 5 common samples, 900 requisition and 3 medals, x2, and the host's weapon. */
static void MpHostResult(uint8_t* result, const char* mission)
{
    const uint32_t xp = 500, ids[] = {3, 0xEDF6EAF5u, MP_REQUISITION, MP_MEDALS}, amounts[] = {3, 5, 900, 3}, effect[] = {1, 4122185694u}, one = 1, level = 9;
    const uint64_t host = 7001;
    const float factor = 2;
    memset(result, 0, 0x310);
    strcpy((char*)result, mission);
    memcpy(result + MP_XP, &xp, 4);
    memcpy(result + MP_ITEMS, ids, sizeof ids);
    memcpy(result + MP_AMOUNTS, amounts, sizeof amounts);
    memcpy(result + MP_EFFECTS, effect, sizeof effect);
    memcpy(result + MP_FACTORS, &one, 4);
    memcpy(result + MP_FACTORS + 4, &factor, 4);
    memcpy(result + MP_ACCOUNTS, &one, 4);
    memcpy(result + MP_ACCOUNTS + 8, &host, 8);
    memcpy(result + MP_ROWS, &one, 4);
    memcpy(result + MP_LEVELS, &one, 4);
    memcpy(result + MP_LEVELS + 4, &level, 4);
    memcpy(result + MP_PROGRESS, &one, 4);
    result[-(int)MP_READY] = 1; /* the message says it is there before it applies it */
}

static uint32_t MpAt(const uint8_t* result, uint32_t offset) { uint32_t v; memcpy(&v, result + offset, 4); return v; }

static int MpSend(const char* rest)
{
    char line[600], reply[600];
    snprintf(line, sizeof line, "payout\t7\t%s", rest);
    LiveRequest(line, reply, sizeof reply);
    return !strcmp(reply, "7\tok\tnow");
}

static void MissionPayoutFixture(void)
{
    uint8_t* game = (uint8_t*)calloc(1, MP_NETWORK + 8);
    uint8_t* network = (uint8_t*)calloc(1, MP_LOCAL_PEER + 8);
    uint8_t* mode = (uint8_t*)calloc(1, MP_BLOCK + 0x400);
    uint8_t* players = (uint8_t*)calloc(1, MP_PLAYER_ENTRIES + 0x40);
    uint8_t table[0x18] = {0}, rows[3 * MP_PACKAGE_ROW] = {0};
    assert(game != NULL && network != NULL && mode != NULL && players != NULL);
    uint8_t *result = mode + MP_BLOCK, *at = network;
    const uint64_t joiner = 7002;
    const uint32_t packages = 3;
    memcpy(network + MP_LOCAL_PEER, &joiner, 8);
    memcpy(game + MP_NETWORK, &at, 8);
    at = rows; memcpy(table + 8, &at, 8);
    memcpy(table + 0x10, &packages, 4);
    at = table; memcpy(game + MP_PACKAGES, &at, 8);
    for (uint32_t i = 0; i < packages; i++) { uint32_t row[2] = {1000 + i, i}; memcpy(rows + i * MP_PACKAGE_ROW, row, 8); }
    memcpy(game + MP_MODE, &mode, 8);
    memcpy(game + MP_PLAYERS, &players, 8);
    /* two entries: another kind's, then this player's totals */
    const uint32_t entries = 2;
    const uint64_t entry[4] = {77, 0x44, 77, MP_PLAYER_TOTALS};
    memcpy(players + MP_PLAYER_COUNT, &entries, 4);
    memcpy(players + MP_PLAYER_ENTRIES, entry, sizeof entry);
    PayoutApplyFn savedOriginal = g_payoutOriginal;
    uintptr_t savedGame = g_payoutGame;
    g_payoutGame = (uintptr_t)game;
    int savedTick = g_tickState;
    g_payoutOriginal = MpOriginal;
    g_tickState = 1;
    g_payoutNext = 0;
    memset(g_payouts, 0, sizeof g_payouts);

    /* malformed lines are refused */
    assert(!MpSend("short\t1\t2\t3\t0\t1\t-") && !MpSend(MP_TEST_MISSION "\t-1\t2\t3\t0\t1\t-") && !MpSend(MP_TEST_MISSION "\t1\t2\t3\t0\tnan\t-"));
    assert(!MpSend(MP_TEST_MISSION "\t1\t2\t3\t0\t1\t5:6") && !MpSend(MP_TEST_MISSION "\t99999999999\t2\t3\t0\t1\t-") && g_payouts[0].mission[0] == 0);

    /* the block with this player's numbers: samples kept, requisition and medals replaced, the multiplier, the weapon
     * added behind the host's; a package the game does not know is left out */
    Payout p;
    assert(MpSend(MP_TEST_MISSION "\t1200\t4400\t12\t1155577500\t2.5\t1002:4:350,99:1:1") && PayoutFor(MP_TEST_MISSION, &p));
    MpHostResult(result, MP_TEST_MISSION);
    PayoutWrite((uintptr_t)game, result, &p);
    assert(MpAt(result, MP_XP) == 1200 && MpAt(result, MP_ITEMS) == 3 && MpAt(result, MP_AMOUNTS) == 3);
    assert(MpAt(result, MP_ITEMS + 4) == 0xEDF6EAF5u && MpAt(result, MP_AMOUNTS + 4) == 5);
    assert(MpAt(result, MP_ITEMS + 8) == MP_REQUISITION && MpAt(result, MP_AMOUNTS + 8) == 4400 && MpAt(result, MP_ITEMS + 12) == MP_MEDALS && MpAt(result, MP_AMOUNTS + 12) == 12);
    float factor = 0;
    memcpy(&factor, result + MP_FACTORS + 4, 4);
    assert(MpAt(result, MP_EFFECTS) == 1 && MpAt(result, MP_EFFECTS + 4) == 1155577500u && MpAt(result, MP_FACTORS) == 1 && factor == 2.5f);
    uint64_t account = 0;
    memcpy(&account, result + MP_ACCOUNTS + 16, 8);
    assert(MpAt(result, MP_ACCOUNTS) == 2 && account == 7002 && MpAt(result, MP_ROWS) == 2 && MpAt(result, MP_ROWS + 8) == 2 &&
        MpAt(result, MP_LEVELS + 4) == 9 && MpAt(result, MP_LEVELS + 8) == 4 && MpAt(result, MP_PROGRESS + 8) == 350);
    PayoutWrite((uintptr_t)game, result, &p);
    assert(MpAt(result, MP_ACCOUNTS) == 2 && MpAt(result, MP_ITEMS) == 3); /* written twice, the same */
    /* a lost mission at x1: no multiplier, no medals, no requisition */
    p.effect = p.requisition = p.medals = p.packageCount = 0;
    MpHostResult(result, MP_TEST_MISSION);
    PayoutWrite((uintptr_t)game, result, &p);
    assert(MpAt(result, MP_EFFECTS) == 0 && MpAt(result, MP_FACTORS) == 0 && MpAt(result, MP_ITEMS) == 1 && MpAt(result, MP_ITEMS + 4) == 0xEDF6EAF5u && MpAt(result, MP_ACCOUNTS) == 1);

    /* a host's result, and a lone player's, pass as they are */
    SetSession(HF_SESSION_HOST, HF_STATS_OWN, "");
    MpHostResult(result, MP_TEST_MISSION);
    PayoutApplyDetour(77, result);
    assert(g_mpApplied == 1 && g_mpXp == 500 && result[-(int)MP_READY] == 1 && g_payoutHeld.result == NULL);
    /* a joiner's whose line came first goes on at once */
    SetSession(HF_SESSION_JOINER, HF_STATS_OWN, "infinity");
    PayoutApplyDetour(77, result);
    assert(g_mpApplied == 2 && g_mpXp == 1200 && result[-(int)MP_READY] == 1);
    /* one whose line comes later waits for it, and is not there until then */
    const char* second = "1f8fad5b-d9cb-469f-a165-70867728950e";
    MpHostResult(result, second);
    PayoutApplyDetour(77, result);
    PayoutTick();
    assert(g_mpApplied == 2 && result[-(int)MP_READY] == 0);
    assert(MpSend("1f8fad5b-d9cb-469f-a165-70867728950e\t640\t0\t0\t0\t1\t-"));
    PayoutTick();
    assert(g_mpApplied == 3 && g_mpXp == 640 && result[-(int)MP_READY] == 1);
    PayoutTick();
    assert(g_mpApplied == 3);
    /* no line: the host's go on after the wait */
    MpHostResult(result, "2f8fad5b-d9cb-469f-a165-70867728950e");
    PayoutApplyDetour(77, result);
    g_payoutHeld.since -= PAYOUT_WAIT_MS;
    PayoutTick();
    assert(g_mpApplied == 4 && g_mpXp == 500 && result[-(int)MP_READY] == 1);
    /* a new mission began while one was held: the game cleared the block, and nothing is applied */
    MpHostResult(result, "3f8fad5b-d9cb-469f-a165-70867728950e");
    PayoutApplyDetour(77, result);
    memset(result, 0, 0x310);
    g_payoutHeld.since -= PAYOUT_WAIT_MS;
    PayoutTick();
    assert(g_mpApplied == 4 && result[-(int)MP_READY] == 0 && g_payoutHeld.result == NULL);
    /* the player left while one was held: his totals are gone, or the game mode is; the block is not written */
    for (int gone = 0; gone < 2; gone++)
    {
        const uint32_t none = 0;
        const uintptr_t nowhere = 0;
        MpHostResult(result, gone ? "5f8fad5b-d9cb-469f-a165-70867728950e" : "6f8fad5b-d9cb-469f-a165-70867728950e");
        PayoutApplyDetour(77, result);
        assert(g_payoutHeld.result == result);
        assert(MpSend(gone ? "5f8fad5b-d9cb-469f-a165-70867728950e\t640\t0\t0\t0\t1\t-" : "6f8fad5b-d9cb-469f-a165-70867728950e\t640\t0\t0\t0\t1\t-"));
        if (gone) memcpy(game + MP_MODE, &nowhere, 8);
        else memcpy(players + MP_PLAYER_COUNT, &none, 4);
        PayoutTick();
        assert(g_mpApplied == 4 && g_payoutHeld.result == NULL && MpAt(result, MP_XP) == 500 && result[-(int)MP_READY] == 0);
        memcpy(game + MP_MODE, &mode, 8);
        memcpy(players + MP_PLAYER_COUNT, &entries, 4);
    }
    /* a result that is not the game mode's passes as it is */
    static uint8_t other[0x400];
    MpHostResult(other + 0x20, "7f8fad5b-d9cb-469f-a165-70867728950e");
    PayoutApplyDetour(77, other + 0x20);
    assert(g_mpApplied == 5 && g_mpXp == 500 && g_payoutHeld.result == NULL && other[0x20 - MP_READY] == 1);
    /* without the game thread's update nothing is held */
    g_tickState = 0;
    MpHostResult(result, "4f8fad5b-d9cb-469f-a165-70867728950e");
    PayoutApplyDetour(77, result);
    assert(g_mpApplied == 6 && g_mpXp == 500);

    SetSession(HF_SESSION_SOLO, HF_STATS_OWN, "");
    g_payoutOriginal = savedOriginal;
    g_payoutGame = savedGame;
    g_tickState = savedTick;
    memset(g_payouts, 0, sizeof g_payouts);
    g_payoutNext = 0;
    free(mode);
    free(players);
    free(network);
    free(game);
}
