using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.Core;
using HellForge.LocalBackend;
using ProfileStore = HellForge.LocalBackend.ProfileStore;

static class MissionStatsTests
{
    const uint Common = 0xEDF6EAF5, Rare = 0xB1ED1C41, Super = 0xDAC0E9DB;
    const uint Forge = PaidContentSet.ForgeCreditsWallet, Medals = MissionService.MedalsMixId, Requisition = MissionService.RequisitionMixId;
    const string Rules = """
        {"format":1,"mod:mission-stats":{
          "3:4000000060:4":{"xp":600,"medals":0,"requisition":81,"forge_credits":3,"common_samples":7,"rare_samples":5,"super_samples":2},
          "2:4000000060:4":{"xp":250,"medals":9,"forge_credits":11},
          "3:4000000010:4":{"medals":7}, "3:4000000060:5":{"medals":8}},
         "mod:operation-stats":{"3:4":{"xp":41,"forge_credits":17,"common_samples":4,"rare_samples":0,"super_samples":1,"medals":2,"requisition":36}}}
        """;

    static JsonNode Call(MissionService service, string path, string body)
    {
        using var doc = JsonDocument.Parse(body);
        return service.Handle("/Operation/" + path, doc.RootElement).Reply;
    }

    static void Create(MissionService service, int id, int faction = 3, int difficulty = 4, string roster = """[{"index":0},{"index":1}]""")
        => Call(service, "Create", $$"""{"operations":[{"id":{{id}},"race":{{faction}},"difficulty":{{difficulty}},"missions":{{roster}}}]}""");

    static string Start(MissionService service, int id, int slot) =>
        Call(service, "Mission/Start", $$"""{"operationId":{{id}},"missionIndex":{{slot}}}""")["missionId"]!.GetValue<string>();

    static JsonNode End(MissionService service, int op, int slot, string missionId, bool win = true, int difficulty = 4,
        string objectives = """[{"succeeded":true}]""")
    {
        var success = win ? "true" : "false";
        return Call(service, "Mission/end", $$"""
            {"operationId":{{op}},"missionIndex":{{slot}},"missionId":"{{missionId}}","difficultyType":{{difficulty}},"missionSuccess":{{success}},
             "objectives":{{objectives}},"lootedItems":[{"mixId":{{Common}},"amount":2}]}
            """);
    }

    static long Amount(JsonNode response, uint id, string list = "rewards") => response[list]!.AsArray()
        .Where(n => (uint)n!["mixId"]! == id).Sum(n => (long)n!["amount"]!);

    static long Held(ProfileStore profile, uint id) => profile.InventorySection().GetProperty("items").EnumerateArray()
        .Where(item => item.GetProperty("mixId").GetUInt32() == id).Sum(item => item.GetProperty("amount").GetInt64());

