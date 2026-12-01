using HellForge.Core;

// Settings > Mission Rewards (HellForge.Core MissionRewardTable): the defaults are the rules from before the setting, only
// changes reach the file, and a bad file never stops a mission from paying.
static class MissionRewardTests
{
    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        test("Mission rewards: the defaults are the old rules", () =>
        {
            var table = new MissionRewardTable();
            check(table.IsDefault, "A new table has changes.");
            var d1 = table.For(1);
            var d11 = table.For(11);
            check(d1 == new DifficultyReward(2, 150, 200), $"D1 pays {d1}.");
            check(d11 == new DifficultyReward(15, 2250, 2200), $"D11 pays {d11}.");
            check(table.For(0).Experience == 100 && table.For(0).Requisition == 200, "A mission without a difficulty pays differently.");
        });
        test("Mission rewards: Accelerated Progression sets all 33 values and Default Progression removes them", () =>
        {
            var fast = MissionRewardTable.AcceleratedProgression();
            check(fast.For(1) == new DifficultyReward(2, 200, 400), $"Accelerated D1 pays {fast.For(1)}.");
            check(fast.For(4) == new DifficultyReward(8, 800, 1600), $"Accelerated D4 pays {fast.For(4)}.");
            check(fast.For(11) == new DifficultyReward(50, 5000, 10000), $"Accelerated D11 pays {fast.For(11)}.");
            check(!fast.IsDefault && new MissionRewardTable().IsDefault, "A preset is not told from the defaults.");
            var again = MissionRewardTable.Parse(fast.ToJson());
            for (var d = 1; d <= 11; d++) check(again.For(d) == fast.For(d), $"Accelerated D{d} did not survive saving.");
        });
        test("Mission rewards: only changes are saved, and the file is gone when none are left", () =>
        {
            var path = Path.Combine(Directory.CreateDirectory(Path.Combine(root, "mission-rewards")).FullName, MissionRewardTable.FileName);
            var table = new MissionRewardTable();
            table.Set(10, new(Medals: 12, Experience: 1800, Requisition: 2000));
            table.Save(path);
            var back = MissionRewardTable.Load(path);
            check(back.For(10) == new DifficultyReward(12, 1800, 2000), $"The saved D10 came back as {back.For(10)}.");
            check(!File.ReadAllText(path).Contains("\"requisition\""), "A value equal to its default was saved.");
            check(back.For(9) == new MissionRewardTable().For(9), "An untouched difficulty changed.");
            table.Set(10, new());
            table.Save(path);
            check(!File.Exists(path), "The file stayed with every value at its default.");
        });
        test("Mission rewards: a bad file keeps the defaults for what it cannot read", () =>
        {
            var problems = new List<string>();
            var table = MissionRewardTable.Parse("""{"difficulties":{"3":{"medals":99999,"experience":-5,"requisition":900},"12":{"medals":1},"x":{}}}""", problems.Add);
            check(table.For(3) == new DifficultyReward(MissionRewardTable.MaxMedals, 300, 900), $"D3 pays {table.For(3)}.");
            check(problems.Count == 4, $"{problems.Count} problems were named: {string.Join(" | ", problems)}");
            check(MissionRewardTable.Parse("not json", problems.Add).IsDefault, "Invalid JSON changed the rewards.");
            check(MissionRewardTable.Load(Path.Combine(root, "mission-rewards", "missing.json")).IsDefault, "A missing file changed the rewards.");
        });
    }
}
