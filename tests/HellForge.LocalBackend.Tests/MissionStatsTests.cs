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
        CheckOperationReceipts(dir, check);
        CheckPrimaryObjectiveExperience(check);
        CheckDefinitionObjectiveExperience(dir, check);
        string first;
        using (var p = ProfileStore.Open(profileDir))
        {
            var s = Service(p);
            Create(s, 100);
            first = Start(s, 100, 1);
            var a = End(s, 100, 1, first, objectives: """[{"succeeded":true},{"succeeded":true},{"succeeded":false}]""");
            check(scopeReads == 1, "Mission rewards and objective XP resolved the same settlement scope more than once.");
            check((long)a["experience"]! == missionBaseXp + 100 && Amount(a, Medals) == 0 && Amount(a, Requisition) == 81,
                "Unclassified objective XP changed stock base/bonus or altered medals or requisition.");
            check(Amount(a, Forge) == 3 && Amount(a, Common) == 7 && Amount(a, Rare) == 5 && Amount(a, Super) == 2 &&
                Amount(a, Common, "lootedItemRewards") == 0 && Held(p, Common) == 7, "Configured sample amount was not the exact mission total.");
            check(Amount(End(s, 100, 1, first), Forge) == 0 && Held(p, Forge) == 3, "A repeated mission paid again.");
            Create(s, 107);
            End(s, 107, 1, Start(s, 107, 1));
            Create(s, 100);
            var final = End(s, 100, 0, Start(s, 100, 0));
            check(Amount(final, Forge) == 20 && Held(p, Forge) == 26,
                "The out-of-order final success did not pay exactly one operation award.");
            check((long)final["experience"]! == missionBaseXp + 50 + 41 && Amount(final, Common) == 11 && Amount(final, Super) == 3,
                "Operation XP and samples did not settle on the final mission.");
            check(Amount(final, Rare) == 5 && Amount(final, Medals) == 2 && Amount(final, Requisition) == 117,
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
        check(Amount(bug, Forge) == 11 && (long)bug["experience"]! == missionBaseXp + 50 && Amount(bug, Medals) == 9, "Two factions' Blitz payouts leaked.");
        Create(service, 102, difficulty: 5);
        check(Amount(End(service, 102, 0, Start(service, 102, 0), difficulty: 5), Medals) == 8, "Two difficulties' Blitz payouts leaked.");
        Create(service, 109);
        check(Amount(End(service, 109, 0, Start(service, 109, 0)), Medals) == 7, "A different named mission used the same faction's Blitz payout.");
        Create(service, 108);
        var unknown = End(service, 108, 0, Start(service, 108, 0));
        check((long)unknown["experience"]! == MissionService.Rewards.Experience(4, true, 1) && Amount(unknown, Forge) == 0 &&
            Amount(unknown, Medals) == MissionService.Rewards.Medals(4) && Amount(unknown, Common, "lootedItemRewards") == 2,
            "An unresolved mission title borrowed mission stats or lost stock loot.");
        CheckFailedAbandoned(service, check);
        File.WriteAllText(changes, """{"format":1,"changes":[{"category":"mod:mission-stats","target":"3:4000000060:4","key":"medals","value":12}]}""");
        Create(service, 105);
        check(Amount(End(service, 105, 0, Start(service, 105, 0)), Medals) == 12, "A sandbox F8 save was ignored until exit.");
        File.WriteAllText(changes, """{"format":1,"changes":[{"category":"mod:mission-stats","target":"3:4000000060:4","key":"medals","remove":true}]}""");
        check(Amount(End(service, 105, 1, Start(service, 105, 1)), Medals) == MissionService.Rewards.Medals(4) + 2, "F8 Reset did not restore stock mission medals independently of the operation reward.");
        File.WriteAllText(path, """{"format":1,"mod:mission-stats":{"3:4000000060:4":{"xp":-4,"rare_samples":"12","common_samples":1.5,"super_samples":2}}}""");
        File.WriteAllText(changes, """{"format":1,"changes":[{"category":"mod:mission-stats","target":"3:4000000060:4","key":"xp","value":0},{"category":"mod:mission-stats","target":"3:4000000060:4","key":"common_samples","value":0}]}""");
        Create(service, 118);
        var zero = End(service, 118, 0, Start(service, 118, 0));
        check((long)zero["experience"]! == missionBaseXp + 50 && Amount(zero, Common) == 0 && Amount(zero, Common, "lootedItemRewards") == 0,
            "Unclassified zero XP must keep stock XP while zero samples removes only its sample payout.");
        File.WriteAllText(changes, """{"format":1,"changes":[]}""");
        Create(service, 106);
        var bad = End(service, 106, 0, Start(service, 106, 0));
        check((long)bad["experience"]! == MissionService.Rewards.Experience(4, true, 1) && Amount(bad, Rare) == 0 &&
            Amount(bad, Common) == 0 && Amount(bad, Super) == 2, "One bad setting suppressed valid siblings or was paid.");
    }

    // Synthetic role attestations exercise only the arithmetic. They do not describe the game's report schema.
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
               "1011:4":{"primary":123,"111":250,"112":0,"113":999,"114":999,"115":999},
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
            return (long)End(service, operation, 0, Start(service, operation, 0), win, difficulty, rows)["experience"]!;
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