    public static void Run(string root, Action<bool, string> check)
    {
        var dir = Directory.CreateDirectory(Path.Combine(root, "mission-rewards")).FullName;
        var path = Path.Combine(dir, SandboxStats.ModValuesName);
        var changes = Path.Combine(dir, SandboxStats.ChangesName);
        File.WriteAllText(path, Rules);
        var scopeReads = 0;
        MissionObjectiveReport.Scope? ResolveScope(string missionId, long op, int index)
        {
            scopeReads++;
            if (op == 108) return null;
            var title = op == 109 ? 4000000010u : 4000000060u;
            return new MissionObjectiveReport.Scope(1u, title, op == 101 ? 2 : 3, op == 102 ? 5 : 4);
        }
        MissionService Service(ProfileStore p) => new(p)
        {
            MissionStatsPath = path, MissionStatsChangesPath = changes, ResolveMissionScope = ResolveScope
        };
        var profileDir = Path.Combine(dir, "profile");
        var missionBaseXp = MissionService.Rewards.Experience(4, true, 0);
        CheckRewardSource(dir, check);
        CheckOperationStatus(dir, check);
        CheckBadgeSettlement(dir, check);
        CheckBadgeBreakdown(dir, check);
        CheckOperationReceipts(dir, check);
        CheckPrimaryObjectiveExperience(check);
        CheckReportedExperience(dir, check);
        CheckReportedItems(dir, check);
        CheckDefinitionObjectiveExperience(dir, check);
        string first;
        using (var p = ProfileStore.Open(profileDir))
        {
            var s = Service(p);
            Create(s, 100);
            first = Start(s, 100, 1);
            var a = End(s, 100, 1, first, objectives: """[{"succeeded":true},{"succeeded":true},{"succeeded":false}]""");
            check(scopeReads == 1, "Mission rewards and objective XP resolved the same settlement scope more than once.");
            check((long)a["experience"]! == missionBaseXp + 100 && Amount(a, Medals) == 4 && Amount(a, Requisition) == 81,
                "Unclassified objective XP changed stock base/bonus or altered medals or requisition.");
            check(Amount(a, Forge) == 3 && Amount(a, Common) == 7 && Amount(a, Rare) == 5 && Amount(a, Super) == 2 &&
                Amount(a, Common, "lootedItemRewards") == 2 && Held(p, Common) == 9, "Completion rewards displaced extracted samples.");
            check(Amount(End(s, 100, 1, first), Forge) == 0 && Held(p, Forge) == 3, "A repeated mission paid again.");
            Create(s, 107);
            End(s, 107, 1, Start(s, 107, 1));
            Create(s, 100);
            var final = End(s, 100, 0, Start(s, 100, 0));
            check(Amount(final, Forge) == 20 && Held(p, Forge) == 26,
                "The out-of-order final success did not pay exactly one operation award.");
            check((long)final["experience"]! == missionBaseXp + 50 + 41 && Amount(final, Common) == 11 && Amount(final, Super) == 3,
                "Operation XP and samples did not settle on the final mission.");
            check(Amount(final, Rare) == 5 && Amount(final, Medals) == 6 && Amount(final, Requisition) == 117,
                "Operation medals, requisition, or zero rare samples were not applied independently.");
        }
        using var profile = ProfileStore.Open(profileDir);
        var service = Service(profile);
        Create(service, 107);
        check(Amount(End(service, 107, 0, Start(service, 107, 0)), Forge) == 20,
            "Previously verified wins did not survive restart and recreation of the same roster.");
        check(profile.TryGetResponse("/Progression", out var served) && !served.TryGetProperty("missionOperationReceipts", out _),
            "The End receipt ledger leaked into the game's progression response.");
        Create(service, 100);
        check(Amount(End(service, 100, 1, first), Forge) == 0 &&
            Amount(End(service, 100, 0, Start(service, 100, 0)), Forge) == 3, "A replay or a new ID in an old operation repeated its bonus.");
        Create(service, 101, faction: 2);
        var bug = End(service, 101, 0, Start(service, 101, 0));
        check(Amount(bug, Forge) == 11 && (long)bug["experience"]! == missionBaseXp + 50 && Amount(bug, Medals) == 13, "Two factions' Blitz payouts leaked.");
        Create(service, 102, difficulty: 5);
        check(Amount(End(service, 102, 0, Start(service, 102, 0), difficulty: 5), Medals) == 13, "Two difficulties' Blitz payouts leaked.");
        Create(service, 109);
        check(Amount(End(service, 109, 0, Start(service, 109, 0)), Medals) == 11, "A different named mission used the same faction's Blitz payout.");
        Create(service, 108);
        var unknown = End(service, 108, 0, Start(service, 108, 0));
        check((long)unknown["experience"]! == MissionService.Rewards.Experience(4, true, 1) && Amount(unknown, Forge) == 0 &&
            Amount(unknown, Medals) == MissionService.Rewards.Medals(4) && Amount(unknown, Common, "lootedItemRewards") == 2,
            "An unresolved mission title borrowed mission stats or lost stock loot.");
        CheckFailedAbandoned(service, check);
        File.WriteAllText(changes, """{"format":1,"changes":[{"category":"mod:mission-stats","target":"3:4000000060:4","key":"medals","value":12}]}""");
        Create(service, 105);
        check(Amount(End(service, 105, 0, Start(service, 105, 0)), Medals) == 16, "A sandbox F8 save was ignored until exit.");
        File.WriteAllText(changes, """{"format":1,"changes":[{"category":"mod:mission-stats","target":"3:4000000060:4","key":"medals","remove":true}]}""");
        check(Amount(End(service, 105, 1, Start(service, 105, 1)), Medals) == MissionService.Rewards.Medals(4) + 2, "F8 Reset did not restore stock mission medals independently of the operation reward.");
        File.WriteAllText(path, """{"format":1,"mod:mission-stats":{"3:4000000060:4":{"xp":-4,"rare_samples":"12","common_samples":1.5,"super_samples":2}}}""");
        File.WriteAllText(changes, """{"format":1,"changes":[{"category":"mod:mission-stats","target":"3:4000000060:4","key":"xp","value":0},{"category":"mod:mission-stats","target":"3:4000000060:4","key":"common_samples","value":0}]}""");
        Create(service, 118);
        var zero = End(service, 118, 0, Start(service, 118, 0));
        check((long)zero["experience"]! == missionBaseXp + 50 && Amount(zero, Common) == 0 && Amount(zero, Common, "lootedItemRewards") == 2,
            "Unclassified zero XP must keep stock XP and zero samples must preserve loot.");
        File.WriteAllText(changes, """{"format":1,"changes":[]}""");
        Create(service, 106);
        var bad = End(service, 106, 0, Start(service, 106, 0));
        check((long)bad["experience"]! == MissionService.Rewards.Experience(4, true, 1) && Amount(bad, Rare) == 0 &&
            Amount(bad, Common) == 0 && Amount(bad, Super) == 2, "One bad setting suppressed valid siblings or was paid.");
    }

