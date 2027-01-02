using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;
using MissionPickupTable = HellForge.Core.MissionPickupTable;
using PickupKind = HellForge.Core.PickupKind;

// Settings > Mission Pickups in the backend: a pile pays the amount of this machine's own table, wherever it was picked up.
// What a game's own backend answers for a pile (the amount the game shows every player) is that backend's table; the
// profile of a player whose game did not pick it up is credited from its own table. The file is read again when it changes.
static class MissionPickupPayoutTests
{
    const ulong HostId = 76561198000000011, JoinerId = 76561198000000012;
    const uint Wallet = PaidContentSet.ForgeCreditsWallet;

    sealed class Machine : IDisposable
    {
        public readonly ProfileStore Store = ProfileStore.Open(null, "starter");
        public readonly PickupRelay Relay = new();
        public readonly MissionService Missions;
        public readonly List<string> Log = [];
        public readonly string File;

        public Machine(string folder, string? json, HellForge.Core.ModRewards.Merged? mods = null)
        {
            File = Path.Combine(Directory.CreateDirectory(folder).FullName, HellForge.Core.MissionPickupSettings.FileName);
            if (json != null) System.IO.File.WriteAllText(File, json);
            Missions = new MissionService(Store, Relay) { PickupSettings = new MissionPickupSource(File, line => { lock (Log) Log.Add(line); }, mods) };
        }

        public long Held(uint mixId) => Store.Current()["inventory"]!["items"]!.AsArray().OfType<JsonObject>()
            .Where(i => (uint)long.Parse(i["mixId"]!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture) == mixId)
            .Sum(i => long.Parse(i["amount"]!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture));

        // The reply's amounts, one per participant, for a pile this machine's game picked up.
        public long[] PickUp(string mission, uint activity, long pile)
        {
            using var body = JsonDocument.Parse("{\"missionId\":\"" + mission + "\",\"activityId32\":" + activity + ",\"objectId\":" + pile +
                ",\"participants\":[" + HostId + "," + JoinerId + "],\"gmiStr\":\"\"}");
            var rewards = (JsonArray)Missions.Handle("/Operation/Mission/Activity", body.RootElement).Reply["rewards"]!;
            return rewards.Select(r => long.Parse(r!["rewards"]![0]!["amount"]!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture)).ToArray();
        }

        public bool Logged(string text) { lock (Log) return Log.Any(l => l.Contains(text, StringComparison.Ordinal)); }

        public void Dispose() => Store.Dispose();
    }

    // The player's file with the custom page chosen.
    static string Own(MissionPickupTable table) => new HellForge.Core.MissionPickupSettings { Custom = true, Own = table }.ToJson();

    // The first pile id that pays the default amount of a kind's tier.
    static long PileFor(PickupKind kind, int tier)
    {
        for (long pile = 1; ; pile++)
        {
            var paid = kind switch
            {
                PickupKind.ForgeCredits => MissionService.Rewards.ForgeCredits(pile),
                PickupKind.Medals => MissionService.Rewards.MedalPickup(pile),
                _ => MissionService.Rewards.RequisitionPickup(pile)
            };
            if (paid == MissionPickupTable.Default(kind, tier)) return pile;
        }
    }

    static uint Activity(PickupKind kind) => kind switch
    {
        PickupKind.ForgeCredits => MissionService.ForgeCreditsActivity,
        PickupKind.Medals => MissionService.MedalsActivity,
        _ => MissionService.RequisitionActivity
    };

    static uint Held(PickupKind kind) => kind switch
    {
        PickupKind.ForgeCredits => Wallet,
        PickupKind.Medals => MissionService.MedalsMixId,
        _ => MissionService.RequisitionMixId
    };

