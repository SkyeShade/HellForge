using System.Net.Http.Json;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;

static class MissionSelectionTests
{
    const int Era = 390605646, Air = 1255258576, Broadcast = 1722699279;
    const uint BroadcastDefinition = 1503771133, BroadcastObjective = 1895825409, OptionalObjective = 0x71000005;
    const long OpSeed = 4500017;
    const uint Common = 0xEDF6EAF5, Rare = 0xB1ED1C41, Super = 0xDAC0E9DB, Forge = PaidContentSet.ForgeCreditsWallet;
    const uint Medals = MissionService.MedalsMixId, Requisition = MissionService.RequisitionMixId;
    static readonly uint[] Currency = [Requisition, Medals, Forge, Common, Rare, Super];
    const string ExampleSeed = "f3fb5deebd23f97b279d04011f43e0c8d5003621037ec6ffee01890da150010205359da6d95501d50301020800000300010000";

    static string Seed(string token) => ExampleSeed[..52] + token + ExampleSeed[60..];

    public static async Task Run(string root, Action<bool, string> check)
    {
        var dir = Directory.CreateDirectory(Path.Combine(root, "mission-selection")).FullName;
        var rules = Path.Combine(dir, "rules.json");
        File.WriteAllText(rules, """
            {"format":1,"mod:mission-stats":{
                "3:390605646:3":{"mission_limit_seconds":765.5,"xp":123,"medals":0,"requisition":16,"forge_credits":5,"common_samples":7,"rare_samples":0,"super_samples":1},
                "3:1255258576:3":{"extraction_seconds":27,"xp":0,"medals":14},
                "3:390605646:1":{"mission_limit_seconds":720,"xp":81},
                "3:390605646:10":{"mission_limit_seconds":1200,"xp":101},
                "3:390605646:11":{"mission_limit_seconds":842,"extraction_seconds":13,"xp":111},
                "3:1722699279:1":{"xp":123},
                "3:1722699279:2":{"xp":0},
                "3:1255258576:5":{"xp":123},
                "3:3657147869:1":{"xp":123},
                "3:2840909738:11":{"extraction_seconds":17,"medals":18,"xp":333},
                "3:1719143516:11":{"extraction_seconds":16,"medals":29},
                "3:158061641:3":{"xp":123}
            },"mod:mission-objective-xp":{
                "1845989448:3":{"primary":123},"1845989448:10":{"primary":101},
                "1093106790:3":{"primary":0},"4231930002:5":{"primary":123},
                "1503771133:1":{"primary":123},"1503771133:2":{"primary":0},
                "29770413:1":{"primary":123},"2301501270:3":{"primary":123}
            },"mod:operation-stats":{
                "3:3":{"xp":25,"requisition":70,"medals":3,"forge_credits":7,"common_samples":4,"rare_samples":0,"super_samples":2}
            }}
            """);
        var sandbox = Path.Combine(dir, "sandbox-stats");
        var authority = MissionRoleSnapshotFixture.Create(sandbox);
        MissionRoleSnapshotFixture.Publish(authority);
        using var profile = ProfileStore.Open(null);
        await using var app = LocalBackend.Create(new BackendSettings(0, dir, LoginMode.LocalSession)
        {
            StartupFixtures = true, ObserveCountdown = true, Profile = profile, MissionStatsPath = rules, SandboxStatsDirectory = sandbox, VerifiedGameBuild = "25480438",
            MissionRoleAuthority = authority,
            MissionDefinitionTitles = new Dictionary<(int Faction, uint Token), uint>
            {
                [(3, 0x6e079048)] = Era, [(3, 0x41277c66)] = Air, [(3, BroadcastDefinition)] = Broadcast, [(3, 4231930002)] = Air,
                [(3, 29770413)] = 3657147869, [(3, 2301501270)] = 158061641, [(3, 2292328715)] = 1719143516
            }
        });
        await app.StartAsync();
        using var client = new HttpClient(new HttpClientHandler { UseProxy = false }) { BaseAddress = new Uri(app.Urls.Single()) };

        async Task<JsonNode> Post(string route, string body)
        {
            using var response = await client.PostAsync("/Operation/" + route, new StringContent(body, Encoding.UTF8, "application/json"));
            response.EnsureSuccessStatusCode();
            return (await response.Content.ReadFromJsonAsync<JsonNode>())!;
        }
        async Task Create(int operation, long seed, int difficulty = 3) => await Post("Create", $$"""
            {"operations":[{"id":{{operation}},"seed":{{seed}},"race":3,"difficulty":{{difficulty}},"missions":[{"index":0,"type":1},{"index":1,"type":1}]}]}
            """);
        async Task Lobby(int state, string mission, long seed = OpSeed, int faction = 3, int difficulty = 3)
        {
            using var response = await client.PutAsJsonAsync("/lobby", new { state, seed = mission, operationSeed = seed, race = faction, difficulty });
            response.EnsureSuccessStatusCode();
        }
        async Task<string> Start(int operation, int slot) =>
            (await Post("Mission/Start", $$"""{"operationId":{{operation}},"missionIndex":{{slot}}}"""))["missionId"]!.GetValue<string>();
        async Task<JsonNode> Settle(int operation, int slot, string mission, int difficulty = 3, string? objectives = null)
        {
            return await Post("Mission/end", $$"""
                {"operationId":{{operation}},"missionIndex":{{slot}},"missionId":"{{mission}}","missionSuccess":true,"difficultyType":{{difficulty}},
                "objectives":{{objectives ?? Objective(0x71000003)}},"lootedItems":[{"mixId":{{Common}},"amount":2},{"mixId":{{Rare}},"amount":3}],
                "heavyLootedItems":[{"mixId":{{Super}},"amount":2}]}
                """);
        }
        async Task<long> End(int operation, int slot, string mission) => Amount(await Settle(operation, slot, mission), Medals);

        const int Operation = 4;
        var eradicate = Seed("6e079048");
        var airBase = Seed("41277c66");
        var stock = MissionService.Rewards.Medals(3);
        var deployment = Path.Combine(sandbox, "mission-timer-deployment.txt");
        string Timer() => File.ReadAllText(deployment);
        var countdown = Path.Combine(sandbox, "mission-countdown-witness.json");
        JsonNode Witness() => JsonNode.Parse(File.ReadAllText(countdown))!;
        string? Phase() => (string?)Witness()["phase"];
        check(Phase() == "closed", "An empty Sandbox started with a countdown candidate.");
        static string Active(string id) => $"2:active:4:1:3:3:390605646:{Guid.Parse(id):N}";
        check(File.Exists(deployment) && Timer() == "2:closed", "The absent sandbox-stats directory was not prepared for the timer.");
        await Create(Operation, OpSeed);
        await Lobby(1, eradicate);
        var selection = Witness();
        check((string?)selection["phase"] == "selection" && (uint)selection["definitionId"]! == 0x6e079048 &&
            (uint)selection["titleId"]! == Era && (int)selection["race"]! == 3 && (int)selection["difficulty"]! == 3 &&
            (string?)selection["seed"] == eradicate && (long)selection["operationId"]! == Operation &&
            (double)selection["seconds"]! == 765.5 && selection["missionId"] == null && selection["missionIndex"] == null,
            "The real PUT did not stage the exact title and saved limit before sending Start, or invented launch identity.");
        var obsoleteQueue = Path.Combine(sandbox, "mission-reward-arm.txt");
        const string WrongQueuedTitle = "1:old-other-title:3:1255258576:3";
        File.WriteAllText(obsoleteQueue, WrongQueuedTitle);
        var first = await Start(Operation, 1);
        var start = Witness();
        check((string?)start["phase"] == "start-observed" && (int)start["missionIndex"]! == 1 && (string?)start["missionId"] == first &&
            (string?)start["window"] == (string?)selection["window"] && (long)start["timestamp"]! >= (long)selection["timestamp"]!,
            "The real accepted Start did not carry the earlier selection window or issued receipt.");
        check(Timer() == "2:closed", "The timer selected a title before receipt confirmation.");
        check(await Start(Operation, 1) == first && Phase() == "start-observed",
            "A same-slot retry replaced the accepted receipt or its witness before confirmation.");
        await Lobby(2, eradicate);
        check(Timer() == Active(first), "The timer handoff did not publish the confirmed slot and title.");
        check(await Start(Operation, 1) == first && Timer() == Active(first),
            "A same-slot retry after confirmation retired an existing deployment.");
        check(Phase() == "closed", "In-mission state left an early countdown window active.");
        var receiptBeforeRefresh = File.ReadAllBytes(deployment);
        var balancesBeforeRefresh = Holdings(profile);
        var experienceBeforeRefresh = Experience(profile);
        await Lobby(2, eradicate);
        check(File.ReadAllBytes(deployment).SequenceEqual(receiptBeforeRefresh) && Phase() == "closed",
            "A full identical in-mission refresh changed the confirmed extraction receipt or reopened the countdown witness.");
        check(Holdings(profile).SequenceEqual(balancesBeforeRefresh) && Experience(profile) == experienceBeforeRefresh,
            "A full identical in-mission refresh paid rewards before End.");
        var beforePickup = Holdings(profile);
        var pickup = await Post("Mission/Activity", $$"""
            {"missionId":"{{first}}","activityId32":{{MissionService.MedalsActivity}},"objectId":67,"participants":[1]}
            """);
        var collected = Holdings(profile);
        check(pickup["rewards"]!.AsArray().Count == 1 && collected[1] > beforePickup[1], "The medal pickup was not credited before debrief.");
        var beforeExperience = Experience(profile);
        var missionBaseXp = MissionService.Rewards.Experience(3, true, 0);
        var firstReply = await Settle(Operation, 1, first);
        check((long)firstReply["experience"]! == missionBaseXp + 123 && Amount(firstReply, Medals) == stock &&
            File.ReadAllText(obsoleteQueue) == WrongQueuedTitle,
            "A legacy queue file overrode the confirmed mission reward or was modified.");
        check((long)firstReply["experience"]! == missionBaseXp + 123 && Experience(profile) - beforeExperience == missionBaseXp + 123,
            "Slot 1 lost exact objective XP plus base XP or awarded the operation's XP early.");
        CheckItems(firstReply, profile, collected, [16, stock, 5, 7, 0, 1], [16, stock, 5, 9, 3, 3], check, "first slot");
        check(Amount(firstReply, Common, "lootedItemRewards") == 2 && Amount(firstReply, Rare, "lootedItemRewards") == 3,
            "Configured completion awards displaced extracted samples.");
        check(Timer() == "2:closed", "The matching End did not close the timer handoff.");
        var afterFirst = Holdings(profile);
        var replay = await Settle(Operation, 1, first);
        check((long)replay["experience"]! == 0 && replay["rewards"]!.AsArray().Count == 0 &&
            Holdings(profile).SequenceEqual(afterFirst) && Experience(profile) - beforeExperience == missionBaseXp + 123,
            "Replayed End changed the reply or profile.");
        await Lobby(1, eradicate, faction: 0, difficulty: 0);
        await Lobby(1, airBase);
        var blank = Witness();
        check((string?)blank["phase"] == "selection" && (uint)blank["definitionId"]! == 0x41277c66 &&
            (uint)blank["titleId"]! == Air && blank["seconds"] == null &&
            (string?)blank["window"] != (string?)selection["window"],
            "A blank countdown borrowed another title's override or the extraction delay.");
        var second = await Start(Operation, 0);
        await Lobby(3, airBase);
        await Lobby(2, airBase);
        var secondReply = await Settle(Operation, 0, second, objectives: Objective(0x71000004));
        var req = MissionService.Rewards.Requisition(3);
        check((long)secondReply["experience"]! == missionBaseXp + 25 && Experience(profile) - beforeExperience == 2 * missionBaseXp + 123 + 25,
            "Reverse-ordered final slot did not apply its base XP, zero objective XP and the operation XP.");
        CheckItems(secondReply, profile, afterFirst, [req + 70, stock + 17, 7, 4, 0, 2], [req + 70, stock + 17, 7, 6, 3, 4], check, "final slot");
        check(Amount(secondReply, Common, "lootedItemRewards") == 2 && Amount(secondReply, Rare, "lootedItemRewards") == 3,
            "Blank sample values did not preserve the normal extracted loot.");
        var afterOperation = Holdings(profile);
        var duplicate = await Settle(Operation, 0, second);
        check((long)duplicate["experience"]! == 0 && duplicate["rewards"]!.AsArray().Count == 0 &&
            Holdings(profile).SequenceEqual(afterOperation), "A duplicate final End paid again.");

        await Lobby(1, eradicate);
        var swapped = await Start(Operation, 0);
        await Lobby(2, eradicate);
        check(await End(Operation, 0, swapped) == stock, "An already matched full seed was reused for another slot.");

        await Lobby(1, eradicate, OpSeed + 1);
        check(Phase() == "closed", "A nonmatching local operation seed published an early override.");
        var wrongOperation = await Start(Operation, 1);
        await Lobby(2, eradicate, OpSeed + 1);
        check(await End(Operation, 1, wrongOperation) == stock, "A seed for another operation was matched.");

        await Lobby(1, eradicate);
        var stale = await Start(Operation, 1);
        await Lobby(2, airBase);
        check(await End(Operation, 1, stale) == stock, "A changed same-operation selection reused a preview title.");

        await Lobby(1, eradicate);
        var previewOnly = await Start(Operation, 1);
        await Lobby(3, eradicate);
        check(await End(Operation, 1, previewOnly) == stock, "A preview without in-mission state was accepted.");

        await Lobby(1, eradicate);
        var abandoned = await Start(Operation, 1);
        await Lobby(2, eradicate);
        await Post("Abandon", """{"operationIds":[4]}""");
        check(await End(Operation, 1, abandoned) == stock, "An abandoned Start kept its bound title.");
        await Create(Operation, OpSeed);
        var noSelection = await Start(Operation, 1);
        await Lobby(3, eradicate);
        check(Phase() == "closed", "A first valid identity after Start was promoted to an early witness.");
        await Lobby(2, eradicate);
        check(await End(Operation, 1, noSelection) == stock, "A pre-Abandon seed was accepted by a fresh Start.");

        var unknown = Seed("135789ab");
        await Lobby(1, unknown);
        const string UnresolvedQueuedTitle = "1:old-unresolved:3:390605646:3";
        File.WriteAllText(obsoleteQueue, UnresolvedQueuedTitle);
        var unresolved = await Start(Operation, 1);
        await Lobby(2, unknown);
        var unresolvedReply = await Settle(Operation, 1, unresolved);
        check(Amount(unresolvedReply, Medals) == stock && File.ReadAllText(obsoleteQueue) == UnresolvedQueuedTitle,
            "An unconfirmed mission honored a legacy queue file instead of stock rewards.");

        await Lobby(1, eradicate);
        var wrongReceipt = await Start(Operation, 1);
        await Lobby(2, eradicate);
        check(await End(Operation, 0, Guid.NewGuid().ToString()) == stock, "A different slot and receipt borrowed the known title.");
        var beforeConflicts = Holdings(profile);
        var xpBeforeConflicts = Experience(profile);
        var slotConflict = await Settle(Operation, 0, wrongReceipt);
        var levelConflict = await Settle(Operation, 1, wrongReceipt, difficulty: 4);
        check((long)slotConflict["experience"]! == 0 && slotConflict["rewards"]!.AsArray().Count == 0 &&
            (long)levelConflict["experience"]! == 0 && levelConflict["rewards"]!.AsArray().Count == 0 &&
            Holdings(profile).SequenceEqual(beforeConflicts) && Experience(profile) == xpBeforeConflicts,
            "An End with a known Start GUID and conflicting slot or difficulty paid stock and consumed the legitimate receipt.");
        check(Timer() == Active(wrongReceipt), "An inconsistent End closed a committed timer receipt.");
        var boundAfterWrong = await Settle(Operation, 1, wrongReceipt);
        check((long)boundAfterWrong["experience"]! == missionBaseXp + 123 && Amount(boundAfterWrong, Medals) == stock,
            "An unrelated End removed the validated receipt or replayed the operation award.");

        await Lobby(1, eradicate);
        var left = await Start(Operation, 1);
        var right = await Start(Operation, 0);
        await Lobby(2, eradicate);
        check(await End(Operation, 1, left) == stock && await End(Operation, 0, right) == stock,
            "Concurrent starts were resolved using one lobby record.");
        await Lobby(1, eradicate);
        var retry = await Start(Operation, 1);
        await Lobby(2, eradicate);
        check(retry != wrongReceipt && Timer() == Active(retry), "Retrying the same operation, slot and title reused a timer launch identity.");
        var oldEnd = await Settle(Operation, 1, wrongReceipt);
        check((long)oldEnd["experience"]! == 0 && Timer() == Active(retry), "A prior launch's End cleared the retry's timer handoff.");
        await Settle(Operation, 1, retry);
        check(Timer() == "2:closed", "The retried launch's matching End did not close its own handoff.");

        await Lobby(1, eradicate);
        check(Phase() == "selection", "The test did not stage a fresh candidate before lobby clear.");
        using (var clearance = await client.DeleteAsync("/lobby/clear")) clearance.EnsureSuccessStatusCode();
        check(Phase() == "closed", "A lobby clear left a provisional countdown available.");
        await Lobby(1, eradicate);
        var badSlot = await Start(Operation, 3);
        check(Guid.TryParse(badSlot, out _) && Phase() == "closed", "A generated reply for a slot outside Create's roster became a valid Start witness.");
        await Lobby(2, eradicate);
        check(Timer() == "2:closed", "An out-of-roster Start armed extraction on a matching lobby update.");
        await Lobby(1, eradicate);
        var validAfterBad = await Start(Operation, 1);
        await Lobby(2, eradicate);
        check(Timer() == Active(validAfterBad), "An out-of-roster Start blocked the next valid Start.");
        await Settle(Operation, 1, validAfterBad);
        await Post("Abandon", """{"operationIds":[4]}""");

        const long NewSeed = OpSeed + 20;
        await Lobby(1, airBase, NewSeed);
        check(Phase() == "closed", "A lobby selection without a recorded operation became eligible.");
        await Create(6, NewSeed);
        check(Phase() == "selection" && (long)Witness()["operationId"]! == 6 && Witness()["missionId"] == null,
            "Create did not publish the already validated local selection at the earliest matching operation.");
        await Post("Abandon", """{"operationIds":[6]}""");
        check(Phase() == "closed", "Operation Abandon did not retire the provisional countdown.");

        foreach (var (level, limit, xp) in new[] { (1, 720, 50), (10, 1200, 101), (11, 842, 50) })
        {
            var op = 70 + level;
            var seed = OpSeed + op;
            await Create(op, seed, level);
            await Lobby(1, eradicate, seed, difficulty: level);
            var boundary = Witness();
            if (level <= 10)
                check((string?)boundary["phase"] == "selection" && (int)boundary["difficulty"]! == level &&
                    (double)boundary["seconds"]! == limit, $"D{level} did not stage its own stock-difficulty preference.");
            else
                check((string?)boundary["phase"] == "closed" && boundary["seconds"] == null &&
                    boundary["titleId"] == null, "D11 exposed a main F8 countdown candidate despite its saved value.");

            var id = await Start(op, 0);
            check(Phase() == (level <= 10 ? "start-observed" : "closed"), $"D{level} Start changed countdown eligibility.");
            await Lobby(2, eradicate, seed, difficulty: level);
            check(Timer() == $"2:active:{op}:0:3:{level}:390605646:{Guid.Parse(id):N}",
                $"The countdown scope change suppressed D{level} extraction identity.");
            var result = await Settle(op, 0, id, difficulty: level);
            check((long)result["experience"]! == MissionService.Rewards.Experience(level, true, 0) + xp && Timer() == "2:closed" && Phase() == "closed",
                $"The countdown scope change affected D{level} automatic rewards or extraction settlement.");
        }

        // City ICBM reuses a disabled definition with a new title. Title binding is separate from role evidence.
        const int CityIcbmOperation = 82;
        const long CityIcbmSeed = OpSeed + CityIcbmOperation;
        var cityIcbm = Seed("88a2290b");
        MissionRoleSnapshotFixture.Publish(authority, cityIcbm: true);
        await Create(CityIcbmOperation, CityIcbmSeed, 11);
        await Lobby(1, cityIcbm, CityIcbmSeed, difficulty: 11);
        var cityIcbmId = await Start(CityIcbmOperation, 0);
        await Lobby(2, cityIcbm, CityIcbmSeed, difficulty: 11);
        check(Timer() == $"2:active:{CityIcbmOperation}:0:3:11:2840909738:{Guid.Parse(cityIcbmId):N}",
            "The D11 city ICBM extraction identity used its disabled definition's stock title.");
        var cityResult = await Settle(CityIcbmOperation, 0, cityIcbmId, 11);
        check(Amount(cityResult, Medals) == MissionService.Rewards.Medals(11) + 18 && (long)cityResult["experience"]! == MissionService.Rewards.Experience(11, true, 1),
            "The D11 city ICBM did not use its loaded title for medals while keeping objective XP stock.");
        MissionRoleSnapshotFixture.Publish(authority);

        // The same reported Broadcast ID is primary only in its exact selected mission scope.
        var broadcast = Seed(BroadcastDefinition.ToString("x8"));
        async Task<long> BroadcastRun(int op, int level, string selected, string report, bool replay = false)
        {
            var seed = OpSeed + op;
            await Create(op, seed, level);
            await Lobby(1, selected, seed, difficulty: level);
            var id = await Start(op, 0);
            await Lobby(2, selected, seed, difficulty: level);
            var before = Experience(profile);
            var reply = await Settle(op, 0, id, level, report);
            var xp = (long)reply["experience"]!;
            check(Experience(profile) - before == xp && Timer() == "2:closed", "Identified report XP or extraction did not settle.");
            if (replay)
            {
                var repeated = await Settle(op, 0, id, level, report);
                check((long)repeated["experience"]! == 0 && Experience(profile) - before == xp,
                    "Replaying the mixed report paid again.");
            }
            return xp;
        }
        var mixed = $"[{ObjectiveRow(BroadcastObjective)},{ObjectiveRow(OptionalObjective)}]";
        check(await BroadcastRun(91, 1, broadcast, mixed, replay: true) == 323, "Broadcast D1 did not preserve optional XP.");
        check(await BroadcastRun(92, 2, broadcast, mixed) == 250, "Broadcast D2 zero also removed optional XP.");
        check(await BroadcastRun(93, 1, broadcast, Objective(OptionalObjective)) == 200, "Optional-only report received a primary override.");
        check(await BroadcastRun(94, 1, broadcast, $"[{ObjectiveRow(BroadcastObjective)},{ObjectiveRow(BroadcastObjective)}]") == 250,
            "Duplicate report IDs were guessed as confirmed distinct primary objectives.");
        check(await BroadcastRun(95, 1, broadcast, $"[{ObjectiveRow(BroadcastObjective)},{ObjectiveRow(1234567801)}]") == 250,
            "An unknown report ID did not preserve the complete stock payout.");
        check(await BroadcastRun(96, 1, broadcast, """[{"id":"1895825409","succeeded":true}]""") == 200,
            "Coercing an unverified report ID shape authorized the override.");
        check(await BroadcastRun(97, 3, airBase, Objective(BroadcastObjective)) == 350,
            "Broadcast optional in a different selection borrowed primary XP or changed its stock payout.");
        check(await BroadcastRun(98, 3, airBase, $"[{ObjectiveRow(0x71000004)},{ObjectiveRow(BroadcastObjective)}]") == 350,
            "Explicit zero removed the non-primary stock XP beside the completed Air Base primary.");
        check(await BroadcastRun(99, 3, broadcast, Objective(BroadcastObjective)) == 350,
            "Unsupported Broadcast D3 selection used a D1/D2 role.");

        var twoPrimary = $"[{ObjectiveRow(0x71000006)},{ObjectiveRow(0x71000004)},{ObjectiveRow(BroadcastObjective)}]";
        check(await BroadcastRun(100, 5, Seed(4231930002u.ToString("x8")), twoPrimary) == 673,
            "Two verified primary objectives multiplied the replacement or lost the stock non-primary XP.");

        var aggregatePrimary = $"[{ObjectiveRow(0x71000004)},{ObjectiveRow(BroadcastObjective)}]";
        check(await BroadcastRun(104, 5, Seed(4231930002u.ToString("x8")), aggregatePrimary) == 673,
            "One reported aggregate primary entry changed the once-only replacement or stock non-primary XP.");
        var wideReport = new[] { BroadcastObjective, 0x71000005u, 0x71000007u, 0x71000008u, 0x71000009u,
            0x7100000Au, 0x7100000Bu, 0x71000002u, 0x7100000Cu, 0x7100000Du };
        check(await BroadcastRun(105, 1, broadcast, "[" + string.Join(',', wideReport.Select(ObjectiveRow)) + "]") == 723,
            "The type-role log cap changed a wide report's payout.");
        var reportLines = File.ReadAllLines(Path.Combine(dir, "mission-decisions.log"));
        var wideTrace = reportLines.Single(line => line.Contains("succeeded=10 primary=1", StringComparison.Ordinal));
        check(wideTrace.Contains("omittedTypes=2", StringComparison.Ordinal) && wideTrace.Count(c => c == ',') == 7,
            "The wide report did not keep its type listing bounded to eight entries.");
        bool Logged(string reason, int difficulty, int succeeded, bool applied, string detail) => reportLines.Any(line =>
            line.Contains($"reward {reason} difficulty={difficulty} succeeded={succeeded} ", StringComparison.Ordinal) &&
            line.Contains($"primaryAppliedOnce={applied} scope=reported_entries_only {detail}", StringComparison.Ordinal));
        check(Logged("primary-applied", 5, 3, true, "distinctSucceeded=3 reportPrimary=2 reportNonPrimary=1 reportUnclassified=0") &&
            Logged("primary-applied", 5, 2, true, "distinctSucceeded=2 reportPrimary=1 reportNonPrimary=1 reportUnclassified=0"),
            "One aggregate versus two primary report entries were not logged separately with the same once-only settlement.");
        check(Logged("primary-unverified", 1, 2, false, "distinctSucceeded=1 reportPrimary=2 reportNonPrimary=0 reportUnclassified=0 duplicates=1 unknown=0") &&
            Logged("primary-unverified", 1, 2, false, "distinctSucceeded=2 reportPrimary=1 reportNonPrimary=0 reportUnclassified=1 duplicates=0 unknown=1"),
            "Duplicate and unknown objective report reasons lost their distinct fallback evidence.");
        check(reportLines.Any(line => line.Contains("typeRolesSucceededOverReports=1895825409:primary:2/2", StringComparison.Ordinal)) &&
            !reportLines.Any(line => line.Contains("1234567801", StringComparison.Ordinal)),
            "A resolved type was not grouped or an unrecognized ID was emitted.");

        var rawMaxRow = Seed(29770413u.ToString("x8"));
        check(await BroadcastRun(101, 1, rawMaxRow, Objective(0x7100000E)) == 273,
            "A raw maximum of 100 disabled a supported D1 primary override.");
        var classFourRow = Seed(2301501270u.ToString("x8"));
        check(await BroadcastRun(102, 3, classFourRow, Objective(0x7100000F)) == 423,
            "An unreported class-4 candidate poisoned its row's verified primary entry.");
        check(await BroadcastRun(103, 3, classFourRow, $"[{ObjectiveRow(0x7100000F)},{ObjectiveRow(0x71000010)}]") == 400,
            "A reported unknown class 4 must retain the complete stock payout.");

        const int ReusedOperation = 171;
        await Create(ReusedOperation, OpSeed + 100);
        await Settle(ReusedOperation, 0, await Start(ReusedOperation, 0));
        await Create(ReusedOperation, OpSeed + 101);
        var firstNewWin = await Settle(ReusedOperation, 1, await Start(ReusedOperation, 1));
        var lastNewWin = await Settle(ReusedOperation, 0, await Start(ReusedOperation, 0));
        check(Amount(firstNewWin, Forge) == 0 && Amount(lastNewWin, Forge) == 7,
            "Reusing a request ID for a different seed combined both operations' wins or lost the new operation bonus.");

        const long CappedSeed = OpSeed + 11;
        await Create(5, CappedSeed);
        profile.TryChange((progression, inventory) =>
        {
            progression["experience"] = uint.MaxValue - 5L;
            ProfileStore.AddItem(inventory, Medals, uint.MaxValue);
            ProfileStore.AddItem(inventory, Medals, -1);
            return true;
        });
        var beforeCap = Holdings(profile);
        var xpBeforeCap = Experience(profile);
        await Lobby(1, airBase, CappedSeed);
        var cappedMedals = await Start(5, 0);
        await Lobby(2, airBase, CappedSeed);
        var cappedMedalsReply = await Settle(5, 0, cappedMedals);
        var afterCap = Holdings(profile);
        check(afterCap[1] - beforeCap[1] == 1 && Amount(cappedMedalsReply, Medals) == 1,
            "Mission results did not reflect the last available medal.");
        var xpAfterCap = Experience(profile);
        check(xpAfterCap - xpBeforeCap == 5 && (long)cappedMedalsReply["experience"]! == 5,
            "The first mission did not report the five remaining XP.");

        await Lobby(1, eradicate, CappedSeed);
        var cappedXp = await Start(5, 1);
        await Lobby(2, eradicate, CappedSeed);
        var cappedXpReply = await Settle(5, 1, cappedXp);
        check(Experience(profile) == uint.MaxValue && Holdings(profile)[1] == afterCap[1],
            "Mission plus operation settlement exceeded the stock XP or medal storage caps.");
        check((long)cappedXpReply["experience"]! == Experience(profile) - xpAfterCap && Amount(cappedXpReply, Medals) == 0,
            "The final mission reported XP or medals after the first mission filled both balances.");
    }