    // Synthetic role attestations exercise only the arithmetic. They do not describe the game's report schema.
    static void CheckBadgeBreakdown(string dir, Action<bool, string> check)
    {
        using var profile = ProfileStore.Open(Path.Combine(dir, "badge-breakdown"));
        var service = new MissionService(profile);
        profile.ApplyMissionRewards(0, new Dictionary<uint, long> { [Requisition] = 1 });
        var table = LocalBackend.LoadStartupFixtures()["/Mission/RewardEntries"];
        var rates = table.GetProperty("multipliers").EnumerateArray().ToDictionary(x => x.GetProperty("id32").GetUInt32());
        double[] factors = [1, 1, 1.25, 1.5, 1.75, 2, 2.5, 3, 3.5, 4];
        for (int level = 1; level <= factors.Length; level++)
        {
            var op = 900 + level;
            Create(service, op, difficulty: level, roster: """[{"index":0}]""");
            var mission = Start(service, op, 0);
            var xp = ProfileXp(profile);
            var slips = Held(profile, Requisition);
            var report = $$"""
                {"operationId":{{op}},"missionIndex":0,"missionId":"{{mission}}","difficultyType":{{level}},"missionSuccess":true,
                 "badges":[{"id32":{{0x34FFE656u}},"amount":1},{"id32":{{0x34FFE656u}},"amount":1},
                   {"id32":{{0x6833DD7Au}},"amount":0.5},{"id32":{{0xADDD8C40u}},"amount":1},
                   {"id32":{{0x565F864Cu}},"amount":99},{"id32":{{0xECD665ACu}},"amount":5}],
                 "lootedItems":[{"mixId":{{Requisition}},"amount":7}]}
                """;
            using var wire = JsonDocument.Parse(Call(service, "Mission/end", report).ToJsonString());
            var result = wire.RootElement;
            var modifier = result.GetProperty("multipliers")[0];
            var factor = rates[modifier.GetProperty("id32").GetUInt32()].GetProperty("influenceFactor").GetDouble();
            check(factor == factors[level - 1] && modifier.GetProperty("factor").GetDouble() == factor &&
                modifier.GetProperty("influenceFactor").GetDouble() == factor, $"D{level} tally and payout factors differ.");
            var credited = result.GetProperty("experience").GetInt64();
            check(credited == (long)(347 * factor) && ProfileXp(profile) - xp == credited, $"D{level} XP differs from the saved gain.");
            var loot = result.GetProperty("lootedItemRewards")[0].GetProperty("amount").GetInt64();
            var earned = result.GetProperty("rewards").EnumerateArray().Single(x => x.GetProperty("mixId").GetUInt32() == Requisition);
            var amount = earned.GetProperty("amount").GetInt64();
            check(loot == 7 && amount == (long)(600 * factor) && Held(profile, Requisition) - slips == amount + loot,
                $"D{level} requisition must include each source exactly once.");
        }
    }

    static void CheckOperationStatus(string dir, Action<bool, string> check)
    {
        var path = Path.Combine(dir, "status-settings.json");
        var folder = Directory.CreateDirectory(Path.Combine(dir, "status-receipts")).FullName;
        using var profile = ProfileStore.Open(Path.Combine(dir, "status-profile"));
        string? host = null;
        var service = new MissionService(profile)
        {
            MissionStatsPath = path, HostMissionValues = () => host, StatusDirectory = folder,
            ResolveMissionScope = (_, _, slot) => new(1, slot == 0 ? 1751374118u : 3347495776u, 3, 3)
        };
        const string local = """
            {"format":1,"mod:mission-stats":{"3:1751374118:3":{"medals":10}},
             "mod:operation-stats":{"3:3":{"medals_1":20,"medals_2":30}}}
            """;
        File.WriteAllText(path, local);
        (string Id, JsonNode Result) Win(int op, int slot)
        {
            var id = Start(service, op, slot);
            var result = Call(service, "Mission/end", $$"""
                {"operationId":{{op}},"missionIndex":{{slot}},"missionId":"{{id}}","difficultyType":3,"missionSuccess":true,
                 "badges":[{"id32":{{0x44978A41u}},"amount":1}],"lootedItems":[{"mixId":{{Medals}},"amount":1}]}
                """);
            return (id, result);
        }
        byte[] Status() => File.ReadAllBytes(Path.Combine(folder, "operation-status.v1"));
        Create(service, 921, difficulty: 3);
        var first = Win(921, 1);
        var card = Status();
        check(Amount(first.Result, Medals) == 20 && BitConverter.ToUInt32(card, 44) == 20 &&
            BitConverter.ToUInt32(card, 52) == 30, "First win uses win order, excludes looted medals and previews the next base.");
        File.WriteAllText(path, local.Replace(":20", ":99"));
        var second = Win(921, 0);
        card = Status();
        check(Amount(second.Result, Medals) == 40 && Held(profile, Medals) == 62 &&
            System.Text.Encoding.ASCII.GetString(card, 4, 36) == second.Id && BitConverter.ToUInt32(card, 44) == 20 &&
            BitConverter.ToUInt32(card, 52) == 40 && BitConverter.ToUInt32(card, 48) == EngineHash.Id32("mission_badge_operation_default_cr3_mission2"),
            "D3 operation status keeps the actual first award and includes the second mission bonus.");
        End(service, 921, 0, second.Id, difficulty: 3);
        check(Status().SequenceEqual(card) && Held(profile, Medals) == 62, "Duplicate end does not erase the card or pay twice.");
        host = local.Replace(":20", ":7");
        Create(service, 922, difficulty: 3);
        var hosted = Win(922, 1);
        check(Amount(hosted.Result, Medals) == 7 && BitConverter.ToUInt32(Status(), 44) == 7, "Host-controlled awards reach the same display.");
        profile.ApplyMissionRewards(0, new Dictionary<uint, long> { [Medals] = ProfileStore.CapOf(Medals) - Held(profile, Medals) - 4 });
        var capped = Win(922, 0);
        check(Amount(capped.Result, Medals) == 3 && BitConverter.ToUInt32(Status(), 52) == 3,
            "Win medals reflect capacity after loot.");
        Create(service, 923, difficulty: 3);
        Win(923, 0);
        check(BitConverter.ToUInt32(Status(), 44) == 0, "A full wallet shows zero.");
    }

