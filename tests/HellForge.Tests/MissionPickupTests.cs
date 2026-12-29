using HellForge.Core;

// Settings > Mission Pickups (HellForge.Core MissionPickupSettings): the defaults are the amounts from before the setting, the
// odds do not move, only changes reach the file, and a bad file never stops a pile from paying.
static class MissionPickupTests
{
    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        test("Mission pickups: the defaults are the old amounts, at the old odds", () =>
        {
            var table = new MissionPickupTable();
            check(table.IsDefault, "A new table has changes.");
            int[] forge = [10, 20, 50, 100], medals = [1, 2, 5], slips = [50, 100, 200];
            for (var t = 0; t < 4; t++) check(table.Amount(PickupKind.ForgeCredits, t) == forge[t], $"Forge Credits amount {t + 1} is {table.Amount(PickupKind.ForgeCredits, t)}.");
            for (var t = 0; t < 3; t++)
            {
                check(table.Amount(PickupKind.Medals, t) == medals[t], $"Medals amount {t + 1} is {table.Amount(PickupKind.Medals, t)}.");
                check(table.Amount(PickupKind.Requisition, t) == slips[t], $"Requisition amount {t + 1} is {table.Amount(PickupKind.Requisition, t)}.");
            }
            // The bucket a pile hashes to (0 to 99) picks its amount; these are the cut-offs HellForge always had.
            uint[] edges = [0, 74, 75, 91, 92, 97, 98, 99];
            int[] forgeWant = [10, 10, 20, 20, 50, 50, 100, 100];
            for (var i = 0; i < edges.Length; i++)
                check(table.Pays(PickupKind.ForgeCredits, edges[i]) == forgeWant[i], $"Forge Credits at bucket {edges[i]} pay {table.Pays(PickupKind.ForgeCredits, edges[i])}.");
            uint[] threeEdges = [0, 74, 75, 94, 95, 99];
            int[] medalWant = [1, 1, 2, 2, 5, 5], slipWant = [50, 50, 100, 100, 200, 200];
            for (var i = 0; i < threeEdges.Length; i++)
            {
                check(table.Pays(PickupKind.Medals, threeEdges[i]) == medalWant[i], $"Medals at bucket {threeEdges[i]} pay {table.Pays(PickupKind.Medals, threeEdges[i])}.");
                check(table.Pays(PickupKind.Requisition, threeEdges[i]) == slipWant[i], $"Requisition at bucket {threeEdges[i]} pays {table.Pays(PickupKind.Requisition, threeEdges[i])}.");
            }
            foreach (var kind in Enum.GetValues<PickupKind>())
                check(Enumerable.Range(0, MissionPickupTable.Tiers(kind)).Sum(t => MissionPickupTable.Chance(kind, t)) == 100, $"The odds of {kind} do not add up to 100.");
        });
        test("Mission pickups: Accelerated Pickups sets all ten amounts and Default Pickups removes them", () =>
        {
            var fast = MissionPickupTable.AcceleratedPickups();
            int[] forge = [25, 50, 100, 200], medals = [2, 5, 10], slips = [100, 250, 500];
            for (var t = 0; t < 4; t++) check(fast.Amount(PickupKind.ForgeCredits, t) == forge[t], $"Accelerated Forge Credits {t + 1} is {fast.Amount(PickupKind.ForgeCredits, t)}.");
            for (var t = 0; t < 3; t++)
            {
                check(fast.Amount(PickupKind.Medals, t) == medals[t], $"Accelerated medals {t + 1} is {fast.Amount(PickupKind.Medals, t)}.");
                check(fast.Amount(PickupKind.Requisition, t) == slips[t], $"Accelerated requisition {t + 1} is {fast.Amount(PickupKind.Requisition, t)}.");
            }
            check(!fast.IsDefault && new MissionPickupTable().IsDefault, "A preset is not told from the defaults.");
            // The odds belong to the table, not to the amounts: a pile keeps its amount's place.
            check(fast.Pays(PickupKind.ForgeCredits, 80) == 50 && fast.Pays(PickupKind.Medals, 99) == 10 && fast.Pays(PickupKind.Requisition, 0) == 100, "Accelerated amounts moved the odds.");
            var again = MissionPickupSettings.Parse(new MissionPickupSettings { Own = fast }.ToJson()).Own;
            foreach (var kind in Enum.GetValues<PickupKind>())
                for (var t = 0; t < MissionPickupTable.Tiers(kind); t++) check(again.Amount(kind, t) == fast.Amount(kind, t), $"Accelerated {kind} {t + 1} did not survive saving.");
        });
        test("Mission pickups: a High-Value Pickup's samples are the live game's, can be changed, and are kept by name", () =>
        {
            static int[] Worth(MissionPickupTable table) => [.. Enum.GetValues<SampleKind>().Select(table.Samples)];
            var table = new MissionPickupTable();
            check(Worth(table).SequenceEqual([0, 4, 2]) && table.IsDefault, "The default is not 0 common, 4 rare and 2 super samples.");
            check(Worth(MissionPickupTable.AcceleratedPickups()).SequenceEqual([8, 6, 4]), "Accelerated is not 8 common, 6 rare and 4 super samples.");
            table.SetSamples(SampleKind.Common, 12);
            table.SetSamples(SampleKind.Rare, 4);
            table.SetSamples(SampleKind.Super, 0);
            var text = new MissionPickupSettings { Custom = true, Own = table }.ToJson();
            check(!table.IsDefault && text.Contains("\"common\": 12") && text.Contains("\"super\": 0") && !text.Contains("rare"), "The file does not hold the changes, or holds more: " + text);
            check(Worth(MissionPickupSettings.Parse(text).Own).SequenceEqual([12, 4, 0]), "Changed samples did not survive saving.");
            table.SetSamples(SampleKind.Common, null);
            table.SetSamples(SampleKind.Super, 2);
            check(table.IsDefault, "The defaults typed back in are still changes.");
            foreach (var kind in Enum.GetValues<SampleKind>()) table.SetSamples(kind, int.MaxValue);
            check(Worth(table).SequenceEqual([500, 250, 100]), "Samples went over what a profile holds.");
            var problems = new List<string>();
            table = MissionPickupSettings.Parse("""{"highValue":{"common":9,"rare":-1,"super":101,"1":5}}""", problems.Add).Own;
            check(Worth(table).SequenceEqual([9, 4, 100]) && problems.Count == 3, $"Bad samples were taken, or not named: {string.Join(" | ", problems)}");
        });
        test("Mission pickups: only changes are saved, and the file is gone when none are left", () =>
        {
            var path = Path.Combine(Directory.CreateDirectory(Path.Combine(root, "mission-pickups")).FullName, MissionPickupSettings.FileName);
            var table = new MissionPickupTable();
            table.Set(PickupKind.ForgeCredits, 3, 150);
            table.Set(PickupKind.Medals, 0, 1);
            table.Set(PickupKind.Requisition, 2, 0);
            new MissionPickupSettings { Own = table }.Save(path);
            var back = MissionPickupSettings.Load(path).Own;
            check(back.Amount(PickupKind.ForgeCredits, 3) == 150 && back.Amount(PickupKind.Requisition, 2) == 0, "A saved amount did not come back.");
            check(back.Amount(PickupKind.ForgeCredits, 0) == 10 && back.Amount(PickupKind.Medals, 1) == 2, "An untouched amount changed.");
            var text = File.ReadAllText(path);
            check(!text.Contains("\"medals\""), "An amount equal to its default was saved.");
            check(text.Contains("\"4\": 150") && text.Contains("\"3\": 0"), "The file does not number the amounts from 1: " + text);
            table.Set(PickupKind.ForgeCredits, 3, null);
            table.Set(PickupKind.Requisition, 2, 200);
            new MissionPickupSettings { Own = table }.Save(path);
            check(!File.Exists(path), "The file stayed with every amount at its default.");
        });
        test("Mission pickups: an amount is kept within what a profile holds", () =>
        {
            // What a profile holds is the same for a reward and a pickup.
            check(MissionPickupTable.Max(PickupKind.Medals) == 250 && MissionPickupTable.Max(PickupKind.Requisition) == 50_000 &&
                MissionPickupTable.Max(PickupKind.ForgeCredits) == 10_000, "The caps are not the profile's.");
            var table = new MissionPickupTable();
            table.Set(PickupKind.Medals, 2, 9999);
            table.Set(PickupKind.Requisition, 0, -4);
            table.Set(PickupKind.ForgeCredits, 1, int.MaxValue);
            check(table.Amount(PickupKind.Medals, 2) == MissionPickupTable.MaxMedals, "Medals went over their cap.");
            check(table.Amount(PickupKind.Requisition, 0) == 0, "A negative amount was kept.");
            check(table.Amount(PickupKind.ForgeCredits, 1) == MissionPickupTable.MaxForgeCredits, "Forge Credits went over their cap.");
            var threw = false;
            try { table.Set(PickupKind.Medals, 3, 1); } catch (ArgumentOutOfRangeException) { threw = true; }
            check(threw, "A fourth medals amount was accepted.");
        });
        test("Mission pickups: a bad file keeps the defaults for what it cannot read", () =>
        {
            var problems = new List<string>();
            var table = MissionPickupSettings.Parse("""{"forgeCredits":{"1":30,"2":-5,"9":7,"x":1,"3":"many"},"medals":{"3":99999},"gold":{"1":1},"requisition":[1]}""", problems.Add).Own;
            check(table.Amount(PickupKind.ForgeCredits, 0) == 30, "A good amount beside bad ones was lost.");
            check(table.Amount(PickupKind.ForgeCredits, 1) == 20 && table.Amount(PickupKind.ForgeCredits, 2) == 50, "A bad amount did not stay at its default.");
            check(table.Amount(PickupKind.Medals, 2) == MissionPickupTable.MaxMedals, "An amount over its cap was not cut to it.");
            check(problems.Count == 7, $"{problems.Count} problems were named: {string.Join(" | ", problems)}");
            check(MissionPickupSettings.Parse("not json", problems.Add).IsDefault, "Invalid JSON changed the amounts.");
            problems.Clear();
            check(MissionPickupSettings.Parse("""{"medals":{"1":4,"1":5}}""", problems.Add).IsDefault && problems.Count == 1, "A repeated amount changed the amounts or was not named.");
            check(MissionPickupSettings.Parse("""{"medals":{"1":4},"medals":{"2":9}}""", problems.Add).IsDefault && problems.Count == 2, "A repeated section changed the amounts or was not named.");
            check(MissionPickupSettings.Parse("[1,2]", problems.Add).IsDefault && MissionPickupSettings.Parse("null", problems.Add).IsDefault, "A file that is not an object changed the amounts.");
            check(MissionPickupSettings.Load(Path.Combine(root, "mission-pickups", "missing.json")).IsDefault, "A missing file changed the amounts.");
            var big = Path.Combine(Directory.CreateDirectory(Path.Combine(root, "mission-pickups")).FullName, "big.json");
            File.WriteAllText(big, "{\"medals\":{\"1\":4}}" + new string(' ', 64 * 1024));
            check(MissionPickupSettings.Load(big, problems.Add).IsDefault, "A file over its size cap was read.");
        });
        test("Mission pickups: the player's own amounts count only on the custom page, and are kept while it is not chosen", () =>
        {
            var path = Path.Combine(Directory.CreateDirectory(Path.Combine(root, "mission-pickups-custom")).FullName, MissionPickupSettings.FileName);
            var settings = new MissionPickupSettings { Own = MissionPickupTable.AcceleratedPickups() };
            settings.Save(path);
            var back = MissionPickupSettings.Load(path);
            check(!back.Custom && back.Own.Amount(PickupKind.Medals, 2) == 10 && back.InUse(ModRewards.Merged.None).IsDefault, "The player's amounts count on the default page, or were lost.");
            settings.Custom = true;
            settings.Save(path);
            back = MissionPickupSettings.Load(path);
            check(back.Custom && back.InUse(ModRewards.Merged.None).Amount(PickupKind.Medals, 2) == 10, "The player's amounts do not count on the custom page.");
            new MissionPickupSettings { Custom = true }.Save(path);
            check(File.Exists(path) && MissionPickupSettings.Load(path).Custom, "The custom page is forgotten when its amounts are the defaults.");
            var problems = new List<string>();
            check(!MissionPickupSettings.Parse("""{"custom":"yes"}""", problems.Add).Custom && problems.Count == 1, "A bad custom switch was taken, or not named.");
        });
    }
}
