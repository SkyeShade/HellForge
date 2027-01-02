/* A launch's player records (launch_records.c): what each game says its player carries, a record that is missing, names
 * other weapons or is not synced asked for again (over the channel too from the third time), the launch check held until
 * they are right and no longer than LR_HOLD_MS and LR_TOTAL_MS, never overruled, a late record loaded, a game that says
 * nothing left alone, the message in parts put together, and the host filing a record under the machine that sent it.
 * Included by stats_test.c. */

#define LR_TEST_HOST 0x0110000100000001ull
#define LR_TEST_FRIEND 0x01100001000000A0ull
#define LR_TEST_THIRD 0x01100001000000A1ull
#define LR_TEST_WRONG 0x0110000112345678ull

static uint8_t* g_lrTestGame;
static uint8_t g_lrTestNetwork[0x17000], g_lrTestRecords[0x2D480], g_lrTestManager[0xAC240];
static uint64_t g_lrTestNow;
static uint8_t g_lrTestSynced;
static int g_lrTestSent, g_lrTestOwn, g_lrTestDispatched, g_lrTestLoaded;
static uint64_t g_lrTestOwnTo, g_lrTestFiled;
static uintptr_t g_lrTestLoadedRecord;
static uint32_t g_lrTestLoadedFor;

static uint64_t LrTestClock(void) { return g_lrTestNow; }
static uint8_t LrTestCheck(void) { return g_lrTestSynced; }
static void LrTestSend(uint32_t hash, uint64_t target, const HfRpcArg* args, uint32_t entries) { (void)hash; (void)target; (void)args; (void)entries; g_lrTestSent++; }
static void LrTestLoad(uintptr_t record, uint32_t what, uint8_t ack, uint64_t ackTo, uint32_t none)
{
    assert(what == 2 && ack == 0 && ackTo == 0 && none == 0xFFFFFFFFu);
    g_lrTestLoaded++;
    g_lrTestLoadedRecord = record;
    memcpy(&g_lrTestLoadedFor, (void*)(record + LR_LOADED_FOR), 4);
    memcpy((void*)(record + LR_LOADED), (void*)(record + LR_LOADOUT), LR_LOADOUT_BYTES); /* as the game does */
    ((uint8_t*)record)[LR_WANTED] = 1;
    ((uint8_t*)record)[LR_READY] = 0;
}

static uint8_t* LrTestRecord(int i) { return g_lrTestRecords + i * LR_RECORD; }
static void LrTestSet(int i, uint64_t id, uint32_t primary, int synced)
{
    uint8_t* r = LrTestRecord(i);
    uint32_t weapon[3] = {primary, 0x22, 0x33}, four = 4;
    memcpy(r, &id, 8);
    r[LR_SYNCED] = (uint8_t)synced;
    for (int k = 0; k < 3; k++) memcpy(r + LR_LOADOUT + k * LR_WEAPON, &weapon[k], 4);
    memcpy(r + LR_LOADOUT + LR_STRATAGEM_COUNT, &four, 4);
    for (uint32_t k = 0; k < 4; k++) { uint32_t s = 0x100 + k; memcpy(r + LR_LOADOUT + LR_STRATAGEMS + k * LR_STRATAGEM, &s, 4); }
}
static void LrTestCount(uint32_t n) { memcpy(g_lrTestRecords + LR_COUNT, &n, 4); }
static void LrTestState(uint32_t state) { memcpy(g_lrTestManager + 0xAC21C, &state, 4); }

/* The record's message as the game lists it: every argument its declaration names, each array with two elements. */
static uint32_t LrTestList(HfRpcArg* list, uint64_t* values, uint64_t id)
{
    const SdkRpc* rpc = RpcFind(LR_RPC);
    uint32_t n = 0;
    for (uint32_t i = 0; i < rpc->count; i++)
    {
        const SdkRpcArg* d = &kSdkRpcArgs[rpc->first + i];
        if (d->kind != HF_RPC_KIND_ARRAY) { values[n] = 0; list[n] = (HfRpcArg){d->kind, d->kind == HF_RPC_KIND_U64 ? 8u : 4u, &values[n]}; n++; continue; }
        list[n++] = (HfRpcArg){HF_RPC_KIND_ARRAY, 0, (const void*)(uintptr_t)2};
        for (int k = 0; k < 2; k++, n++) { values[n] = 1000 + n; if (d->element == HF_RPC_KIND_BOOL) values[n] = 1; list[n] = (HfRpcArg){d->element, d->element == HF_RPC_KIND_U64 ? 8u : 4u, &values[n]}; }
    }
    values[0] = id;
    return n;
}