    static void CheckRewardSource(string dir, Action<bool, string> check)
    {
        var path = Path.Combine(dir, "personal-rewards.json");
        const string personal = """
            {"format":1,"mod:mission-stats":{"3:4000000060:4":{"light_xp":9,"light_req":12,"reward_percent":200,"common_samples":3,"medals":10}},
             "mod:operation-stats":{"3:4":{"medals_1":11,"xp":8,"requisition":5}}}
            """;
        File.WriteAllText(path, personal);
        using var profile = ProfileStore.Open(Path.Combine(dir, "reward-source"));
        string? host = null;
        var service = new MissionService(profile)
        {
            MissionStatsPath = path, HostMissionValues = () => host,
            ResolveMissionScope = (_, _, _) => new(1, 4000000060, 3, 4)
        };
        JsonNode Play(int op)
        {
            Create(service, op, roster: """[{"index":0}]""");
            var id = Start(service, op, 0);
            return Call(service, "Mission/end", $$"""
                {"operationId":{{op}},"missionIndex":0,"missionId":"{{id}}","difficultyType":4,"missionSuccess":true,
                 "badges":[{"id32":{{0x44978A41u}},"amount":2}],"lootedItems":[{"mixId":{{Common}},"amount":1}]}
                """);
        }
        var own = Play(811);
        check((long)own["experience"]! == 44 && Amount(own, Requisition) == 53 && Amount(own, Medals) == 21 &&
            Amount(own, Common) == 3 && Amount(own, Common, "lootedItemRewards") == 1, "Personal rates and bonuses must stack with loot.");
        host = """
            {"format":1,"mod:mission-stats":{"3:4000000060:4":{"light_xp":0}},
             "mod:operation-stats":{"3:4":{"medals_1":0,"xp":7}}}
            """;
        var locked = Play(812);
        check((long)locked["experience"]! == 7 && Amount(locked, Requisition) == 150 && Amount(locked, Medals) == 0 &&
            Amount(locked, Common) == 0, "Host zero and unset fields must not inherit personal edits.");
        host = "";
        var plain = Play(813);
        check((long)plain["experience"]! == 15 && Amount(plain, Requisition) == 150 && Amount(plain, Medals) == 3,
            "An empty host document means defaults.");
        host = null;
        var restored = Play(814);
        check((long)restored["experience"]! == 44 && Amount(restored, Medals) == 21 && File.ReadAllText(path) == personal,
            "Leaving host control must restore personal settings without rewriting the file.");
    }

    static void CheckBadgeSettlement(string dir, Action<bool, string> check)
    {
        var table = LocalBackend.LoadStartupFixtures()["/Mission/RewardEntries"];
        var main = table.GetProperty("badges").EnumerateArray().Single(b => b.GetProperty("id32").GetUInt32() == 0x34FFE656);
        check(main.GetProperty("influence").GetInt32() == 100 && main.GetProperty("itemRewards")[0].GetProperty("amount").GetInt32() == 500,
            "The first tally needs the same primary prices as settlement.");
        using var profile = ProfileStore.Open(Path.Combine(dir, "badge-profile"));
        var service = new MissionService(profile);
        profile.ApplyMissionRewards(0, new Dictionary<uint, long> { [Requisition] = 1 });
        Create(service, 701);
        var id = Start(service, 701, 0);
        JsonNode Report(string key, int slot, string badges, bool won = true) => Call(service, "Mission/end", $$"""
            {"operationId":701,"missionIndex":{{slot}},"missionId":"{{key}}","difficultyType":4,
             "missionSuccess":{{(won ? "true" : "false")}},"badges":[{{badges}}]}
            """);
        static string Badge(uint id, int n) => $$"""{"id32":{{id}},"amount":{{n}}}""";
        var rows = string.Join(",", Badge(0x34FFE656, 1), Badge(0x6833DD7A, 2), Badge(0x44978A41, 1),
            Badge(0xECD665AC, 2), Badge(0x565F864C, 10), Badge(0x8229B00E, 1));
        var xp = ProfileXp(profile);
        var req = Held(profile, Requisition);
        var result = Report(id, 0, rows);
        var modifier = result["multipliers"]![0]!;
        check((uint)modifier["id32"]! == 0xF5B38FDE && (double)modifier["influenceFactor"]! == 1.5,
            "Debrief needs the matching difficulty modifier.");
        check((long)result["experience"]! == 382 && ProfileXp(profile) - xp == 382 &&
            Amount(result, Requisition) == 1597 && Held(profile, Requisition) - req == 1597,
            "Both returned totals must match the credited balance changes.");
        check((int)result["badges"]![0]!["amount"]! == 1 && (int)result["badges"]![0]!["itemRewards"]![0]!["amount"]! == -25,
            "The civilian count and unit penalty must stay separate.");
        check(Amount(result, Medals) == 3, "First D4 mission pays three medals.");
        var repeat = Report(id, 0, rows);
        check((long)repeat["experience"]! == 0 && Amount(repeat, Requisition) == 0 && Amount(repeat, Medals) == 0,
            "A retry must never pay badges twice.");
        var second = Report(Start(service, 701, 1), 1, Badge(0x154BD1BC, 4));
        check((long)second["experience"]! == 150 && Amount(second, Requisition) == 750 && Amount(second, Medals) == 5,
            "The report already scales special objectives by difficulty. Second D4 win pays five medals.");

        Create(service, 701);
        var lost = Report(Start(service, 701, 0), 0, string.Join(",", Badge(0x6833DD7A, 1), Badge(0x565F864C, 50),
            Badge(0xFFFAB123, 90), Badge(0xECD665AC, -1)), false);
        check((long)lost["experience"]! == 75 && Amount(lost, Requisition) == 300 && Amount(lost, Medals) == 0,
            "Failure keeps secondary credit without a time bonus or medals.");
        profile.ApplyMissionRewards(uint.MaxValue - ProfileXp(profile) - 2,
            new Dictionary<uint, long> { [Requisition] = ProfileStore.CapOf(Requisition) - Held(profile, Requisition) - 3 });
        xp = ProfileXp(profile);
        req = Held(profile, Requisition);
        var capped = Report(Start(service, 701, 1), 1, rows);
        check((long)capped["experience"]! == 2 && ProfileXp(profile) - xp == 2 && Amount(capped, Requisition) == 3 &&
            Held(profile, Requisition) - req == 3 && capped["multipliers"]!.AsArray().Count == 1,
            "The tally and payout need the credited totals even at the cap.");
    }

