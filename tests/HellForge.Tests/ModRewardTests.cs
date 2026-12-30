using System.Text.Json;
using HellForge.Core;

// Mission rewards a mod sets (HellForge.Core ModRewards): the names are those of mission-rewards.json, a mistake refuses the
// file and says what is wrong, the later mod wins, and they never change the player's own values.
static class ModRewardTests
{
    static Dictionary<string, decimal> Read(string rewards)
    {
        using var json = JsonDocument.Parse($$"""{"format":1,"rewards":{{rewards}}}""");
        return ModRewards.Parse(json.RootElement);
    }

    static string Refused(string file)
    {
        using var json = JsonDocument.Parse(file);
        try { ModRewards.Parse(json.RootElement); return "taken"; }
        catch (InvalidDataException error) { return error.Message; }
    }

    static string MakeMod(string folder, string id, string rewards, string more = "")
    {
        var mod = Directory.CreateDirectory(Path.Combine(folder, id)).FullName;
        File.WriteAllText(Path.Combine(mod, ModCatalog.ManifestName), $$"""{"format":1,"id":"{{id}}","name":"{{id}} name","version":"1"{{more}}}""");
        File.WriteAllText(Path.Combine(mod, ModRewards.FileName), rewards);
        return mod;
    }

    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        test("Mod rewards: every value has a name, and the name is the one the player's file uses", () =>
        {
            check(RewardValues.All.Count == 13 * 2 + 2 + 11 + 27, $"There are {RewardValues.All.Count} names.");
            foreach (var value in RewardValues.All.Values)
            {
                // one value changed alone, saved as the player's own and read back, is the same table
                var table = new RewardTable();
                value.Set(table, 77);
                var saved = new MissionRewardSettings { Own = table }.ToJson();
                using var json = JsonDocument.Parse(saved);
                var node = json.RootElement.GetProperty("rewards");
                foreach (var step in value.Name.Split('.')) node = node.ValueKind == JsonValueKind.Array ? node[int.Parse(step) - 1] : node.GetProperty(step);
                check(node.GetDecimal() == 77, $"{value.Name} is not where the player's file has it: {saved}");
            }
        });
        test("Mod rewards: a file sets the values it names and leaves the rest", () =>
        {
            var values = Read("""{"prices":{"timeLeft":{"experience":2},"sideObjective":{"experience":60,"requisition":0}},"multipliers":{"11":7.5},"medals":{"11":[16,20,24],"3":[5]},"killPenalty":15}""");
            var table = ModRewards.Merge([new("a", "A", values)]).Table();
            check(values.Count == 9 && table.Price(RewardKind.TimeLeft) == new RewardPrice(2, 4) && table.Price(RewardKind.SideObjective) == new RewardPrice(60, 0) &&
                table.Multiplier(11) == 7.5m && table.Multiplier(10) == 4 && table.Medals(11, 3) == 24 && table.Medals(3, 1) == 5 && table.Medals(3, 2) == 4 &&
                table is { KillPenalty: 15, LostPercent: 100 }, "A value a file sets does not count, or another one changed.");
        });
        test("Mod rewards: a mistake refuses the file and says what it takes", () =>
        {
            foreach (var (file, why) in new[]
            {
                ("""{"rewards":{"killPenalty":1}}""", "it needs \"format\": 1"), ("""{"format":2,"rewards":{"killPenalty":1}}""", "it needs \"format\": 1"),
                ("""{"format":1}""", "it has no \"rewards\" or \"pickups\" object"), ("""{"format":1,"rewards":{}}""", "it sets no reward or pickup"), ("[]", "it needs \"format\": 1"),
                ("""{"format":1,"rewards":{"killPenalty":1},"loot":{}}""", "it has no \"loot\": it takes format, rewards, pickups"),
                ("""{"format":1,"pickups":{"gold":{"1":5}}}""", "\"pickups\" has no \"gold\": it takes forgeCredits, medals, requisition, highValue"), ("""{"format":1,"pickups":{"highValue":{"1":5}}}""", "\"pickups.highValue\" has no \"1\": it takes common, rare, super"),
                ("""{"format":1,"pickups":{"highValue":{"super":101}}}""", "\"pickups.highValue.super\" is a whole number from 0 to 100"),
                ("""{"format":1,"pickups":{"medals":{"4":5}}}""", "\"pickups.medals\" has no \"4\": it takes 1, 2, 3"), ("""{"format":1,"pickups":{"medals":[1,2,3]}}""", "\"pickups.medals\" is an object with any of 1, 2, 3"),
                ("""{"format":1,"pickups":{"medals":{"3":251}}}""", "\"pickups.medals.3\" is a whole number from 0 to 250"), ("""{"format":1,"pickups":{"forgeCredits":{"1":1.5}}}""", "\"pickups.forgeCredits.1\" is a whole number from 0 to 10000"),
                ("""{"format":1,"pickups":{}}""", "it sets no reward or pickup"),
                ("""{"format":1,"rewards":{"multiplers":{"11":7}}}""", "\"rewards\" has no \"multiplers\": it takes prices, killPenalty, lostMissionPercent, multipliers, medals"),
                ("""{"format":1,"rewards":{"multipliers":{"12":7}}}""", "\"multipliers\" has no \"12\": it takes 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11"),
                ("""{"format":1,"rewards":{"multipliers":7}}""", "\"multipliers\" is an object with any of 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11"),
                ("""{"format":1,"rewards":{"prices":{"timeLeft":2}}}""", "\"prices.timeLeft\" is an object with any of experience, requisition"),
                ("""{"format":1,"rewards":{"prices":{"timeLeft":{"medals":2}}}}""", "\"prices.timeLeft\" has no \"medals\": it takes experience, requisition"),
                ("""{"format":1,"rewards":{"medals":{"3":[1,2,3]}}}""", "\"medals.3\" is a list of 1 to 2 numbers, one for each mission of the operation"),
                ("""{"format":1,"rewards":{"medals":{"1":3}}}""", "\"medals.1\" is a list of 1 number, one for each mission of the operation"),
                ("""{"format":1,"rewards":{"medals":{"3":[1,"two"]}}}""", "\"medals.3.2\" is a whole number from 0 to 250"),
                ("""{"format":1,"rewards":{"killPenalty":-5}}""", "\"killPenalty\" is a whole number from 0 to 999"), ("""{"format":1,"rewards":{"killPenalty":1.5}}""", "\"killPenalty\" is a whole number from 0 to 999"),
                ("""{"format":1,"rewards":{"killPenalty":1e40}}""", "\"killPenalty\" is a whole number from 0 to 999"),
                ("""{"format":1,"rewards":{"multipliers":{"5":101}}}""", "\"multipliers.5\" is a number from 0 to 100"), ("""{"format":1,"rewards":{"killPenalty":1,"killPenalty":2}}""", "\"killPenalty\" is set twice")
            })
                check(Refused(file) == why, $"{file} is refused with: {Refused(file)}");
        });
        test("Mod rewards: a mod of rewards alone is a mod, each player's own, and waits for a session's start", () =>
        {
            var example = ModCatalog.Parse(Path.GetFullPath("examples/mods/rewards-example"), EntityProfile.Current);
            check(example.HasRewards && example.Gameplay && example.Coop == CoopTier.PerPlayer && !ModCatalog.Counted(example) && !example.NeedsLoader, "The example is not a per-player gameplay mod, or needs the loader.");
            check(LiveModPlan.Why(example)?.Contains("mission rewards", StringComparison.Ordinal) == true, "A rewards mod can change while the game runs.");
            var (mods, problems) = ModRewards.Load([example]);
            var table = ModRewards.Merge(mods).Table();
            check(ModRewards.Merge(mods).Pickups() is var piles && piles.Amount(PickupKind.ForgeCredits, 3) == 150 && piles.Amount(PickupKind.Medals, 2) == 8 && piles.Samples(SampleKind.Super) == 3, "The example does not set the pickups it says.");
            check(problems.Count == 0 && table.Multiplier(11) == 7 && table.Medals(11, 2) == 20 && table.KillPenalty == 15 && table.Price(RewardKind.TimeLeft) == new RewardPrice(2, 4) &&
                table.Price(RewardKind.Eradicate) == new RewardPrice(25, 125), "The example does not set what it says: " + string.Join(" | ", problems));
        });
        test("Mod rewards: mods apply in load order, a conflict and a broken file are named, and a mod that is off does nothing", () =>
        {
            var folder = Directory.CreateDirectory(Path.Combine(root, "mod-rewards")).FullName;
            MakeMod(folder, "test.low", """{"format":1,"rewards":{"killPenalty":5,"multipliers":{"11":7,"10":5}}}""");
            MakeMod(folder, "test.high", """{"format":1,"rewards":{"killPenalty":8,"multipliers":{"10":5}}} // a comment""");
            MakeMod(folder, "test.off", """{"format":1,"rewards":{"killPenalty":99}}""");
            MakeMod(folder, "test.broken", """{"format":1,"rewards":{"nope":1}}""");
            ModSettings.SetEnabled(folder, "test.off", false);
            ModSettings.SetOrder(folder, ["test.high", "test.low", "test.off", "test.broken"]);
            var (loaded, problems) = ModCatalog.Load(folder);
            check(loaded.Count == 4 && problems.Count == 2 && problems.Contains("test.high: rewards conflict on killPenalty with test.low; test.high applies later.") &&
                problems.Any(p => p.StartsWith("test.broken name: hellforge-rewards.json: \"rewards\" has no \"nope\"", StringComparison.Ordinal) && p.EndsWith("; its rewards are not used.", StringComparison.Ordinal)),
                "The problems are: " + string.Join(" | ", problems));
            var merged = ModRewards.Merge(ModRewards.Load(ModCatalog.LoadOrder(ModCatalog.Active(loaded))).Mods);
            check(merged.Table() is { KillPenalty: 8 } table && table.Multiplier(11) == 7 && table.Multiplier(10) == 5 && merged.Mods.SequenceEqual(["test.low name", "test.high name"]), "The later mod does not win, or an earlier one's other value is lost.");
            var file = Path.Combine(folder, "mod-rewards.json");
            ModRewards.Write(file, merged);
            var back = ModRewards.ReadSession(file);
            check(back.Mods.SequenceEqual(merged.Mods) && back.Values.OrderBy(v => v.Key).SequenceEqual(merged.Values.OrderBy(v => v.Key)), "The session's file does not hold the merged values.");
            check(ModRewards.ReadSession(null).Values.Count == 0 && ModRewards.ReadSession(Path.Combine(folder, "none.json")).Values.Count == 0, "A session without the file has rewards.");
            var dup = Path.Combine(folder, "mod-rewards-dup.json");
            File.WriteAllText(dup, """{"format":1,"mods":["m"],"values":{"killPenalty":1,"killPenalty":2}}""");
            string dupResult; try { ModRewards.ReadSession(dup); dupResult = "taken"; } catch (InvalidDataException) { dupResult = "refused"; }
            check(dupResult == "refused", $"A mod-rewards file with a repeated value key is {dupResult}, not refused cleanly.");
        });
        test("Mod rewards: a file that cannot be read costs that mod its rewards, not the mods folder", () =>
        {
            var folder = Directory.CreateDirectory(Path.Combine(root, "mod-rewards-unreadable")).FullName;
            MakeMod(folder, "test.half", """{"format":1,"rewards":{"\ud800":1}}""");
            MakeMod(folder, "test.torn", """{"format":1,""");
            MakeMod(folder, "test.good", """{"format":1,"rewards":{"killPenalty":5}}""");
            var (loaded, problems) = ModCatalog.Load(folder);
            check(loaded.Count == 3 && problems.Count == 2 && problems.All(p => p.Contains("could not be read", StringComparison.Ordinal)), $"{loaded.Count} mods load, with: {string.Join(" | ", problems)}");
            check(ModRewards.Merge(ModRewards.Load(ModCatalog.LoadOrder(ModCatalog.Active(loaded))).Mods).Table().KillPenalty == 5, "Another mod's rewards were lost.");
        });
        test("Mod rewards: they change the live game's values, never the player's own", () =>
        {
            var mods = ModRewards.Merge([new("a", "A", Read("""{"medals":{"10":[50,60,70]}}"""))]);
            var settings = new MissionRewardSettings();
            settings.Own.KillPenalty = 3;
            check(settings.InUse(mods) is { KillPenalty: 25 } live && live.Medals(10, 2) == 60, "The mods' medals do not count, or the player's own values do.");
            settings.Custom = true;
            check(settings.InUse(mods) is { KillPenalty: 3 } own && own.Medals(10, 2) == 12, "A mod changed the player's own values.");
            check(!settings.ToJson().Contains("medals", StringComparison.Ordinal), "A mod's value was saved as the player's.");
        });
        test("Mod rewards: a mod sets pickup amounts, which count on the default page and never on the player's own", () =>
        {
            var folder = Directory.CreateDirectory(Path.Combine(root, "mod-pickups")).FullName;
            MakeMod(folder, "test.first", """{"format":1,"pickups":{"forgeCredits":{"4":150},"medals":{"1":3}}}""");
            MakeMod(folder, "test.second", """{"format":1,"rewards":{"killPenalty":5},"pickups":{"medals":{"1":4},"requisition":{"3":0}}}""");
            ModSettings.SetOrder(folder, ["test.second", "test.first"]);
            var (loaded, problems) = ModCatalog.Load(folder);
            check(problems.SequenceEqual(["test.second: rewards conflict on pickups.medals.1 with test.first; test.second applies later."]), "The problems are: " + string.Join(" | ", problems));
            var file = Path.Combine(folder, "mod-rewards.json");
            ModRewards.Write(file, ModRewards.Merge(ModRewards.Load(ModCatalog.LoadOrder(ModCatalog.Active(loaded))).Mods));
            var merged = ModRewards.ReadSession(file);
            var table = merged.Pickups();
            check(table.Amount(PickupKind.ForgeCredits, 3) == 150 && table.Amount(PickupKind.Medals, 0) == 4 && table.Amount(PickupKind.Requisition, 2) == 0 &&
                table.Amount(PickupKind.ForgeCredits, 0) == 10 && merged.Table() is { KillPenalty: 5, LostPercent: 100 } && merged.Count(pickups: true) == 3 && merged.Count(pickups: false) == 1, "The mods' amounts do not count, or another value changed.");
            var settings = new MissionPickupSettings();
            settings.Own.Set(PickupKind.Medals, 0, 9);
            check(settings.InUse(merged).Amount(PickupKind.Medals, 0) == 4, "The mods' amount does not count on the default page.");
            settings.Custom = true;
            check(settings.InUse(merged) is var own && own.Amount(PickupKind.Medals, 0) == 9 && own.Amount(PickupKind.ForgeCredits, 3) == 100, "A mod changed the player's own amounts.");
        });
    }
}