    public static void Run(string root, Action<bool, string> check)
    {
        var folder = Path.Combine(root, "mission-pickups-payout");
        var fast = MissionPickupTable.AcceleratedPickups();

        // Without a file a pile pays what it always did.
        using (var plain = new Machine(Path.Combine(folder, "plain"), null))
        {
            var before = plain.Held(Wallet);
            plain.PickUp("m1", MissionService.ForgeCreditsActivity, 123456);
            check(plain.Held(Wallet) - before == MissionService.Rewards.ForgeCredits(123456), "Mission pickups: a pile did not pay its default amount without a file.");
        }

        // Every amount of every kind, changed: a pile pays the amount of its place, once, and the reply names the same.
        using (var player = new Machine(Path.Combine(folder, "fast"), Own(fast)))
        {
            var every = true;
            foreach (var kind in Enum.GetValues<PickupKind>())
                for (var tier = 0; tier < MissionPickupTable.Tiers(kind); tier++)
                {
                    // A receipt is the mission and the pile, and a real pile id is unique, so each pile gets a mission of its own.
                    var pile = PileFor(kind, tier);
                    var mission = $"every-{kind}-{tier}";
                    var before = player.Held(Held(kind));
                    var reply = player.PickUp(mission, Activity(kind), pile);
                    var want = fast.Amount(kind, tier);
                    var paid = player.Held(Held(kind)) - before;
                    if (paid != want || reply.Length != 2 || reply.Any(a => a != want))
                    {
                        every = false;
                        check(false, $"Mission pickups: {kind} amount {tier + 1} (pile {pile}) paid {paid} and replied [{string.Join(",", reply)}], not {want}.");
                    }
                    if (player.PickUp(mission, Activity(kind), pile).Length != 0 || player.Held(Held(kind)) - before != want)
                    {
                        every = false;
                        check(false, $"Mission pickups: a {kind} pile paid twice.");
                    }
                }
            check(every, "Mission pickups: a pile did not pay its changed amount.");
            check(player.Logged("Forge Credits pile") && player.Logged("this game picked it up"), "Mission pickups: the log does not name a pile this game picked up.");
        }

        // A host with its own amounts, and a joiner with the defaults: the host's backend answers its own amount for every player
        // named; the joiner's backend, told of the pile, credits the joiner's profile from its own table.
        using (var host = new Machine(Path.Combine(folder, "host"), Own(fast)))
        using (var joiner = new Machine(Path.Combine(folder, "joiner"), null))
        {
            host.Relay.Paid += pickup => joiner.Relay.Credit!(pickup);
            var pile = PileFor(PickupKind.ForgeCredits, 3);
            var reply = host.PickUp("m2", MissionService.ForgeCreditsActivity, pile);
            check(reply.Length == 2 && reply.All(a => a == 200), $"Mission pickups: the host's reply named [{string.Join(",", reply)}], not its own 200 for both.");
            check(host.Held(Wallet) == 200, "Mission pickups: the host's profile was not paid its own amount.");
            check(joiner.Held(Wallet) == 100, $"Mission pickups: the joiner's profile holds {joiner.Held(Wallet)}, not its own 100.");
            check(joiner.Logged("another player's game picked it up") && joiner.Logged("amount 100"), "Mission pickups: the joiner's log does not say which table paid.");
            check(!joiner.Relay.Credit!(new PickupRelay.Pickup("m2", pile, MissionService.ForgeCreditsActivity, [HostId, JoinerId])) && joiner.Held(Wallet) == 100,
                "Mission pickups: a relayed pile paid the joiner twice.");

            // And the other way round: the joiner's game picks up, the joiner's amounts are the reply, the host pays itself.
            joiner.Relay.Paid += pickup => host.Relay.Credit!(pickup);
            var medalPile = PileFor(PickupKind.Medals, 2);
            var medals = host.Held(MissionService.MedalsMixId);
            var medalReply = joiner.PickUp("m3", MissionService.MedalsActivity, medalPile);
            check(medalReply.All(a => a == 5) && joiner.Held(MissionService.MedalsMixId) == 5, "Mission pickups: the joiner's own pickup did not pay its default 5 medals.");
            check(host.Held(MissionService.MedalsMixId) - medals == 10, "Mission pickups: the host was not credited its own 10 medals for the joiner's pile.");
        }

        // A hand edit counts without a restart; a deleted file gives the defaults back.
        using (var live = new Machine(Path.Combine(folder, "live"), null))
        {
            var pile = PileFor(PickupKind.Requisition, 0);
            check(live.Missions.PickUp(pile) == 50, "Mission pickups: the defaults did not pay 50 requisition.");
            File.WriteAllText(live.File, """{"custom":true,"requisition":{"1":75}}""");
            File.SetLastWriteTimeUtc(live.File, DateTime.UtcNow.AddMinutes(1));
            check(live.Missions.PickUp(PileFor(PickupKind.Requisition, 0)) == 75, "Mission pickups: a changed file was not read again.");
            check(live.Logged("the player's own amounts"), "Mission pickups: the log does not say when the file changed.");
            File.WriteAllText(live.File, "{}");
            File.SetLastWriteTimeUtc(live.File, DateTime.UtcNow.AddMinutes(2));
            check(live.Missions.PickUp(PileFor(PickupKind.Requisition, 0)) == 50 && live.Logged("Mission pickups: the defaults."), "Mission pickups: a file with no changes did not pay the defaults.");
            File.WriteAllText(live.File, """{"custom":true,"requisition":{"1":75}}""");
            File.SetLastWriteTimeUtc(live.File, DateTime.UtcNow.AddMinutes(3));
            check(live.Missions.PickUp(PileFor(PickupKind.Requisition, 0)) == 75, "Mission pickups: a second change was not read again.");
            File.Delete(live.File);
            check(live.Missions.PickUp(PileFor(PickupKind.Requisition, 0)) == 50, "Mission pickups: a deleted file did not restore the defaults.");
        }

        // What the session's mods set counts for a player on the default page, whatever their own amounts are, and for no one else.
        var mods = new HellForge.Core.ModRewards.Merged(new Dictionary<string, decimal> { ["pickups.requisition.1"] = 60, ["killPenalty"] = 5 }, ["Some Mod"]);
        foreach (var (name, json, want) in new[] { ("mods", null, 60), ("mods-kept", """{"requisition":{"1":75}}""", 60), ("mods-own", """{"custom":true,"requisition":{"1":75}}""", 75), ("mods-own-default", """{"custom":true}""", 50) })
            using (var modded = new Machine(Path.Combine(folder, name), json, mods))
            {
                var paid = modded.Missions.PickUp(PileFor(PickupKind.Requisition, 0));
                check(paid == want && modded.Held(MissionService.RequisitionMixId) == want, $"Mission pickups: with a mod, {name} paid {paid}, not {want}.");
                check(modded.Logged(want == 60 ? "the defaults, with 1 set by mods. Mods with rewards or pickups: Some Mod." : "the player's own amounts"), $"Mission pickups: the log of {name} does not say whose amounts count.");
            }

        HighValue(root, check);

        // A file that cannot be read pays the defaults and says so; it does not stop a pile.
        using (var broken = new Machine(Path.Combine(folder, "broken"), "{ not json"))
        {
            var pile = PileFor(PickupKind.Medals, 1);
            check(broken.PickUp("m5", MissionService.MedalsActivity, pile).All(a => a == 2), "Mission pickups: a broken file stopped a pile or changed its amount.");
            check(broken.Logged("not valid JSON"), "Mission pickups: a broken file was not named in the log.");
        }
    }