    static void CheckPrimaryObjectiveExperience(Action<bool, string> check)
    {
        static long Xp(int stock, uint? configured, int? primary, bool won = true) =>
            MissionService.Rewards.ExperienceWithPrimary(3, won, stock, configured, primary);

        check(Xp(2, 123, 1) == 473, "Replacing primary XP changed the base or stock optional award.");
        check(Xp(2, 0, 1) == 350, "Explicit zero also removed the stock secondary award.");
        check(Xp(2, null, 1) == 400, "Blank primary XP did not preserve the stock total.");
        check(Xp(2, 123, null) == 400 && Xp(2, 123, -1) == 400 && Xp(2, 123, 3) == 400,
            "An absent, contradictory or impossible role attestation paid a primary override.");
        check(Xp(2, 123, 0) == 400 && Xp(0, 123, 0) == 300,
            "No completed primary objective must not manufacture a primary award.");
        check(Xp(3, 123, 2) == 473 && Xp(3, 0, 2) == 350,
            "Two classified primary successes or repeated primary report entries multiplied the once-per-mission replacement.");
        check(Xp(3, 123, null) == 450,
            "Ambiguous repeated rows or steps with no verified classification must keep the stock objective total.");
        // The same definition may have different roles in different launch instances. The caller supplies each result.
        const int sharedDefinitionOccurrence = 1;
        check(Xp(sharedDefinitionOccurrence, 123, 1) == 423 && Xp(sharedDefinitionOccurrence, 123, 0) == 350,
            "Two selections with the same objective definition did not follow their own role attestations.");
        // Owner-supplied Broadcast scope, represented only as synthetic caller attestations.
        const uint broadcastDefinition = 1276162350;
        var broadcastCases = new (uint Definition, string Context, int Difficulty, int? AttestedPrimary, long Expected)[]
        {
            (broadcastDefinition, "Selected Broadcast mission", 1, 1, 273),
            (broadcastDefinition, "Selected Broadcast mission", 2, 1, 323),
            (broadcastDefinition, "Unsupported selection/difficulty pairing", 3, null, 350),
            (broadcastDefinition, "Unsupported selection/difficulty pairing", 10, null, 1550),
            (broadcastDefinition, "Synthetic different-mission optional Broadcast", 1, 0, 200),
            (broadcastDefinition, "Metropolis D2 optional Broadcast", 2, 0, 250)
        };
        foreach (var fixture in broadcastCases)
        {
            var result = MissionService.Rewards.ExperienceWithPrimary(fixture.Difficulty, true, 1, 123, fixture.AttestedPrimary);
            check(result == fixture.Expected,
                $"Broadcast definition {fixture.Definition}, {fixture.Context}, D{fixture.Difficulty}: wrong scope payout.");
        }
        check(Xp(2, 123, 1, won: false) == 250 && Xp(2, 0, 1, won: false) == 250,
            "Failure must keep the existing half-base and stock objective values, regardless of settings.");
        check(Xp(24, 123, 2) == 1323 && Xp(24, 123, 22) == 423 && Xp(24, 123, null) == 1300,
            "Primary entries did not consume the original stock cap or alter fallback correctly.");
        check(Xp(2, uint.MaxValue, 1) == uint.MaxValue && Xp(int.MaxValue, 123, 1) == 1373,
            "Large data exceeded the experience cap or overflowed.");
    }

