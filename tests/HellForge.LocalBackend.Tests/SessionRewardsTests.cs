using System.Collections.Concurrent;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.Core;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;

// Missions pay by the session's values (SessionRewards): the live game's, a mod's or the player's own. Checked on reports the
// game sent (their account ids replaced), in the prices the game reads at login, and in co-op, where each player's own count.
static class SessionRewardsTests
{
    const string Player = "76561190000000001";
    // A won D1 mission with 88% of its time left; a won D8 one with four side objectives, four outposts and no time left.
    const string D1 = """{"type":1,"difficultyType":1,"race":2,"objectives":[{"id":1276162350,"succeeded":true}],"operationId":2,"missionId":"MISSION","missionIndex":0,"missionSuccess":true,"badges":[{"id32":792703122,"amount":1},{"id32":1449100876,"amount":88},{"id32":889185878,"amount":1},{"id32":1624799956,"amount":1},{"id32":3973473708,"amount":1}],"participants":[{"extracted":true,"loadout":[931633769,931633769],"lootedItems":[],"platformAccountId":"76561190000000001","progressedPackages":[{"id32":1350237306,"factor":1}]}],"heavyLootedItems":[]}""";
    const string D8 = """{"type":1,"difficultyType":8,"race":2,"objectives":[{"id":3397563563,"succeeded":true},{"id":3397563563,"succeeded":true},{"id":3397563563,"succeeded":true},{"id":4173830979,"succeeded":true},{"id":3017625790,"succeeded":true},{"id":3017625790,"succeeded":true},{"id":2261774043,"succeeded":true}],"operationId":2,"missionId":"MISSION","missionIndex":0,"missionSuccess":true,"badges":[{"id32":1265652808,"amount":1},{"id32":4184186012,"amount":4},{"id32":2365423054,"amount":70},{"id32":1150782017,"amount":2},{"id32":3900407341,"amount":2},{"id32":889185878,"amount":1},{"id32":1748229498,"amount":4},{"id32":1624799956,"amount":1},{"id32":3973473708,"amount":1}],"participants":[{"extracted":true,"loadout":[400301984,400301984],"lootedItems":[{"mixId":3992382197,"amount":35},{"mixId":2985106497,"amount":30},{"mixId":3670075867,"amount":5}],"platformAccountId":"76561190000000001","progressedPackages":[{"id32":1535490275,"factor":1}]}],"heavyLootedItems":[]}""";
    const uint Main = 889185878, Side = 1748229498, Time = 1449100876, Diver = 3973473708, Killed = 0x8229B00E, HiveLord = 0xADDD8C40;

    public static async Task Run(string root, Action<bool, string> check)
    {
        Values(root, check);
        await Served(root, check);
        Coop(root, check);
    }

    static SessionRewards Of(RewardTable table) => new(table, _ => { });

    static (long XP, long R, long Medals, decimal Factor) Paid(JsonNode reply)
    {
        long Item(uint mix) => reply["rewards"]!.AsArray().Where(r => (uint)r!["mixId"]! == mix).Sum(r => (long)r!["amount"]!);
        return ((long)reply["experience"]!, Item(MissionService.RequisitionMixId), Item(MissionService.MedalsMixId), (decimal?)reply["multipliers"]!.AsArray().SingleOrDefault()?["factor"] ?? 1);
    }