    const uint Egg = 0xFF13E111, Data = 0x90BFB6A6;
    static readonly uint[] SampleIds = [0xEDF6EAF5, 0xB1ED1C41, 0xDAC0E9DB];

    // A won mission whose report names what was carried out of it.
    static JsonElement MissionEnd(string mission, string carried, ulong[] squad, int picked = 3) => JsonDocument.Parse("{\"missionId\":\"" + mission + "\",\"difficultyType\":5,\"missionSuccess\":true,\"objectives\":[],\"badges\":[],\"participants\":[" +
        string.Join(',', squad.Select(id => "{\"platformAccountId\":\"" + id + "\",\"extracted\":true,\"lootedItems\":[{\"mixId\":3992382197,\"amount\":" + picked + "}],\"progressedPackages\":[]}")) + "],\"heavyLootedItems\":" + carried + "}").RootElement;

    // High-Value Pickups: the samples each one is worth, once a mission, and the reply's list in the shape the client reads.
    public static void HighValue(string root, Action<bool, string> check)
    {
        var folder = Path.Combine(root, "high-value-payout");
        var fast = MissionPickupTable.AcceleratedPickups();
        var some = new MissionPickupTable();
        some.SetSamples(HellForge.Core.SampleKind.Super, 7);
        some.SetSamples(HellForge.Core.SampleKind.Rare, 0);
        var none = new MissionPickupTable();
        foreach (var kind in Enum.GetValues<HellForge.Core.SampleKind>()) none.SetSamples(kind, 0);
        var mods = new HellForge.Core.ModRewards.Merged(new Dictionary<string, decimal> { ["pickups.highValue.common"] = 9 }, ["Some Mod"]);
        foreach (var (name, json, mod, carried, want, ids) in new (string, string?, HellForge.Core.ModRewards.Merged?, string, long[], uint[])[]
        {
            ("default", null, null, $"[{Egg}]", [0, 4, 2], [Egg]), ("data", null, null, $"[{Data}]", [0, 4, 2], [Data]),
            // a number over 2^31 may come signed
            ("signed", null, null, $"[{unchecked((int)Data)}]", [0, 4, 2], [Data]), ("two", null, null, $"[{Egg},{Egg}]", [0, 8, 4], [Egg]),
            ("both", null, null, $"[{Egg},{Data}]", [0, 8, 4], [Egg, Data]), ("fast", Own(fast), null, $"[{Egg}]", [8, 6, 4], [Egg]),
            ("some", Own(some), null, $"[{Egg}]", [0, 0, 7], [Egg]), ("none", Own(none), null, $"[{Egg}]", [0, 0, 0], []),
            ("mods", null, mods, $"[{Data}]", [9, 4, 2], [Data]), ("mods-own", Own(some), mods, $"[{Data}]", [0, 0, 7], [Data]),
            // not one HellForge knows, not an item at all, and the empty list of most missions
            ("unknown", null, null, "[3903086602,1]", [0, 0, 0], []), ("odd", null, null, """["4279492881",null,1.5,{"mixId":3992382197,"amount":2}]""", [0, 0, 0], []),
            // a real id after non-numeric slots is still found (numbers are kept before the first four are taken); a zero
            // slot and a value past uint are dropped, not truncated onto a real id
            ("buried", null, null, """["4279492881",null,1.5,{"mixId":3992382197,"amount":2},""" + Data + "]", [0, 4, 2], [Data]),
            ("zero", null, null, "[0]", [0, 0, 0], []), ("oversize", null, null, $"[{(long)Egg + 0x100000000L}]", [0, 0, 0], []),
            ("empty", null, null, "[]", [0, 0, 0], [])
        })
            using (var player = new Machine(Path.Combine(folder, name), json, mod))
            {
                var mission = Guid.NewGuid().ToString();
                var before = SampleIds.Select(player.Held).ToArray();
                var reply = player.Missions.Handle("/Operation/Mission/end", MissionEnd(mission, carried, [HostId])).Reply;
                var paid = SampleIds.Select((id, i) => player.Held(id) - before[i]).ToArray();
                // the three common samples picked up one by one are apart
                check(paid[0] == want[0] + 3 && paid[1] == want[1] && paid[2] == want[2], $"High-Value Pickups: {name} paid {string.Join(", ", paid)} samples, not {string.Join(", ", want)} with 3 common more.");
                var shown = reply["lootedHeavyItemRewards"]!.AsArray();
                check(shown.Select(item => item!["id32"]!.GetValue<uint>()).SequenceEqual(ids) && shown.All(item => item!.AsObject().Count == 2 && item["rewards"]!.AsArray().Count > 0), $"High-Value Pickups: the reply of {name} names other items: {shown.ToJsonString()}");
                check(SampleIds.Select(id => shown.SelectMany(item => item!["rewards"]!.AsArray()).Where(r => r!["mixId"]!.GetValue<uint>() == id).Sum(r => r!["amount"]!.GetValue<long>())).SequenceEqual(want),
                    $"High-Value Pickups: the reply of {name} shows other samples than were paid: {shown.ToJsonString()}");
                check(reply["lootedItemRewards"]!.ToJsonString() == """[{"mixId":3992382197,"amount":3}]""", $"High-Value Pickups: {name} is also among the samples picked up one by one.");
                check(player.Logged("carried out:") == ids.Length > 0 || name == "none", $"High-Value Pickups: the log of {name} does not say what was carried out.");
                var again = player.Missions.Handle("/Operation/Mission/end", MissionEnd(mission, carried, [HostId])).Reply;
                check(again["lootedHeavyItemRewards"]!.AsArray().Count == 0 && SampleIds.Select((id, i) => player.Held(id) - before[i]).SequenceEqual(paid), $"High-Value Pickups: {name} paid twice for one mission.");
            }

        // The whole squad gets them: the host's backend tells the joiner's how many samples the mission paid.
        var log = new System.Collections.Concurrent.ConcurrentQueue<string>();
        var network = new HellForge.LocalBackend.Multiplayer.InMemoryNetwork();
        const ulong hostId = 0x110000100000041, guestId = 0x110000100000042;
        using (var host = new PickupShareTests.Machine(network, hostId, log, Directory.CreateDirectory(Path.Combine(folder, "squad-host")).FullName))
        using (var guest = new PickupShareTests.Machine(network, guestId, log, Directory.CreateDirectory(Path.Combine(folder, "squad-guest")).FullName))
        {
            host.Lobby.FromLocal(MultiplayerTests.Create("create", hostId));
            check(host.Inbox.TryTake(out var created, TimeSpan.FromSeconds(5)), "High-Value Pickups: no lobby.");
            guest.Lobby.FromLocal(MultiplayerTests.Join("join", guestId, created!.Text(4)));
            check(PickupShareTests.Eventually(() => host.Settlements.PeerConfirmed(guestId) && guest.Settlements.PeerConfirmed(hostId)), "High-Value Pickups: the joiner is not in the lobby.");
            var before = SampleIds.Select(id => (Host: host.Held(id), Guest: guest.Held(id))).ToArray();
            var mission = host.Missions.Handle("/Operation/Mission/Start", JsonDocument.Parse("{}").RootElement).Reply["missionId"]!.ToString();
            host.Missions.Handle("/Operation/Mission/end", MissionEnd(mission, $"[{Data}]", [hostId, guestId]));
            long[] want = [6, 4, 2];
            check(PickupShareTests.Eventually(() => SampleIds.Select((id, i) => guest.Held(id) - before[i].Guest).SequenceEqual(want)) && SampleIds.Select((id, i) => host.Held(id) - before[i].Host).SequenceEqual(want),
                "High-Value Pickups: the host and the joiner did not both get 6 common, 4 rare and 2 super samples.");
            // more samples than a profile holds are cut to that: the joiner's result would be refused whole
            mission = host.Missions.Handle("/Operation/Mission/Start", JsonDocument.Parse("{}").RootElement).Reply["missionId"]!.ToString();
            host.Missions.Handle("/Operation/Mission/end", MissionEnd(mission, $"[{Data}]", [hostId, guestId], picked: 900));
            check(PickupShareTests.Eventually(() => guest.Held(SampleIds[0]) == 500 && guest.Held(SampleIds[1]) - before[1].Guest == 8), "High-Value Pickups: the joiner is not paid for a mission with more samples than a profile holds.");
            // a host who can hold no more still brings the joiner theirs
            host.Store.TryChange((_, items) => { foreach (var id in SampleIds) ProfileStore.AddItem(items, id, 500); return true; });
            mission = host.Missions.Handle("/Operation/Mission/Start", JsonDocument.Parse("{}").RootElement).Reply["missionId"]!.ToString();
            host.Missions.Handle("/Operation/Mission/end", MissionEnd(mission, $"[{Data}]", [hostId, guestId]));
            check(PickupShareTests.Eventually(() => guest.Held(SampleIds[1]) - before[1].Guest == 12 && guest.Held(SampleIds[2]) - before[2].Guest == 6) && SampleIds.Select(host.Held).SequenceEqual([500L, 250, 100]),
                "High-Value Pickups: a joiner of a host with full samples is not paid.");
        }
    }

    // A requisition pile, picked up by a machine's game on a fresh mission each time.
    static long PickUp(this MissionService missions, long pile)
    {
        using var body = JsonDocument.Parse("{\"missionId\":\"live-" + Guid.NewGuid().ToString("N") + "\",\"activityId32\":" + MissionService.RequisitionActivity + ",\"objectId\":" + pile +
            ",\"participants\":[" + HostId + "],\"gmiStr\":\"\"}");
        var rewards = (JsonArray)missions.Handle("/Operation/Mission/Activity", body.RootElement).Reply["rewards"]!;
        return long.Parse(rewards[0]!["rewards"]![0]!["amount"]!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture);
    }
}