    static void CheckDefinitionObjectiveExperience(string dir, Action<bool, string> check)
    {
        var saved = Path.Combine(dir, "definition-xp.json");
        var changes = Path.Combine(dir, "definition-xp-changes.json");
        File.WriteAllText(saved, """
            {"format":1,"mod:mission-stats":{"3:4000000060:4":{"xp":91}},
             "mod:mission-objective-xp":{
               "1011:4":{"primary":123,"primary_req":300,"req_111":0,"111":250,"112":0,"113":999,"114":999,"115":999},
               "1011:5":{"111":70},
               "1012:4":{"primary":91,"111":999,"112":56}}}
            """);
        var roles = MissionObjectiveRoles.ParseStock("25480438", "25480438", true,
            ["1011 4000000060 3 4 5 0 0000006F:2,00000070:3,00000071:1,00000072:0,00000073:4",
             "1012 4000000060 3 4 5 0 0000006F:1,00000070:3,00000071:1,00000072:0,00000073:4"]);
        using var profile = ProfileStore.Open(Path.Combine(dir, "definition-xp-profile"));
        int scopeCalls = 0;
        var service = new MissionService(profile)
        {
            MissionStatsPath = saved, MissionStatsChangesPath = changes,
            ResolveMissionScope = (_, op, _) =>
            {
                scopeCalls++;
                return new(op is 202 or 209 ? 1012u : 1011u, 4000000060, 3, op == 205 ? 11 : op == 203 ? 5 : 4);
            },
            ResolveObjectiveRoles = scope => scope.Difficulty <= 10 ? roles : null
        };
        const string objectives = """
            [{"id":111,"succeeded":true},{"id":112,"succeeded":true},{"id":113,"succeeded":true},{"id":114,"succeeded":true}]
            """;
        long Run(int operation, string rows = objectives, int difficulty = 4, bool win = true)
        {
            Create(service, operation, difficulty: difficulty);
            var before = ProfileXp(profile);
            var result = (long)End(service, operation, 0, Start(service, operation, 0), win, difficulty, rows)["experience"]!;
            check(ProfileXp(profile) - before == result, "Objective result XP did not match the credited change in XP.");
            return result;
        }

        check(Run(201) == 823, "Exact definition XP must pay main 123, major 250, optional zero and stock main step.");
        check(Run(209) == 647, "A saved exact primary must apply before clearing it.");
        File.WriteAllText(changes, """{"format":1,"changes":[{"category":"mod:mission-objective-xp","target":"1012:4","key":"primary","remove":true}]}""");
        check(Run(202) == 606, "Clearing exact primary must ignore old title-based XP while retaining stock step XP.");
        check(Run(203, difficulty: 5) == 720, "Another difficulty must use its own major value and stock main/optional/step.");
        check(Run(204, """[{"id":111,"succeeded":false},{"id":112,"succeeded":false},{"id":114,"succeeded":true}]""") == 523,
            "Failed side entries must not pay a configured amount.");
        check(Run(205, difficulty: 11) == MissionService.Rewards.Experience(11, true, 4), "Unattested D11 must keep stock.");
        check(Run(206, """[{"id":111,"succeeded":true},{"id":111,"succeeded":true}]""") == 500,
            "Duplicate report IDs must not pay a configured side amount.");
        check(Run(207, rows: """[{"id":115,"succeeded":true},{"id":112,"succeeded":true}]""") == 450,
            "Class 4 must keep stock while an unambiguous completed optional objective uses configured zero.");
        check(Run(208, win: false) == 550, "A completed side override must replace its own stock award on a lost mission only.");
        check(scopeCalls == 9, "Resolving exact objective XP should reuse the same deployment lookup as other mission rewards.");
        Create(service, 210);
        var id = Start(service, 210, 0);
        var result = Call(service, "Mission/end", $$"""
            {"operationId":210,"missionIndex":0,"missionId":"{{id}}","difficultyType":4,"missionSuccess":true,
             "objectives":{{objectives}},"badges":[{"id32":{{0x34FFE656u}},"amount":1},{"id32":{{0x6833DD7Au}},"amount":2},
             {"id32":{{0x44978A41u}},"amount":1},{"id32":{{0xECD665ACu}},"amount":1}]}
            """);
        check((long)result["experience"]! == 597 && Amount(result, Requisition) == 900,
            "Exact objective prices must preserve outposts, extraction and the difficulty factor.");
    }

    static long ProfileXp(ProfileStore profile) => profile.TryGetResponse("/Progression", out var reply)
        ? reply.GetProperty("experience").GetInt64() : throw new InvalidDataException("No progression result.");

    static void CheckReportedExperience(string dir, Action<bool, string> check)
    {
        var rules = Path.Combine(dir, "reported-xp.json");
        File.WriteAllText(rules, """{"format":1,"mod:operation-stats":{"3:4":{"xp":41}}}""");
        using var profile = ProfileStore.Open(Path.Combine(dir, "reported-xp-profile"));
        var service = new MissionService(profile) { MissionStatsPath = rules };

        // Two completed objectives, then a final mission with one objective and an operation bonus.
        Create(service, 310);
        var before = ProfileXp(profile);
        var first = End(service, 310, 0, Start(service, 310, 0), objectives: """[{"succeeded":true},{"succeeded":true}]""");
        check((long)first["experience"]! == 500 && ProfileXp(profile) - before == 500, "Mission result omitted base or objective XP.");
        before = ProfileXp(profile);
        var finalId = Start(service, 310, 1);
        var final = End(service, 310, 1, finalId);
        check((long)final["experience"]! == 491 && ProfileXp(profile) - before == 491, "Mission result omitted operation XP.");

        profile.ApplyMissionRewards(uint.MaxValue - ProfileXp(profile) - 3, new Dictionary<uint, long>());
        Create(service, 311, roster: """[{"index":0}]""");
        before = ProfileXp(profile);
        var cappedId = Start(service, 311, 0);
        var capped = End(service, 311, 0, cappedId);
        check(ProfileXp(profile) - before == 3 && (long)capped["experience"]! == 3,
            "Mission result reported nominal XP instead of the three XP credited before the cap.");
        var replay = End(service, 311, 0, cappedId);
        check((long)replay["experience"]! == 0 && ProfileXp(profile) == uint.MaxValue, "Repeated result reported uncredited XP.");
    }