/* The game's "send this player's record": through RpcSend, with the count of arguments the game gives. */
static void LrTestSendOwn(void* unused, uint64_t to, const uint8_t* loadout, uint8_t synced)
{
    static HfRpcArg list[LR_ENTRIES];
    static uint64_t values[LR_ENTRIES];
    assert(unused == NULL && synced == 1 && !memcmp(loadout, LrTestRecord(0) + LR_LOADOUT, LR_LOADOUT_BYTES));
    LrTestList(list, values, LR_TEST_HOST);
    g_lrTestOwn++;
    g_lrTestOwnTo = to;
    LrSendDetour(LR_RPC, to, list, RpcFind(LR_RPC)->count);
}

/* The game's receiver: the record filed under the id the message names, in the second place. */
static void LrTestDispatch(uint64_t sender, uint32_t hash, uint32_t index, const HfRpcArg* args, uint32_t entries)
{
    (void)sender; (void)entries;
    assert(hash == LR_RPC && kSdkRpcs[index].hash == LR_RPC);
    g_lrTestDispatched++;
    memcpy(&g_lrTestFiled, args[0].value, 8);
    LrTestSet(1, g_lrTestFiled, 0x11, 1);
    LrTestCount(2);
}

static void LrTestTicks(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 50) { g_lrTestNow += 50; LaunchRecordsTick(); } }

static void LrTestOut(void) { AcquireSRWLockExclusive(&g_liveOutLock); g_liveOut[g_liveOutUsed] = 0; ReleaseSRWLockExclusive(&g_liveOutLock); }
static void LrTestClear(void) { AcquireSRWLockExclusive(&g_liveOutLock); g_liveOutUsed = 0; g_liveOut[0] = 0; ReleaseSRWLockExclusive(&g_liveOutLock); }
static int LrTestLines(const char* prefix)
{
    int n = 0;
    LrTestOut();
    for (const char* at = g_liveOut; (at = strstr(at, prefix)) != NULL; at++) n++;
    return n;
}

/* A channel line of another player's, as the backend brings it. */
static void LrTestMessage(uint64_t from, uint8_t op, uint8_t part, uint8_t parts, uint32_t number, const void* body, uint32_t bytes)
{
    static char line[4096], hex[HF_MESSAGE_MAX * 2 + 1];
    char reply[512];
    uint8_t data[HF_MESSAGE_MAX];
    LrHead head = {LR_WIRE, op, part, parts, number};
    memcpy(data, &head, sizeof head);
    if (bytes) memcpy(data + sizeof head, body, bytes);
    ChannelHex(data, (uint32_t)sizeof head + bytes, hex);
    snprintf(line, sizeof line, "message\t70\t" LR_CHANNEL "\t%llx\t%s", (unsigned long long)from, hex);
    LiveRequest(line, reply, sizeof reply);
    assert(!strcmp(reply, "70\tok\tnow"));
}
static void LrTestSays(uint64_t from, uint32_t primary)
{
    LrCarried c = {{primary, 0x22, 0x33}, 4, {0x103, 0x102, 0x101, 0x100}};
    LrTestMessage(from, LR_SAY, 0, 1, 0, &c, sizeof c);
}

/* A launch of the host with one friend, who has said what they carry (0x11). */
static void LrTestLaunch(void)
{
    static HfRpcArg list[LR_ENTRIES];
    static uint64_t values[LR_ENTRIES];
    LrForget();
    LrTestClear();
    LrTestState(HF_STATE_SHIP);
    g_lrTestSynced = 1;
    g_lrTestOwn = g_lrTestDispatched = g_lrTestLoaded = 0;
    g_lrTestNow += 200000;
    LrTestList(list, values, LR_TEST_HOST);
    LrSendDetour(LR_RPC, RPC_TO_OTHERS, list, RpcFind(LR_RPC)->count);
    assert(g_lrAt == g_lrTestNow);
    LrTestSays(LR_TEST_FRIEND, 0x11);
}

