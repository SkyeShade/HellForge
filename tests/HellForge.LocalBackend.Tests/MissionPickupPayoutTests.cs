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

        // A file that cannot be read pays the defaults and says so; it does not stop a pile.
        using (var broken = new Machine(Path.Combine(folder, "broken"), "{ not json"))
        {
            var pile = PileFor(PickupKind.Medals, 1);
            check(broken.PickUp("m5", MissionService.MedalsActivity, pile).All(a => a == 2), "Mission pickups: a broken file stopped a pile or changed its amount.");
            check(broken.Logged("not valid JSON"), "Mission pickups: a broken file was not named in the log.");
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