    static void CheckReportedItems(string dir, Action<bool, string> check)
    {
        var rules = Path.Combine(dir, "reported-items.json");
        File.WriteAllText(rules, """
            {"format":1,"mod:mission-stats":{"3:4000000060:4":{
              "common_samples":7,"rare_samples":7,"super_samples":7,"medals":7,"requisition":7,"forge_credits":7}}}
            """);
        using var profile = ProfileStore.Open(Path.Combine(dir, "reported-items-profile"));
        var service = new MissionService(profile)
        {
            MissionStatsPath = rules, ResolveMissionScope = (_, _, _) => new(1, 4000000060, 3, 4)
        };
        uint[] ids = [Common, Rare, Super, Medals, Requisition, Forge];
        profile.ApplyMissionRewards(0, ids.ToDictionary(id => id, id => ProfileStore.CapOf(id) - 3));
        Create(service, 320);
        var before = ids.ToDictionary(id => id, id => Held(profile, id));
        var result = End(service, 320, 0, Start(service, 320, 0));
        foreach (var id in ids)
            check(Held(profile, id) - before[id] == 3 && Amount(result, id) + Amount(result, id, "lootedItemRewards") == 3,
                $"Mission result for item {id} did not match the three credited items.");
        var full = End(service, 320, 1, Start(service, 320, 1));
        foreach (var id in ids)
            check(Amount(full, id) == 0 && Amount(full, id, "lootedItemRewards") == 0, $"A full inventory still reported item {id} as credited.");

        using var mixed = ProfileStore.Open(Path.Combine(dir, "mixed-items-profile"));
        var session = new MissionService(mixed)
        {
            MissionStatsPath = rules, ResolveMissionScope = (_, _, _) => new(1, 4000000060, 3, 4)
        };
        Create(session, 322);
        var mission = Start(session, 322, 0);
        var pickup = $$"""{"missionId":"{{mission}}","activityId32":{{MissionService.ForgeCreditsActivity}},"objectId":67}""";
        Call(session, "Mission/Activity", pickup);
        var collected = Held(mixed, Forge);
        var report = $$"""
            {"operationId":322,"missionIndex":0,"missionId":"{{mission}}","difficultyType":4,"missionSuccess":true,
             "lootedItems":[{"mixId":{{Medals}},"amount":2},{"mixId":{{Forge}},"amount":50}],
             "heavyLootedItems":[{"mixId":{{Requisition}},"amount":3}]}
            """;
        var reply = Call(session, "Mission/end", report);
        check(Amount(reply, Medals, "lootedItemRewards") == 2 && Amount(reply, Medals) == 11 && Held(mixed, Medals) == 13,
            "Extracted medals did not stack with the completion award.");
        check(Held(mixed, Requisition) == 10 && Amount(reply, Requisition) == 7 && reply["lootedHeavyItemRewards"]!.AsArray().Count == 0,
            "Heavy loot was lost or reported under the wrong source.");
        Call(session, "Mission/Activity", pickup);
        var balances = (Held(mixed, Medals), Held(mixed, Requisition));
        var replay = Call(session, "Mission/end", report);
        check(collected > 0 && Held(mixed, Forge) == collected + 7 && Amount(reply, Forge) == 7,
            "A pickup was replaced or counted again at completion.");
        check(balances == (Held(mixed, Medals), Held(mixed, Requisition)) && replay["lootedItemRewards"]!.AsArray().Count == 0,
            "Replayed extraction credited items twice.");

        using var loot = ProfileStore.Open(Path.Combine(dir, "reported-loot-profile"));
        loot.ApplyMissionRewards(0, new Dictionary<uint, long> { [Common] = ProfileStore.CapOf(Common) - 1 });
        var stock = new MissionService(loot);
        Create(stock, 321);
        var stockResult = End(stock, 321, 0, Start(stock, 321, 0));
        check(Amount(stockResult, Common, "lootedItemRewards") == 1 && Held(loot, Common) == ProfileStore.CapOf(Common),
            "Partially credited loot did not stay in the extracted-items result.");
    }