    static void Values(string root, Action<bool, string> check)
    {
        using var store = HellForge.LocalBackend.ProfileStore.Open(Path.Combine(root, "session-rewards"));
        (long, long, long, decimal) Pay(RewardTable table, int difficulty, bool won, params (uint Id, decimal Amount)[] rows)
        {
            var body = JsonSerializer.SerializeToElement(new
            {
                missionId = Guid.NewGuid().ToString(), difficultyType = difficulty, missionSuccess = won, participants = new[] { new { platformAccountId = Player } },
                badges = rows.Select(r => new { id32 = r.Id, amount = r.Amount })
            });
            return Paid(new MissionService(store) { SessionRewards = Of(table) }.Handle("/Operation/Mission/end", body).Reply);
        }
        // a full clear of D10: 540 XP and 2,560 requisition before the multiplier; Accelerated prices it at 560 XP
        (uint, decimal)[] full = [(3041491160, 1), (Main, 1), (Side, 4), (Time, 40), (Diver, 4), (2984854125, 2), (106414693, 3), (3412826211, 2), (1265668144, 1)];
        check(Pay(new(), 10, true, full) == (2160, 10240, 15, 4), $"A D10 full clear pays {Pay(new(), 10, true, full)}.");
        check(Pay(RewardTable.Accelerated(), 10, true, full) == (4480, 20480, 40, 8), $"An accelerated D10 full clear pays {Pay(RewardTable.Accelerated(), 10, true, full)}.");
        // a lost mission's share is in what is paid and in what the results screen multiplies by; a won one pays in full
        var half = new RewardTable { LostPercent = 50, KillPenalty = 0 };
        check(Pay(half, 6, false, (Side, 2), (Killed, 3)) == (100, 400, 0, 1) && Pay(half, 6, true, (Main, 1)) is (200, 1000, _, 2), "A lost mission does not pay its share, or a won one does.");
        check(Pay(new() { KillPenalty = 10 }, 5, true, (Main, 1), (Killed, 7)) is (175, 752, _, _), "The kill penalty is not the table's.");
        // A row whose amount counts the difficulty pays its own group's price, and Collect Samples' is no setting's.
        foreach (var (id, kind) in new (uint, RewardKind?)[] { (0x154BD1BC, RewardKind.SearchAndDestroy), (0xB7177842, RewardKind.Eradicate), (0xBDA0B0B3, RewardKind.RepelInvasion), (0x2C079C4A, RewardKind.Rescue), (0xF6CA6BFC, null) })
        {
            var normal = kind is RewardKind.Eradicate or null ? (200L, 1000L) : (250L, 1250L);
            var changed = new RewardTable();
            foreach (var each in new[] { RewardKind.MainObjective, RewardKind.SearchAndDestroy, RewardKind.Eradicate, RewardKind.RepelInvasion, RewardKind.Rescue })
                if (each != kind) changed.SetPrice(each, 1, 1);
            var (xp, requisition, _, _) = Pay(changed, 6, true, (id, 5));
            check((xp, requisition) == normal, $"{kind} pays {xp} and {requisition}, by another group's price.");
            if (kind is not { } own) continue;
            changed.SetPrice(own, 2, 3);
            check(Pay(changed, 6, true, (id, 5)) is (20, 30, _, _), $"{kind} does not pay its own price.");
        }
        // medals of 0 are paid as 0 and do not hide the steps after them; a win that names no step pays a changed difficulty's first
        var medals = new RewardTable();
        medals.SetMedals(5, 1, 0);
        medals.SetMedals(5, 2, 33);
        check(Pay(medals, 5, true, (Main, 1), (1495751876, 1)).Item3 == 0 && Pay(medals, 5, true, (Main, 1), (280848384, 1)).Item3 == 33 && Pay(medals, 5, true, (Main, 1)).Item3 == 0 &&
            Pay(new(), 5, true, (Main, 1)).Item3 == 5, "Changed medals are not paid by step.");
        var card = new MissionService(store) { SessionRewards = Of(medals) }.Handle("/Operation/Create",
            JsonSerializer.SerializeToElement(new { operations = new[] { new { id = 1, difficulty = 5, missions = new[] { 1, 2, 3 } } } })).Reply;
        check((long)card["operations"]![0]!["rewards"]![0]!["amount"]! == 0 + 33 + 8, "The operation's card does not add up the changed medals.");
        // no values can pay more than a profile holds
        var most = new RewardTable();
        foreach (var kind in Enum.GetValues<RewardKind>()) most.SetPrice(kind, RewardTable.MaxPrice, RewardTable.MaxPrice);
        most.SetMultiplier(9, RewardTable.MaxMultiplier);
        check(Pay(most, 9, true, (Main, 1), (Side, 100), (Time, 100)) is (MissionRewardSettings.MaxExperience, MissionRewardSettings.MaxRequisition, _, 100), "The highest values pay more than a profile holds.");
    }

