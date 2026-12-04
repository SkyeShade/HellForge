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
        uint? Title(string missionId, long op, int index) => op == 108 ? null : op == 109 ? 4000000010u : 4000000060u;
        MissionService Service(ProfileStore p) => new(p)
        {
            MissionStatsPath = path, MissionStatsChangesPath = changes, ResolveMissionType = Title
        };
        var profileDir = Path.Combine(dir, "profile");
        var missionBaseXp = MissionService.Rewards.Experience(4, true, 0);
        CheckOperationReceipts(dir, check);
        string first;
        using (var p = ProfileStore.Open(profileDir))
        {
            var s = Service(p);
            Create(s, 100);
            first = Start(s, 100, 1);
            var a = End(s, 100, 1, first, objectives: """[{"succeeded":true},{"succeeded":true},{"succeeded":false}]""");
            check((long)a["experience"]! == missionBaseXp + 600 && Amount(a, Medals) == 0 && Amount(a, Requisition) == 81,
                "Objective XP replaced the total or failed to preserve the base mission XP, medals or requisition.");
            check(Amount(a, Forge) == 3 && Amount(a, Common) == 7 && Amount(a, Rare) == 5 && Amount(a, Super) == 2 &&
                Amount(a, Common, "lootedItemRewards") == 0 && Held(p, Common) == 7, "Configured sample amount was not the exact mission total.");
            check(Amount(End(s, 100, 1, first), Forge) == 0 && Held(p, Forge) == 3, "A repeated mission paid again.");
            Create(s, 107);
            End(s, 107, 1, Start(s, 107, 1));
            Create(s, 100);
            var final = End(s, 100, 0, Start(s, 100, 0));
            check(Amount(final, Forge) == 20 && Held(p, Forge) == 26,
                "The out-of-order final success did not pay exactly one operation award.");
            check((long)final["experience"]! == missionBaseXp + 600 + 41 && Amount(final, Common) == 11 && Amount(final, Super) == 3,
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
        check(Amount(bug, Forge) == 11 && (long)bug["experience"]! == missionBaseXp + 250 && Amount(bug, Medals) == 9, "Two factions' Blitz payouts leaked.");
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
        check((long)zero["experience"]! == missionBaseXp && Amount(zero, Common) == 0 && Amount(zero, Common, "lootedItemRewards") == 0,
            "Explicit zero must remove only objective XP and the configured sample payout.");
        File.WriteAllText(changes, """{"format":1,"changes":[]}""");
        Create(service, 106);
        var bad = End(service, 106, 0, Start(service, 106, 0));
        check((long)bad["experience"]! == MissionService.Rewards.Experience(4, true, 1) && Amount(bad, Rare) == 0 &&
            Amount(bad, Common) == 0 && Amount(bad, Super) == 2, "One bad setting suppressed valid siblings or was paid.");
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