    static void CheckOperationReceipts(string dir, Action<bool, string> check)
    {
        var rules = Path.Combine(dir, "operation-receipt-rules.json");
        File.WriteAllText(rules, """{"format":1,"mod:operation-stats":{"3:1":{"forge_credits":10}}}""");
        var profileDir = Path.Combine(dir, "operation-receipt-profile");
        MissionService Service(ProfileStore p) => new(p) { MissionStatsPath = rules };
        static void CreateScoped(MissionService service, int id, long seed, int placement = 7, int slots = 1)
        {
            var roster = slots == 1 ? """[{"index":0}]""" : """[{"index":0},{"index":1}]""";
            Call(service, "Create", $$"""
                {"operations":[{"id":{{id}},"seed":{{seed}},"warId":801,"planetIndex":23,"campaignId":111,
                "placementNodeIndex":{{placement}},"race":3,"difficulty":1,"missions":{{roster}}}]}
                """);
        }

        static JsonNode Finish(MissionService service, int id, int slot, string mission) => End(service, id, slot, mission, difficulty: 1);

        using (var p = ProfileStore.Open(profileDir))
        {
            var s = Service(p);
            CreateScoped(s, 2, -62000000001);
            var won = Start(s, 2, 0);
            check(Amount(Finish(s, 2, 0, won), Forge) == 10 && Held(p, Forge) == 10, "First scoped operation did not pay.");
            check(Amount(Finish(s, 2, 0, won), Forge) == 0, "A replay paid operation credits.");
        }
        using (var p = ProfileStore.Open(profileDir))
        {
            var s = Service(p);
            CreateScoped(s, 2, 62000000002);
            check(Amount(Finish(s, 2, 0, Start(s, 2, 0)), Forge) == 10 && Held(p, Forge) == 20,
                "A new operation in another session lost its credits because it reused operation ID 2.");
            CreateScoped(s, 2, 62000000002);
            check(Amount(Finish(s, 2, 0, Start(s, 2, 0)), Forge) == 0, "Recreating a completed operation paid again.");
            CreateScoped(s, 20, -62000000001);
            check(Amount(Finish(s, 20, 0, Start(s, 20, 0)), Forge) == 0, "The same operation paid again after reassigning its request ID.");
            CreateScoped(s, 2, 62000000002, placement: 8);
            check(Amount(Finish(s, 2, 0, Start(s, 2, 0)), Forge) == 10, "A different placement with the same seed did not pay.");
            CreateScoped(s, 3, 1003, slots: 2);
            check(Amount(Finish(s, 3, 0, Start(s, 3, 0)), Forge) == 0, "An incomplete operation paid.");
            CreateScoped(s, 4, 1004, slots: 2);
            Finish(s, 4, 0, Start(s, 4, 0));
            Call(s, "Abandon", """{"operationIds":[4]}""");
            Create(s, 5, difficulty: 1, roster: """[{"index":0}]""");
            check(Amount(Finish(s, 5, 0, Start(s, 5, 0)), Forge) == 10, "Legacy Create behavior changed.");
        }
        using (var p = ProfileStore.Open(profileDir))
        {
            var s = Service(p);
            CreateScoped(s, 4, 1003, slots: 2);
            check(Amount(Finish(s, 4, 1, Start(s, 4, 1)), Forge) == 10, "A reopened operation did not resume saved wins.");
            CreateScoped(s, 3, 1004, slots: 2);
            check(Amount(Finish(s, 3, 1, Start(s, 3, 1)), Forge) == 0, "An abandoned operation resumed under another request ID.");
            CreateScoped(s, 6, 1006, slots: 2);
            Finish(s, 6, 0, Start(s, 6, 0));
            CreateScoped(s, 6, 1006);
            check(Amount(Finish(s, 6, 0, Start(s, 6, 0)), Forge) == 0, "Changing the roster let an incomplete operation pay.");
            CreateScoped(s, 5, 1005);
            check(Amount(Finish(s, 5, 0, Start(s, 5, 0)), Forge) == 10, "A legacy numeric receipt blocked a distinct typed operation.");
        }
    }

    static void CheckFailedAbandoned(MissionService service, Action<bool, string> check)
    {
        Create(service, 103);
        var lost = End(service, 103, 0, Start(service, 103, 0), win: false);
        check((long)lost["experience"]! == MissionService.Rewards.Experience(4, false, 1) && Amount(lost, Medals) == 0 && Amount(lost, Forge) == 0 && Amount(lost, Common) == 0,
            "A lost mission paid completion items or discarded stock XP mechanics.");
        End(service, 103, 0, Start(service, 103, 0));
        check(Amount(End(service, 103, 1, Start(service, 103, 1)), Forge) == 3, "A failed operation later awarded a completion bonus.");
        Create(service, 104);
        End(service, 104, 0, Start(service, 104, 0));
        Call(service, "Abandon", """{"operationIds":[104]}""");
        Create(service, 104);
        check(Amount(End(service, 104, 1, Start(service, 104, 1)), Forge) == 3, "An abandoned operation paid a completion bonus.");
        Create(service, 110);
        var receipt = Start(service, 110, 0);
        var mismatched = End(service, 110, 1, receipt);
        check((long)mismatched["experience"]! == 0 && mismatched["rewards"]!.AsArray().Count == 0, "A mismatched slot spent a pending receipt.");
        var changed = End(service, 110, 0, receipt, difficulty: 5);
        check((long)changed["experience"]! == 0 && changed["rewards"]!.AsArray().Count == 0, "Conflicting difficulty spent a pending receipt.");
        check(Amount(End(service, 110, 0, receipt), Forge) == 3, "An inconsistent report prevented the legitimate payout.");
        Create(service, 111, roster: """[{"index":0},{"index":0}]""");
        check(Amount(End(service, 111, 0, Start(service, 111, 0)), Forge) == 0, "A duplicate roster slot was trusted.");
        Create(service, 112);
        var noResult = Start(service, 112, 0);
        Call(service, "Mission/end", $$"""{"operationId":112,"missionIndex":0,"missionId":"{{noResult}}","objectives":[{"succeeded":true}]}""");
        check(Amount(End(service, 112, 1, Start(service, 112, 1)), Forge) == 3, "A nested objective success completed an operation.");
        Create(service, 113);
        End(service, 113, 0, Start(service, 113, 0));
        Create(service, 113, roster: """[{"index":0},{"index":2}]""");
        check(Amount(End(service, 113, 2, Start(service, 113, 2)), Forge) == 3, "Different rosters combined into an operation bonus.");
    }
}