    public static async Task CheckBuildGate(string root, Action<bool, string> check)
    {
        var cases = new (string Case, string? Build, bool Confirm, bool Authority, bool Foreign, uint Definition, long Xp)[]
        {
            ("no-build", null, true, true, false, BroadcastDefinition, 300),
            ("other-build", "99999999", true, true, false, BroadcastDefinition, 300),
            ("unconfirmed", "25480438", false, true, false, BroadcastDefinition, 300),
            ("confirmed", "25480438", true, true, false, BroadcastDefinition, 373),
            ("same-title-optional", "25480438", true, true, false, MissionRoleSnapshotFixture.AlternateDefinition, 300),
            ("foreign-file", "25480438", true, true, true, BroadcastDefinition, 300),
            ("no-authority", "25480438", true, false, false, BroadcastDefinition, 300)
        };
        foreach (var (name, verified, confirm, trust, foreign, definition, expectedXp) in cases)
        {
            var dir = Directory.CreateDirectory(Path.Combine(root, "mission-build-" + name)).FullName;
            var rules = Path.Combine(dir, "rules.json");
            File.WriteAllText(rules, """{"format":1,"mod:mission-stats":{"3:1722699279:2":{"requisition":17}},"mod:mission-objective-xp":{"1503771133:2":{"primary":123}}}""");
            var sandbox = Path.Combine(dir, "sandbox-stats");
            var authority = MissionRoleSnapshotFixture.Create(sandbox);
            using var profile = ProfileStore.Open(null);
            await using var app = LocalBackend.Create(new BackendSettings(0, dir, LoginMode.LocalSession)
            {
                StartupFixtures = true, Profile = profile, MissionStatsPath = rules, VerifiedGameBuild = verified,
                SandboxStatsDirectory = sandbox, MissionRoleAuthority = trust ? authority : null,
                MissionDefinitionTitles = new Dictionary<(int Faction, uint Token), uint> { [(3, definition)] = Broadcast }
            });
            await app.StartAsync();
            using var client = new HttpClient(new HttpClientHandler { UseProxy = false }) { BaseAddress = new Uri(app.Urls.Single()) };
            async Task<JsonNode> Post(string path, string json)
            {
                using var response = await client.PostAsync("/Operation/" + path, new StringContent(json, Encoding.UTF8, "application/json"));
                response.EnsureSuccessStatusCode();
                return (await response.Content.ReadFromJsonAsync<JsonNode>())!;
            }

            await Post("Create", """{"operations":[{"id":4,"seed":123,"race":3,"difficulty":2,"missions":[{"index":0}]}]}""");
            var seed = Seed(definition.ToString("x8"));
            using var preview = await client.PutAsJsonAsync("/lobby", new { state = 1, seed, operationSeed = 123, race = 3, difficulty = 2 });
            preview.EnsureSuccessStatusCode();
            var start = await Post("Mission/Start", """{"operationId":4,"missionIndex":0}""");
            if (confirm)
            {
                using var active = await client.PutAsJsonAsync("/lobby", new { state = 2, seed, operationSeed = 123, race = 3, difficulty = 2 });
                active.EnsureSuccessStatusCode();
            }
            // Backend starts before the source installs its file; a subsequent completed mission sees the atomic publication.
            MissionRoleSnapshotFixture.Publish(authority, foreign);
            var receipt = File.ReadAllText(Path.Combine(sandbox, "mission-timer-deployment.txt"));
            check(confirm ? receipt.StartsWith("2:active:4:0:3:2:1722699279:", StringComparison.Ordinal) : receipt == "2:closed",
                "Receipt state did not match the confirmed/unconfirmed D2 launch.");
            var reply = await Post("Mission/end", $$"""
                {"operationId":4,"missionIndex":0,"missionId":"{{start["missionId"]}}","missionSuccess":true,"difficultyType":2,
                "objectives":[{{ObjectiveRow(BroadcastObjective)}},{{ObjectiveRow(1895825410)}}]}
                """);
            check((long)reply["experience"]! == expectedXp &&
                Amount(reply, Requisition) == (confirm ? 17 : MissionService.Rewards.Requisition(2)),
                "The synthetic D2 objective pair did not preserve stock fallback or apply only the confirmed primary XP.");
            var decision = File.ReadLines(Path.Combine(dir, "mission-decisions.log")).Last(line => line.Contains(" reward ", StringComparison.Ordinal));
            var mappings = expectedXp == 373
                ? "typeRolesSucceededOverReports=1895825409:primary:1/1,1895825410:non-primary:1/1"
                : name == "same-title-optional"
                    ? "typeRolesSucceededOverReports=1895825409:non-primary:1/1,1895825410:non-primary:1/1"
                    : "typeRolesSucceededOverReports=none";
            check(decision.Contains(mappings, StringComparison.Ordinal),
                "The synthetic D2 report did not separate the two verified types, or logged them without scope.");
        }
    }

