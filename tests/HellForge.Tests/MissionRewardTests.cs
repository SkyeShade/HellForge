using HellForge.Core;

// The player's mission rewards (HellForge.Core MissionRewardSettings): the defaults are the live game's values, only changes
// reach the file, and a bad file never stops a mission from paying.
static class MissionRewardTests
{
    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        test("Mission rewards: the defaults are the live game's values", () =>
        {
            var table = new RewardTable();
            check(new MissionRewardSettings() is { IsDefault: true, Custom: false } && table.IsDefault, "New settings have changes, or are the player's own.");
            check(table.Price(RewardKind.MainObjective) == new RewardPrice(100, 500) && table.Price(RewardKind.TimeLeft) == new RewardPrice(1, 4) &&
                table.Price(RewardKind.MegaOutpost) == new RewardPrice(40, 200) && table.Price(RewardKind.HiveLord) == new RewardPrice(222, 0), "A price is not the live game's.");
            check(table is { KillPenalty: 25, LostPercent: 100 }, "A kill's penalty or a lost mission's share is not the live game's.");
            check(table.Multiplier(3) == 1.25m && table.Multiplier(10) == 4 && table.Multiplier(11) == 6, "A multiplier is something else.");
            check(table.Medals(10, 1) == 9 && table.Medals(10, 3) == 15 && table.Medals(10, 9) == 15 && table.Medals(1, 2) == 1 && table.Medals(11, 3) == 20, "The medals by mission are something else.");
        });
        test("Mission rewards: Accelerated sets multipliers, medals, four XP prices and the kill penalty, and survives saving", () =>
        {
            var fast = RewardTable.Accelerated();
            check(fast.Price(RewardKind.SmallOutpost) == new RewardPrice(10, 50) && fast.Price(RewardKind.MediumOutpost) == new RewardPrice(20, 100) &&
                fast.Price(RewardKind.LargeOutpost) == new RewardPrice(30, 150) && fast.Price(RewardKind.MegaOutpost) == new RewardPrice(40, 200) &&
                fast.Price(RewardKind.DiverExtracted) == new RewardPrice(10, 50) && fast.Price(RewardKind.MainObjective) == new RewardPrice(100, 500), "An accelerated price is something else.");
            check(fast.Multiplier(1) == 1 && fast.Multiplier(2) == 1.5m && fast.Multiplier(7) == 4 && fast.Multiplier(11) == 10, "An accelerated multiplier is something else.");
            check(fast.Medals(1, 1) == 2 && fast.Medals(6, 3) == 18 && fast.Medals(10, 2) == 35 && fast.Medals(11, 3) == 60, "The accelerated medals are something else.");
            var again = MissionRewardSettings.Parse(new MissionRewardSettings { Custom = true, Own = fast }.ToJson()).Own;
            check(fast.KillPenalty == 10 && again.KillPenalty == 10 && again.LostPercent == 100, "The accelerated kill penalty is something else, or did not survive saving.");
            foreach (var kind in Enum.GetValues<RewardKind>()) check(again.Price(kind) == fast.Price(kind), $"The accelerated {kind} did not survive saving.");
            for (var d = 1; d <= 11; d++)
                check(again.Multiplier(d) == fast.Multiplier(d) && Enumerable.Range(1, 3).All(m => again.Medals(d, m) == fast.Medals(d, m)), $"Accelerated D{d} did not survive saving.");
        });
        test("Mission rewards: only changes are saved, they are kept while not in use, and the file is gone when none are left", () =>
        {
            var path = Path.Combine(Directory.CreateDirectory(Path.Combine(root, "mission-rewards")).FullName, MissionRewardSettings.FileName);
            var settings = new MissionRewardSettings();
            settings.Own.SetPrice(RewardKind.TimeLeft, 2, 4);
            settings.Own.SetMultiplier(11, 4.5m);
            (settings.Own.KillPenalty, settings.Own.LostPercent) = (5, 60);
            settings.Own.SetMedals(10, 3, 16);
            foreach (var custom in new[] { true, false })
            {
                settings.Custom = custom;
                settings.Save(path);
                var back = MissionRewardSettings.Load(path, problem => check(false, problem));
                check(back.Custom == custom && back.Own.Price(RewardKind.TimeLeft) == new RewardPrice(2, 4) && back.Own.Multiplier(11) == 4.5m && back.Own.Medals(10, 3) == 16 &&
                    back.Own.Medals(10, 2) == 12 && back.Own is { KillPenalty: 5, LostPercent: 60 }, "A value did not survive saving.");
            }
            check(!File.ReadAllText(path).Contains("\"requisition\""), "A value equal to its default was saved.");
            settings.Own = new();
            settings.Save(path);
            check(settings.IsDefault && !File.Exists(path), "The file stayed with every value at its default.");
        });
        test("Mission rewards: a bad file keeps the defaults for what it cannot read", () =>
        {
            var problems = new List<string>();
            var settings = MissionRewardSettings.Parse("""{"custom":"yes","rewards":{"prices":{"nope":{},"sideObjective":{"experience":60}},"multipliers":{"5":"two","6":2.5,"12":3},"medals":{"9":[1,"x",3],"8":7},"killPenalty":-25,"lostMissionPercent":250}}""", problems.Add);
            check(!settings.Custom && settings.Own.Price(RewardKind.SideObjective) == new RewardPrice(60, 200) && settings.Own.Multiplier(5) == 1.75m && settings.Own.Multiplier(6) == 2.5m &&
                settings.Own.Medals(9, 1) == 1 && settings.Own.Medals(9, 2) == 11 && settings.Own.Medals(9, 3) == 3, "What could be read does not count.");
            check(settings.Own is { KillPenalty: 25, LostPercent: 100 }, "A penalty below 0, or a share over 100%, counts.");
            check(problems.Count == 8, $"{problems.Count} problems were named: {string.Join(" | ", problems)}");
            foreach (var text in new[] { "not json", "[]", "null", "", """{"custom":true,"custom":true}""", """{"rewards":{"killPenalty":1,"killPenalty":2}}""", """{"rewards":7}""", """{"custom":true,"\ud800":1}""" })
                check(MissionRewardSettings.Parse(text, problems.Add).IsDefault, "A file that is not settings changed the rewards: " + text);
            check(MissionRewardSettings.Load(Path.Combine(root, "mission-rewards", "missing.json")).IsDefault, "A missing file changed the rewards.");
        });
    }
}