    // The two reports through the backend, as the game sends them, with the session's files.
    static async Task Served(string root, Action<bool, string> check)
    {
        async Task<(JsonNode Prices, JsonNode D1, JsonNode D8, JsonNode Again, string Log)> Play(string name, string? settings, ModRewards.Merged? mods = null)
        {
            var folder = Directory.CreateDirectory(Path.Combine(root, "session-rewards-" + name)).FullName;
            var (own, modded) = (Path.Combine(folder, MissionRewardSettings.FileName), Path.Combine(folder, "mod-rewards.json"));
            if (settings != null) File.WriteAllText(own, settings);
            if (mods != null) ModRewards.Write(modded, mods);
            using var store = HellForge.LocalBackend.ProfileStore.Open(Path.Combine(folder, "profile"));
            await using var app = LocalBackend.Create(new BackendSettings(0, Path.Combine(folder, "evidence"), LoginMode.LocalSession)
            { StartupFixtures = true, Profile = store, LocalAccount = ulong.Parse(Player), Rewards = SessionRewards.Open(own, modded, folder) });
            await app.StartAsync();
            try
            {
                using var client = new HttpClient(new HttpClientHandler { UseProxy = false }) { BaseAddress = new Uri(app.Urls.Single()) };
                async Task<JsonNode> End(string report, string id)
                {
                    using var response = await client.PostAsync("/Operation/Mission/end", new StringContent(report.Replace("MISSION", id), System.Text.Encoding.UTF8, "application/json"));
                    return JsonNode.Parse(await response.EnsureSuccessStatusCode().Content.ReadAsStringAsync())!;
                }
                var prices = JsonNode.Parse(await client.GetStringAsync("/Mission/RewardEntries"))!;
                var second = Guid.NewGuid().ToString();
                return (prices, await End(D1, Guid.NewGuid().ToString()), await End(D8, second), await End(D8, second), File.ReadAllText(Path.Combine(folder, SessionRewards.LogName)));
            }
            finally { await app.StopAsync(); }
        }
        static (int XP, uint Item, int Amount)? Price(JsonNode prices, uint row) => prices["badges"]!.AsArray().SingleOrDefault(b => (uint)b!["id32"]! == row) is { } found
            ? ((int)found["influence"]!, (uint)found["itemRewards"]![0]!["mixId"]!, (int)found["itemRewards"]![0]!["amount"]!) : null;

        var live = await Play("live", null);
        check(Paid(live.D1) == (208, 902, 1, 1) && Paid(live.D8) == (1110, 5250, 7, 3), $"With the live game's values the two missions pay {Paid(live.D1)} and {Paid(live.D8)}.");
        check(Price(live.Prices, Killed) == (0, MissionService.RequisitionMixId, -25) && Price(live.Prices, 1265652808) == (0, MissionService.MedalsMixId, 7), "The prices the game reads are not the live game's.");
        check(Paid(live.Again) == (0, 0, 0, 1), "A repeated report was paid again.");
        check(live.Log.Contains("Missions pay by the live game's values.") && live.Log.Contains(" D8 won: 1110 XP, 5250 requisition, 7 medals (x3).") && live.Log.Split("D8 won").Length == 2, "The log is: " + live.Log);
        check((uint)live.D8["progressionPackageUpdates"]![0]!["id32"]! == 1535490275, "The mission's weapon earned nothing.");

        var mod = new ModRewards.Merged(new Dictionary<string, decimal> { ["multipliers.8"] = 6, ["medals.8.1"] = 0, ["killPenalty"] = 40 }, ["Some Mod"]);
        var modded = await Play("mod", """{"rewards":{"multipliers":{"8":9}}}""", mod);
        check(Paid(modded.D8) == (2220, 10500, 0, 6) && Paid(modded.D1) == Paid(live.D1), $"With a mod's values the missions pay {Paid(modded.D8)} and {Paid(modded.D1)}.");
        check(Price(modded.Prices, Killed)?.Amount == -40 && Price(modded.Prices, 1265652808) == (0, MissionService.MedalsMixId, 0), "The game is not told a mod's prices.");
        check(modded.Log.Contains("the live game's values, with 3 set by mods. Mods with rewards or pickups: Some Mod."), "The mod is not in the log: " + modded.Log);
        var own = await Play("own", """{"custom":true,"rewards":{"multipliers":{"8":2},"killPenalty":0,"prices":{"sideObjective":{"requisition":300}}}}""", mod);
        check(Paid(own.D8) == (740, 4300, 7, 2) && Price(own.Prices, Killed) == null && Price(own.Prices, Side)?.Amount == 300 && own.Log.Contains("the player's own values."),
            $"The player's own values pay {Paid(own.D8)}, or a mod changed them: {own.Log}");
        var noted = new List<string>();
        var nameless = new MissionService(HellForge.LocalBackend.ProfileStore.Open(null, "starter")) { SessionRewards = new(new RewardTable(), noted.Add) };
        nameless.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(new { missionId = "", difficultyType = 8, missionSuccess = true }));
        check(noted is ["D8 won: nothing paid, as the game's report has no usable mission id."], "A report without a mission id pays nothing, and the log says: " + string.Join(" | ", noted));
        var broken = Directory.CreateDirectory(Path.Combine(root, "session-rewards-broken")).FullName;
        File.WriteAllText(Path.Combine(broken, "mods.json"), """{"format":1,"mods":["M"],"values":{"nope":1}}""");
        check(SessionRewards.Open(null, Path.Combine(broken, "mods.json"), broken).Table.IsDefault && File.ReadAllText(Path.Combine(broken, SessionRewards.LogName)).Contains("so none count"), "A session file that cannot be read stops the backend, or counts.");
    }

    // The host's report pays each player by their own values, won and lost.
    static void Coop(string root, Action<bool, string> check)
    {
        const ulong Host = 76561190000000011, Guest = 76561190000000012;
        var log = new ConcurrentQueue<string>();
        var noted = new ConcurrentQueue<string>();
        var network = new InMemoryNetwork();
        var own = new RewardTable();
        own.SetPrice(RewardKind.SideObjective, 500, 1000);
        own.SetMultiplier(7, 1);
        using var host = new PickupShareTests.Machine(network, Host, log, Path.Combine(root, "session-rewards-host"));
        using var guest = new PickupShareTests.Machine(network, Guest, log, Path.Combine(root, "session-rewards-guest"), rewards: new(own, noted.Enqueue));
        host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
        check(host.Inbox.TryTake(out var created, TimeSpan.FromSeconds(5)), "No lobby.");
        guest.Lobby.FromLocal(MultiplayerTests.Join("join", Guest, created!.Text(4)));
        check(PickupShareTests.Eventually(() => host.Settlements.PeerConfirmed(Guest) && guest.Settlements.PeerConfirmed(Host)), "The guest did not join.");
        static long XP(PickupShareTests.Machine m) => long.Parse(m.Store.Current()["progression"]!["experience"]!.ToString());
        // D7: two side objectives, a Hive Lord and two kills. The host's (100 + 222, 400 - 50) x 2.5; the guest's (1000 + 222, 2000 - 50) x 1.
        foreach (var won in new[] { true, false })
        {
            var players = new[] { host, guest };
            var before = players.Select(m => (XP: XP(m), R: m.Held(MissionService.RequisitionMixId))).ToArray();
            host.Missions.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(new
            {
                missionId = (string)host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!,
                difficultyType = 7, missionSuccess = won, participants = new[] { Host, Guest }.Select(id => new { platformAccountId = id.ToString() }),
                badges = new[] { new { id32 = Side, amount = 2 }, new { id32 = HiveLord, amount = 1 }, new { id32 = Killed, amount = 2 } }
            }));
            check(PickupShareTests.Eventually(() => XP(guest) != before[1].XP), "The guest was not paid.");
            check(XP(host) == before[0].XP + 805 && host.Held(MissionService.RequisitionMixId) == before[0].R + 875 &&
                XP(guest) == before[1].XP + 1222 && guest.Held(MissionService.RequisitionMixId) == before[1].R + 1950, $"Each player's own values do not pay a {(won ? "won" : "lost")} mission.");
        }
        check(noted.Count(line => line.StartsWith("as a guest, D7", StringComparison.Ordinal)) == 2, "The guest's log does not have its missions.");
    }
}