    static string Objective(uint id) => $"[{ObjectiveRow(id)}]";
    static string ObjectiveRow(uint id) => $$"""{"id":{{id}},"succeeded":true}""";

    static long Amount(JsonNode reply, uint id, string list = "rewards") =>
        reply[list]!.AsArray().Where(node => (uint)node!["mixId"]! == id).Sum(node => (long)node!["amount"]!);

    static long[] Holdings(ProfileStore profile)
    {
        if (!profile.InventorySection().TryGetProperty("items", out var items)) return new long[Currency.Length];
        var inventory = items.EnumerateArray()
            .ToDictionary(item => item.GetProperty("mixId").GetUInt32(), item => item.GetProperty("amount").GetInt64());
        return Currency.Select(id => inventory.GetValueOrDefault(id)).ToArray();
    }

    static long Experience(ProfileStore profile)
    {
        if (!profile.TryGetResponse("/Progression", out var progression)) throw new InvalidDataException("Missing progression.");
        return progression.GetProperty("experience").GetInt64();
    }

    static void CheckItems(JsonNode reply, ProfileStore profile, long[] before, long[] shown, long[] credited, Action<bool, string> check, string stage)
    {
        var after = Holdings(profile);
        for (var i = 0; i < Currency.Length; ++i)
        {
            var payout = Amount(reply, Currency[i]);
            check(payout == shown[i], $"{stage}: {Currency[i]} payout {payout} != {shown[i]}");
            check(after[i] - before[i] == credited[i], $"{stage}: {Currency[i]} credited {after[i] - before[i]} != {credited[i]}");
        }
    }
}