static void LaunchRecordsFixture(void)
{
    static HfRpcArg list[LR_ENTRIES];
    static uint64_t values[LR_ENTRIES];
    uintptr_t pointer;
    uint64_t ids[3] = {LR_TEST_HOST, LR_TEST_FRIEND, LR_TEST_THIRD}, self = LR_TEST_HOST;
    uint32_t two = 2;
    int tick = g_tickState, rpc = g_rpcState, connected = g_liveConnected;
    RpcDispatchFn dispatch = g_rpcDispatch;
    size_t used = g_liveOutUsed;

    g_lrTestGame = VirtualAlloc(NULL, 0x3480000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    assert(g_lrTestGame != NULL);
    pointer = (uintptr_t)g_lrTestRecords; memcpy(g_lrTestGame + LR_HISTORY, &pointer, 8);
    pointer = (uintptr_t)g_lrTestNetwork; memcpy(g_lrTestGame + RPC_LOCAL_USER, &pointer, 8);
    pointer = (uintptr_t)g_lrTestManager; memcpy(g_lrTestGame + 0x3326340u, &pointer, 8);
    memcpy(g_lrTestNetwork + RPC_LOCAL_PEER, &self, 8);
    memcpy(g_lrTestNetwork + RPC_HOST_PEER, &self, 8);
    memcpy(g_lrTestNetwork + LR_PLAYER_COUNT, &two, 4);
    for (int i = 0; i < 3; i++) { memcpy(g_lrTestNetwork + LR_PLAYERS + i * LR_PLAYER, &ids[i], 8); g_lrTestNetwork[LR_PLAYERS + i * LR_PLAYER + 0x19] = 1; }
    g_lrGame = (uintptr_t)g_lrTestGame;
    g_lrState = g_tickState = g_rpcState = 1;
    g_lrClock = LrTestClock;
    g_lrCheckNext = LrTestCheck; g_lrSendNext = LrTestSend; g_lrSendOwn = LrTestSendOwn; g_lrLoadOne = LrTestLoad;
    g_rpcDispatch = LrTestDispatch;
    AcquireSRWLockExclusive(&g_liveOutLock); g_liveConnected = 1; g_liveOutUsed = 0; ReleaseSRWLockExclusive(&g_liveOutLock);
    SetSession(HF_SESSION_HOST, HF_STATS_OWN, "");
    LrTestSet(0, LR_TEST_HOST, 0x10, 1);
    char ask[96];
    snprintf(ask, sizeof ask, "send\t" LR_CHANNEL "\t%016llx\t0102", (unsigned long long)LR_TEST_FRIEND);

    /* all right: said once a second to everyone from a second after the launch, nothing asked for, nothing held */
    LrTestCount(2); LrTestSet(1, LR_TEST_FRIEND, 0x11, 1);
    LrTestLaunch();
    LrTestTicks(900);
    assert(LrTestLines("\tall\t") == 0);
    LrTestTicks(3000);
    assert(LrTestLines("send\t" LR_CHANNEL "\tall\t0101") == 3 && LrTestLines(ask) == 0);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 1 && g_lrPassed);

    /* missing: asked for once a second, the channel too from the third time on; the check holds, and lets go once it came */
    LrTestCount(1);
    LrTestLaunch();
    LrTestTicks(1200);
    assert(LrTestLines(ask) == 1);
    LrTestTicks(1000);
    char backup[128];
    snprintf(backup, sizeof backup, "%s01", ask);
    assert(LrTestLines(ask) == 2 && LrTestLines(backup) == 0);
    LrTestTicks(1000);
    assert(LrTestLines(ask) == 3 && LrTestLines(backup) == 1);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 0);
    /* it comes over the channel, in two parts, the second first; it names another id and is filed under its sender's */
    LrTestList(list, values, LR_TEST_WRONG);
    static uint8_t packed[LR_PARTS * LR_PART];
    uint32_t bytes = LrPack(list, packed, sizeof packed);
    assert(bytes > 200);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 1, 2, 9, packed + 100, bytes - 100);
    LrTestTicks(50);
    assert(g_lrTestDispatched == 0);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 2, 9, packed, 100);
    LrTestTicks(50);
    assert(g_lrTestDispatched == 1 && g_lrTestFiled == LR_TEST_FRIEND);
    assert(LrCheckDetour() == 1 && g_lrPassed && g_lrTestLoaded == 0);

    /* one nobody asked for, a part too many and a list that is not the message's are refused */
    LrTestLaunch();
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 1, 10, packed, bytes);
    LrTestTicks(50);
    assert(g_lrTestDispatched == 0);
    LrTestCount(1);
    LrTestTicks(1200);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 1, 10, packed, bytes); /* asked for, but not over the channel yet */
    LrTestTicks(50);
    assert(g_lrTestDispatched == 0);
    LrTestTicks(2000);
    assert(LrTestLines(backup) == 1);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, LR_PARTS, LR_PARTS + 1, 11, packed, 100);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 1, 12, packed, bytes - 6);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 1, 13, packed + 1, 100);
    LrTestTicks(50);
    assert(g_lrTestDispatched == 0);

    /* a message older than the one in hand, or than the one handed over last, is dropped */
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 2, 21, packed, 100);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 1, 20, packed, bytes);
    LrTestTicks(50);
    assert(g_lrTestDispatched == 0);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 1, 2, 21, packed + 100, bytes - 100);
    LrTestTicks(50);
    assert(g_lrTestDispatched == 1);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 1, 21, packed, bytes);
    LrTestMessage(LR_TEST_FRIEND, LR_GIVE, 0, 1, 19, packed, bytes);
    LrTestTicks(50);
    assert(g_lrTestDispatched == 1);

    /* a player the host has not announced yet, whom the game's own check passes over: checked all the same */
    g_lrTestNetwork[LR_PLAYERS + LR_PLAYER + 0x19] = 0;
    LrTestCount(1);
    LrTestLaunch();
    LrTestTicks(1200);
    assert(LrTestLines(ask) == 1);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 0);
    g_lrTestNetwork[LR_PLAYERS + LR_PLAYER + 0x19] = 1;

    /* two copies of a record before anything was asked for confirm nothing */
    LrTestCount(2); LrTestSet(1, LR_TEST_FRIEND, 0x99, 1);
    LrTestLaunch();
    LrTestTicks(100);
    LrTestList(list, values, LR_TEST_FRIEND);
    for (int i = 0; i < 2; i++) LaunchRecordsReceived(LR_TEST_FRIEND, list, LR_ENTRIES);
    LrTestTicks(1200);
    assert(LrTestLines(ask) == 1);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 0);

    /* other weapons: held no longer than LR_HOLD_MS, then let through; the record that comes after is loaded, anew when
     * others were loaded for it */
    LrTestCount(2); LrTestSet(1, LR_TEST_FRIEND, 0x99, 1);
    LrTestLaunch();
    LrTestTicks(7000);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 0);
    LrTestTicks(LR_HOLD_MS - 100);
    assert(LrCheckDetour() == 0);
    LrTestTicks(100);
    assert(LrCheckDetour() == 1 && g_lrPassed && g_lrTestLoaded == 0);
    uint32_t loaded[3] = {0x99, 0x22, 0x33}, mission = 2;
    LrTestRecord(1)[LR_WANTED] = 1;
    memcpy(LrTestRecord(1) + LR_LOADED_FOR, &mission, 4);
    for (int k = 0; k < 3; k++) memcpy(LrTestRecord(1) + LR_LOADED + k * LR_WEAPON, &loaded[k], 4);
    LrTestTicks(2000);
    assert(g_lrTestLoaded == 0); /* still the wrong one */
    LrTestSet(1, LR_TEST_FRIEND, 0x11, 1);
    LrTestRecord(1)[LR_READY] = 0;
    LrTestTicks(1000);
    assert(g_lrTestLoaded == 0); /* the wrong ones are still on their way */
    LrTestRecord(1)[LR_READY] = 1;
    LrTestTicks(200);
    assert(g_lrTestLoaded == 1 && g_lrTestLoadedRecord == (uintptr_t)LrTestRecord(1) && g_lrTestLoadedFor == 0);
    LrTestTicks(2000);
    assert(g_lrTestLoaded == 1);
    LrTestRecord(1)[LR_WANTED] = 0;

    /* and no longer than LR_TOTAL_MS from the launch */
    LrTestCount(1);
    LrTestLaunch();
    LrTestTicks(25000);
    LrTestSays(LR_TEST_FRIEND, 0x11);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 0);
    LrTestTicks(LR_TOTAL_MS - 25000 - 100);
    assert(LrCheckDetour() == 0);
    LrTestTicks(100);
    assert(LrCheckDetour() == 1);

    /* not synced: asked for after LR_UNSYNCED_MS only, and the game's own "no" stands whatever the time */
    LrTestCount(2); LrTestSet(1, LR_TEST_FRIEND, 0x11, 0);
    LrTestLaunch();
    LrTestTicks(LR_UNSYNCED_MS - 100);
    assert(LrTestLines(ask) == 0);
    LrTestTicks(300);
    assert(LrTestLines(ask) == 1);
    LrTestState(HF_STATE_PREPARE_MISSION);
    g_lrTestSynced = 0;
    LrTestTicks(40000);
    assert(LrCheckDetour() == 0 && !g_lrPassed);

    /* their game sent the same weapons twice after being asked: taken as they are */
    LrTestSet(1, LR_TEST_FRIEND, 0x99, 1);
    LrTestLaunch();
    LrTestTicks(1200);
    LrTestList(list, values, LR_TEST_FRIEND);
    for (int i = 0; i < 2; i++) { LaunchRecordsReceived(LR_TEST_FRIEND, list, LR_ENTRIES); LrTestTicks(100); }
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 1);

    /* two records that differ from each other too: neither is taken, until one comes twice in a row */
    LrTestSet(1, LR_TEST_FRIEND, 0x99, 1);
    LrTestLaunch();
    LrTestTicks(1200);
    LrTestState(HF_STATE_PREPARE_MISSION);
    LaunchRecordsReceived(LR_TEST_FRIEND, list, LR_ENTRIES);
    LrTestTicks(100);
    LrTestSet(1, LR_TEST_FRIEND, 0x88, 1);
    LaunchRecordsReceived(LR_TEST_FRIEND, list, LR_ENTRIES);
    LrTestTicks(100);
    assert(LrCheckDetour() == 0);
    LaunchRecordsReceived(LR_TEST_FRIEND, list, LR_ENTRIES);
    LrTestTicks(100);
    assert(LrPersonOf(LR_TEST_FRIEND, 0)->accepted); /* 0x88 twice: taken, before the advertisement changes (B208) */
    /* they say other weapons now: the record is wrong again */
    LrTestSays(LR_TEST_FRIEND, 0x77);
    LrTestTicks(100);
    assert(LrCheckDetour() == 0);
    for (int i = 0; i < 2; i++) { LaunchRecordsReceived(LR_TEST_FRIEND, list, LR_ENTRIES); LrTestTicks(100); }
    assert(LrCheckDetour() == 1);

    /* once a record is taken, a later switch to other weapons with no new SAY drops acceptance: the new weapons must
     * earn it again, they are not carried on the acceptance the old ones won (checked on the person, so the launch is
     * never passed and judging keeps running) */
    LrTestSet(1, LR_TEST_FRIEND, 0x99, 1);
    LrTestLaunch();
    LrTestTicks(1200);
    LrTestList(list, values, LR_TEST_FRIEND);
    for (int i = 0; i < 2; i++) { LaunchRecordsReceived(LR_TEST_FRIEND, list, LR_ENTRIES); LrTestTicks(100); }
    assert(LrPersonOf(LR_TEST_FRIEND, 0)->accepted); /* 0x99 twice, differing from the SAY: taken as it is */
    LrTestSet(1, LR_TEST_FRIEND, 0x44, 1); /* the record carries a third weapon now, with no new SAY and no judge tick before the gate runs */
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 0 && !LrPersonOf(LR_TEST_FRIEND, 0)->accepted); /* the gate itself re-checks: it holds and drops the stale approval, not only LrJudge */
    for (int i = 0; i < 2; i++) { LaunchRecordsReceived(LR_TEST_FRIEND, list, LR_ENTRIES); LrTestTicks(100); }
    assert(LrPersonOf(LR_TEST_FRIEND, 0)->accepted); /* 0x44 twice in a row: earned again */

    /* other stratagems: asked for once, nothing waits */
    LrTestSet(1, LR_TEST_FRIEND, 0x11, 1);
    LrTestRecord(1)[LR_LOADOUT + LR_STRATAGEMS] = 0x77;
    LrTestLaunch();
    LrTestTicks(5000);
    assert(LrTestLines(ask) == 1);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 1);

    /* a launch nothing was seen of: the check's first question starts it, with what was said a moment ago */
    LrForget();
    LrTestCount(1);
    LrTestState(HF_STATE_SHIP);
    LrTestSays(LR_TEST_FRIEND, 0x11);
    LrTestTicks(50);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrCheckDetour() == 0 && g_lrAt == g_lrTestNow);

    /* a player whose game says nothing, and no session: the game's own answer */
    LrForget();
    LrTestClear();
    g_lrTestNow += 200000;
    LrSendDetour(LR_RPC, RPC_TO_OTHERS, list, RpcFind(LR_RPC)->count);
    LrTestState(HF_STATE_SHIP);
    LrTestTicks(5000);
    LrTestState(HF_STATE_PREPARE_MISSION);
    assert(LrTestLines(ask) == 0 && LrCheckDetour() == 1);
    LrTestLaunch();
    SetSession(HF_SESSION_SOLO, HF_STATS_OWN, "");
    LrTestTicks(100);
    assert(LrCheckDetour() == 1 && g_lrAt == 0);
    SetSession(HF_SESSION_HOST, HF_STATS_OWN, "");

    /* a flood of messages: what does not fit is lost, and said */
    LrTestLaunch();
    for (uint32_t i = 0; i < LR_INBOX + 5; i++) LrTestSays(LR_TEST_FRIEND, 0x11);
    assert(g_lrInboxCount == LR_INBOX && g_lrInboxLost == 6);
    LrTestTicks(50);
    assert(g_lrInboxCount == 0 && g_lrInboxLost == 0);

    /* away from a launch of this player's own nobody gets their record */
    LrForget();
    LrTestMessage(LR_TEST_FRIEND, LR_ASK, 0, 1, 0, NULL, 0);
    g_lrTestOwn = 0;
    LrTestTicks(50);
    assert(g_lrTestOwn == 0);

    /* asked for this player's: sent again to who asked; over the channel only when they say so, whole and as it was sent */
    LrTestLaunch();
    LrTestMessage(LR_TEST_FRIEND, LR_ASK, 0, 1, 0, NULL, 0);
    LrTestTicks(50);
    char give[96];
    snprintf(give, sizeof give, "send\t" LR_CHANNEL "\t%016llx\t0103", (unsigned long long)LR_TEST_FRIEND);
    assert(g_lrTestOwn == 1 && g_lrTestOwnTo == LR_TEST_FRIEND && LrTestLines(give) == 0);
    LrTestMessage(LR_TEST_FRIEND, LR_ASK, 1, 1, 0, NULL, 0);
    LrTestTicks(50);
    assert(g_lrTestOwn == 1); /* too soon */
    LrTestTicks(600);
    LrTestMessage(LR_TEST_FRIEND, LR_ASK, 1, 1, 0, NULL, 0);
    LrTestTicks(50);
    LrTestList(list, values, LR_TEST_HOST);
    bytes = LrPack(list, packed, sizeof packed);
    assert(g_lrTestOwn == 2 && LrTestLines(give) == (int)((bytes + LR_PART - 1) / LR_PART));

    /* the host files a record under its sender; a joined game leaves the ones its host passes on as they are */
    LrTestList(list, values, LR_TEST_WRONG);
    uint32_t entries = LrEntries(list, LR_ENTRIES);
    const HfRpcArg* filed = LaunchRecordsReceived(LR_TEST_FRIEND, list, entries);
    assert(filed != list && *(const uint64_t*)filed[0].value == LR_TEST_FRIEND && !memcmp(filed + 1, list + 1, (entries - 1) * sizeof *list));
    assert(*(const uint64_t*)list[0].value == LR_TEST_WRONG);
    assert(LrEntries(list, entries - 1) == 0 && LaunchRecordsReceived(LR_TEST_FRIEND, list, entries - 1) == list); /* cut short */
    LrTestList(list, values, LR_TEST_FRIEND);
    assert(LaunchRecordsReceived(LR_TEST_FRIEND, list, entries) == list);
    uint64_t other = LR_TEST_THIRD;
    memcpy(g_lrTestNetwork + RPC_HOST_PEER, &other, 8);
    assert(LaunchRecordsReceived(LR_TEST_THIRD, list, entries) == list);
    list[1].kind = HF_RPC_KIND_FLOAT; /* not the message's list */
    memcpy(g_lrTestNetwork + RPC_HOST_PEER, &self, 8);
    assert(LrEntries(list, LR_ENTRIES) == 0 && LaunchRecordsReceived(LR_TEST_THIRD, list, entries) == list);

    LrForget();
    g_lrState = 0; g_lrGame = 0; g_lrClock = NULL; g_lrInboxCount = 0;
    g_lrCheckNext = NULL; g_lrSendNext = NULL; g_lrSendOwn = NULL; g_lrLoadOne = NULL;
    g_rpcDispatch = dispatch; g_tickState = tick; g_rpcState = rpc;
    AcquireSRWLockExclusive(&g_liveOutLock); g_liveConnected = connected; g_liveOutUsed = used; ReleaseSRWLockExclusive(&g_liveOutLock);
    SetSession(HF_SESSION_SOLO, HF_STATS_OWN, "");
    VirtualFree(g_lrTestGame, 0, MEM_RELEASE);
    printf("PASS launch records: said, asked for, over the channel, held and let through in time, loaded late, filed under its sender\n");
}
