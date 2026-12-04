using System.Net.Http.Json;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;

static class MissionSelectionTests
{
    const int Era = 390605646, Air = 1255258576;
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
                "3:390605646:11":{"mission_limit_seconds":842,"extraction_seconds":13,"xp":111}
            },"mod:operation-stats":{
                "3:3":{"xp":25,"requisition":70,"medals":3,"forge_credits":7,"common_samples":4,"rare_samples":0,"super_samples":2}
            }}
            """);
        var sandbox = Path.Combine(dir, "sandbox-stats");
        using var profile = ProfileStore.Open(null);
        await using var app = LocalBackend.Create(new BackendSettings(0, dir, LoginMode.LocalSession)
        {
            StartupFixtures = true, ObserveCountdown = true, Profile = profile, MissionStatsPath = rules, SandboxStatsDirectory = sandbox,
            MissionDefinitionTitles = new Dictionary<(int Faction, uint Token), uint>
            {
                [(3, 0x6e079048)] = Era, [(3, 0x41277c66)] = Air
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
        async Task<JsonNode> Settle(int operation, int slot, string mission, int difficulty = 3)
        {
            return await Post("Mission/end", $$"""
                {"operationId":{{operation}},"missionIndex":{{slot}},"missionId":"{{mission}}","missionSuccess":true,"difficultyType":{{difficulty}},
                "objectives":[{"succeeded":true}],"lootedItems":[{"mixId":{{Common}},"amount":2},{"mixId":{{Rare}},"amount":3}],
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
        await Lobby(2, eradicate);
        check(Timer() == Active(first), "The timer handoff did not publish the confirmed slot and title.");
        check(Phase() == "closed", "In-mission state left an early countdown window active.");
        var beforePickup = Holdings(profile);
        var pickup = await Post("Mission/Activity", $$"""
            {"missionId":"{{first}}","activityId32":{{MissionService.MedalsActivity}},"objectId":67,"participants":[1]}
            """);
        var collected = Holdings(profile);
        check(pickup["rewards"]!.AsArray().Count == 1 && collected[1] > beforePickup[1], "The medal pickup was not credited before debrief.");
        var beforeExperience = Experience(profile);
        var missionBaseXp = MissionService.Rewards.Experience(3, true, 0);
        var firstReply = await Settle(Operation, 1, first);
        check((long)firstReply["experience"]! == missionBaseXp + 123 && Amount(firstReply, Medals) == 0 &&
            File.ReadAllText(obsoleteQueue) == WrongQueuedTitle,
            "A legacy queue file overrode the confirmed mission reward or was modified.");
        check((long)firstReply["experience"]! == missionBaseXp + 123 && Experience(profile) - beforeExperience == missionBaseXp + 123,
            "Slot 1 lost exact objective XP plus base XP or awarded the operation's XP early.");
        CheckItems(firstReply, profile, collected, [16, 0, 5, 7, 0, 1], [16, 0, 5, 7, 0, 1], check, "first slot");
        check(firstReply["lootedItemRewards"]!.AsArray().Count == 0, "Configured sample tiers did not replace their settlement loot.");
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
        var secondReply = await Settle(Operation, 0, second);
        var req = MissionService.Rewards.Requisition(3);
        check((long)secondReply["experience"]! == missionBaseXp + 25 && Experience(profile) - beforeExperience == 2 * missionBaseXp + 123 + 25,
            "Reverse-ordered final slot did not apply its base XP, zero objective XP and the operation XP.");
        CheckItems(secondReply, profile, afterFirst, [req + 70, 17, 7, 4, 0, 2], [req + 70, 17, 7, 6, 3, 4], check, "final slot");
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
        check((long)boundAfterWrong["experience"]! == missionBaseXp + 123 && Amount(boundAfterWrong, Medals) == 0,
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
        await Post("Abandon", """{"operationIds":[4]}""");

        const long NewSeed = OpSeed + 20;
        await Lobby(1, airBase, NewSeed);
        check(Phase() == "closed", "A lobby selection without a recorded operation became eligible.");
        await Create(6, NewSeed);
        check(Phase() == "selection" && (long)Witness()["operationId"]! == 6 && Witness()["missionId"] == null,
            "Create did not publish the already validated local selection at the earliest matching operation.");
        await Post("Abandon", """{"operationIds":[6]}""");
        check(Phase() == "closed", "Operation Abandon did not retire the provisional countdown.");

        foreach (var (level, limit, xp) in new[] { (1, 720, 81), (10, 1200, 101), (11, 842, 111) })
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
        await Lobby(1, airBase, CappedSeed);
        var cappedMedals = await Start(5, 0);
        await Lobby(2, airBase, CappedSeed);
        var cappedMedalsReply = await Settle(5, 0, cappedMedals);
        var afterCap = Holdings(profile);
        check(afterCap[1] - beforeCap[1] == 1, "A mission bypassed the catalogue medal cap.");

        await Lobby(1, eradicate, CappedSeed);
        var cappedXp = await Start(5, 1);
        await Lobby(2, eradicate, CappedSeed);
        var cappedXpReply = await Settle(5, 1, cappedXp);
        check(Experience(profile) == uint.MaxValue && Holdings(profile)[1] == afterCap[1],
            "Mission plus operation settlement exceeded the stock XP or medal storage caps.");
        Console.WriteLine($"Mission cap evidence: medal reply {Amount(cappedMedalsReply, Medals)}, inventory +1 at {afterCap[1]}; " +
            $"XP reply {(long)cappedXpReply["experience"]!}, progression +5 at {Experience(profile)}.");
    }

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
