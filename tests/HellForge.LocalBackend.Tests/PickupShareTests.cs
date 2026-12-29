using System.Collections.Concurrent;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;
using MissionPickupTable = HellForge.Core.MissionPickupTable;
using PickupKind = HellForge.Core.PickupKind;

// Pickups in co-op, end to end: a host and two joiners over the in-memory network, each with its own profile, missions and
// PickupShare. A joiner's pickup pays the host and, through it, the other joiner; the host's pays both joiners; a pile is
// paid once everywhere; a machine outside the lobby, or a frame that does not name its sender, pays nobody. The receipt
// survives a restart.
static class PickupShareTests
{
    const ulong HostId = 0x110000100000031, FirstId = 0x110000100000032, SecondId = 0x110000100000033, StrangerId = 0x110000100000034;
    const uint Wallet = PaidContentSet.ForgeCreditsWallet;

    internal sealed class Machine : IDisposable
    {
        public readonly ProfileStore Store;
        public readonly BlockingCollection<Frame> Inbox = new();
        public readonly IPeerTransport Link;
        public readonly LobbyService Lobby;
        public readonly MissionService Missions;
        public readonly MissionRewardShare Settlements;
        public Func<Frame, bool>? Drop;
        public readonly PickupShare Share;

        public Machine(InMemoryNetwork network, ulong id, ConcurrentQueue<string> log, string? directory = null, Func<IPeerTransport, IPeerTransport>? wrap = null, RegisteredItems? items = null, SessionRewards? rewards = null, HellForge.Core.LiveEditServer? live = null, string? pickups = null)
        {
            Store = ProfileStore.Open(directory, "starter");
            Link = network.Join(id);
            if (wrap != null) Link = wrap(Link);
            Lobby = new LobbyService(Link, Inbox.Add, _ => { }, "mods");
            var relay = new PickupRelay();
            var settlements = new MissionRewardRelay();
            Settlements = new MissionRewardShare(Link, Lobby, settlements, log.Enqueue, live);
            Missions = new MissionService(Store, relay, settlements) { Registered = items, LocalAccount = directory == null ? null : id, SessionRewards = rewards,
                PickupSettings = pickups == null ? null : new MissionPickupSource(pickups, line => log.Enqueue($"{id:X}: {line}")) };
            var share = Share = new PickupShare(Link, Lobby, relay, line => log.Enqueue($"{id:X}: {line}"));
            Link.Received += (peer, bytes) =>
            {
                var frame = Frame.Decode(bytes);
                if (Drop?.Invoke(frame) == true) return;
                if (frame.Type is MissionRewardShare.FrameType or MissionRewardShare.EconomyType or MissionRewardShare.WeaponFrameType or MissionRewardShare.AckType or MissionRewardShare.DisplayType or MissionRewardShare.ReadType
                    or MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType
                    or MissionRewardShare.LegacyFrameType or MissionRewardShare.LegacyEconomyType or MissionRewardShare.LegacyWeaponFrameType or MissionRewardShare.LegacyAckType) Settlements.FromPeer(peer, frame);
                else if (frame.Type.StartsWith("pickup.", StringComparison.Ordinal)) share.FromPeer(peer, frame);
                else Lobby.FromPeer(peer, frame);
            };
        }

        public long Held(uint mixId) => Store.Current()["inventory"]!["items"]!.AsArray().OfType<JsonObject>()
            .Where(i => (uint)long.Parse(i["mixId"]!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture) == mixId)
            .Sum(i => long.Parse(i["amount"]!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture));

        // This machine's game picked up a pile: Mission/Activity with the lobby's players.
        // The reply's amounts by account.
        public Dictionary<ulong, long> PickUp(string mission, uint activity, long pile, params ulong[] participants)
        {
            using var body = JsonDocument.Parse("{\"missionId\":\"" + mission + "\",\"activityId32\":" + activity + ",\"objectId\":" + pile +
                ",\"participants\":[" + string.Join(",", participants) + "],\"gmiStr\":\"\"}");
            var rewards = Missions.Handle("/Operation/Mission/Activity", body.RootElement).Reply["rewards"]!.AsArray();
            return rewards.ToDictionary(r => ulong.Parse(r!["platformAccountId"]!.GetValue<string>(), System.Globalization.CultureInfo.InvariantCulture),
                r => long.Parse(r!["rewards"]![0]!["amount"]!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture));
        }

        public void Dispose() { Store.Dispose(); Link.Dispose(); }
    }

    internal static bool Eventually(Func<bool> test)
    {
        for (var deadline = DateTime.UtcNow.AddSeconds(10); DateTime.UtcNow < deadline; Thread.Sleep(50)) if (test()) return true;
        return test();
    }

    public static void Run(string root, Action<bool, string> check)
    {
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        using var host = new Machine(network, HostId, log);
        using var first = new Machine(network, FirstId, log);
        using var second = new Machine(network, SecondId, log);
        using var stranger = new Machine(network, StrangerId, log);

        host.Lobby.FromLocal(MultiplayerTests.Create("c1", HostId));
        host.Inbox.TryTake(out var created, TimeSpan.FromSeconds(5));
        var connection = created!.Text(4);
        first.Lobby.FromLocal(MultiplayerTests.Join("j1", FirstId, connection));
        second.Lobby.FromLocal(MultiplayerTests.Join("j2", SecondId, connection));
        check(Eventually(() => host.Lobby.InHostedLobby(FirstId) && host.Lobby.InHostedLobby(SecondId) &&
            first.Lobby.HostsJoinedLobby(HostId) && second.Lobby.HostsJoinedLobby(HostId)), "Pickups: both joiners are in the host's lobby.");

        // A joiner picks up Forge Credits: its own backend, the host's and (through the host) the other joiner's keep it.
        const long Pile = 424242;
        var amount = MissionService.Rewards.ForgeCredits(Pile);
        first.PickUp("m1", MissionService.ForgeCreditsActivity, Pile, HostId, FirstId, SecondId);
        check(Eventually(() => first.Held(Wallet) == amount && host.Held(Wallet) == amount && second.Held(Wallet) == amount),
            $"A joiner's pickup pays every backend once ({amount}): first {first.Held(Wallet)}, host {host.Held(Wallet)}, second {second.Held(Wallet)}.");

        // The host picks up medals: both joiners keep them. The pile again (a retried request) pays nobody twice.
        var medals = (first.Held(MissionService.MedalsMixId), second.Held(MissionService.MedalsMixId));
        var medalAmount = MissionService.Rewards.MedalPickup(77);
        host.PickUp("m1", MissionService.MedalsActivity, 77, HostId, FirstId, SecondId);
        check(Eventually(() => first.Held(MissionService.MedalsMixId) == medals.Item1 + medalAmount && second.Held(MissionService.MedalsMixId) == medals.Item2 + medalAmount),
            "The host's medal pickup pays both joiners.");
        first.PickUp("m1", MissionService.ForgeCreditsActivity, Pile, HostId, FirstId, SecondId);
        host.PickUp("m1", MissionService.MedalsActivity, 77, HostId, FirstId, SecondId);
        Thread.Sleep(500);
        check(first.Held(Wallet) == amount && host.Held(Wallet) == amount && second.Held(Wallet) == amount &&
            second.Held(MissionService.MedalsMixId) == medals.Item2 + medalAmount, "A pile picked up again paid a backend twice.");

        // A player left out of the participants is not paid.
        host.PickUp("m1", MissionService.ForgeCreditsActivity, 5, HostId, FirstId);
        check(Eventually(() => first.Held(Wallet) == amount + MissionService.Rewards.ForgeCredits(5)), "A listed joiner was not paid.");
        Thread.Sleep(300);
        check(second.Held(Wallet) == amount, "A joiner not among the participants was paid.");

        // Outside the lobby: a stranger's frame, and a member's frame that does not name it, pay nobody.
        var frame = new Frame(PickupShare.FrameType).Add("m2").Add(9).Add(MissionService.ForgeCreditsActivity).Add(2)
            .Add(StrangerId.ToString(System.Globalization.CultureInfo.InvariantCulture)).Add(HostId.ToString(System.Globalization.CultureInfo.InvariantCulture)).Encode();
        stranger.Link.Send(HostId, frame, reliable: true);
        var unnamed = new Frame(PickupShare.FrameType).Add("m2").Add(10).Add(MissionService.ForgeCreditsActivity).Add(1)
            .Add(HostId.ToString(System.Globalization.CultureInfo.InvariantCulture)).Encode();
        first.Link.Send(HostId, unnamed, reliable: true);
        check(Eventually(() => log.Count(l => l.Contains("not in a lobby with this one", StringComparison.Ordinal)) >= 2) && host.Held(Wallet) == amount + MissionService.Rewards.ForgeCredits(5),
            "A pickup from outside the lobby, or not naming its sender, paid the host.");
        first.Link.Send(HostId, new Frame(PickupShare.FrameType).Add("m2").Add("x").Encode(), reliable: true);
        check(Eventually(() => log.Any(l => l.Contains("malformed", StringComparison.Ordinal))), "A malformed pickup frame was not dropped.");

        // The receipt is saved with the profile: after a restart the same pile adds nothing.
        var profileDir = Path.Combine(root, "pickup-receipts-" + Guid.NewGuid().ToString("N")[..8]);
        try
        {
            using (var store = ProfileStore.Open(profileDir, "starter"))
                check(store.ApplyPickup("m3", 1, Wallet, 10) && !store.ApplyPickup("m3", 1, Wallet, 10), "A pile's receipt did not hold.");
            using (var reopened = ProfileStore.Open(profileDir))
                check(!reopened.ApplyPickup("m3", 1, Wallet, 10) && reopened.ApplyPickup("m3", 2, Wallet, 10), "A pile's receipt did not survive a restart.");
        }
        finally { Directory.Delete(profileDir, recursive: true); }
        OwnAmounts(root, check);
    }

    // Each player with their own Mission Pickups: whoever picks a pile up, the reply names every player's own amount, so each
    // game shows what that player's profile is paid.
    static void OwnAmounts(string root, Action<bool, string> check)
    {
        var folder = Directory.CreateDirectory(Path.Combine(root, "pickup-own-amounts")).FullName;
        string Table(string name, int credits, int medals)
        {
            var table = new MissionPickupTable();
            for (var tier = 0; tier < 4; tier++) table.Set(PickupKind.ForgeCredits, tier, credits);
            for (var tier = 0; tier < 3; tier++) table.Set(PickupKind.Medals, tier, medals);
            var path = Path.Combine(folder, name + ".json");
            new HellForge.Core.MissionPickupSettings { Custom = true, Own = table }.Save(path);
            return path;
        }
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        var firstFile = Table("first", 22, 2);
        using var host = new Machine(network, HostId, log, pickups: Table("host", 11, 1));
        using var first = new Machine(network, FirstId, log, pickups: firstFile);
        using var second = new Machine(network, SecondId, log, pickups: Table("second", 33, 3));
        using var stranger = new Machine(network, StrangerId, log);
        Machine[] all = [host, first, second];
        var now = DateTime.UtcNow;
        void Beat() { now = now.AddSeconds(2); foreach (var machine in all) machine.Share.Share(now); }

        host.Lobby.FromLocal(MultiplayerTests.Create("c1", HostId));
        host.Inbox.TryTake(out var created, TimeSpan.FromSeconds(5));
        first.Lobby.FromLocal(MultiplayerTests.Join("j1", FirstId, created!.Text(4)));
        second.Lobby.FromLocal(MultiplayerTests.Join("j2", SecondId, created!.Text(4)));
        check(Eventually(() => host.Lobby.InHostedLobby(FirstId) && host.Lobby.InHostedLobby(SecondId) &&
            first.Lobby.HostsJoinedLobby(HostId) && second.Lobby.HostsJoinedLobby(HostId)), "Own pickup amounts: both joiners are in the host's lobby.");

        var pile = 1000L;
        bool Replies(Machine picker, uint activity, long forHost, long forFirst, long forSecond)
        {
            var reply = picker.PickUp("own-" + pile, activity, pile++, HostId, FirstId, SecondId);
            return reply.Count == 3 && reply[HostId] == forHost && reply[FirstId] == forFirst && reply[SecondId] == forSecond;
        }
        // Before anyone was told: the picker's own for everybody, as with an older HellForge.
        check(Replies(host, MissionService.ForgeCreditsActivity, 11, 11, 11), "Own pickup amounts: a pile before the amounts came did not name the picker's.");

        bool Settled(Func<bool> test) => Eventually(() => { Beat(); return test(); });
        foreach (var picker in all)
        {
            check(Settled(() => Replies(picker, MissionService.ForgeCreditsActivity, 11, 22, 33)), "Own pickup amounts: a Forge Credits pile's reply did not name each player's own.");
            check(Replies(picker, MissionService.MedalsActivity, 1, 2, 3), "Own pickup amounts: a medal pile's reply did not name each player's own.");
        }
        // What each game was told is what each profile was paid.
        var paid = all.Select(m => m.Held(Wallet)).ToArray();
        Thread.Sleep(400);
        paid = [.. all.Select(m => m.Held(Wallet))];
        var shown = host.PickUp("own-last", MissionService.ForgeCreditsActivity, 9, HostId, FirstId, SecondId);
        check(Eventually(() => host.Held(Wallet) - paid[0] == shown[HostId] && first.Held(Wallet) - paid[1] == shown[FirstId] && second.Held(Wallet) - paid[2] == shown[SecondId]),
            "Own pickup amounts: a profile was not paid what its game shows.");

        // A change counts for the others too.
        Table("first", 44, 4);
        File.SetLastWriteTimeUtc(firstFile, DateTime.UtcNow.AddSeconds(5));
        check(Settled(() => Replies(second, MissionService.ForgeCreditsActivity, 11, 44, 33)) && Settled(() => Replies(host, MissionService.ForgeCreditsActivity, 11, 44, 33)),
            "Own pickup amounts: a changed amount did not reach the lobby.");

        // A member speaks only for itself, a stranger for nobody, and an amount over the cap is the cap.
        static Frame Amounts(ulong account, int each)
        {
            var frame = new Frame(PickupShare.AmountsType).Add(1).Add(account.ToString(System.Globalization.CultureInfo.InvariantCulture));
            for (var i = 0; i < MissionPickupTable.AmountCount; i++) frame.Add(each);
            return frame;
        }
        first.Link.Send(HostId, Amounts(SecondId, 7).Encode(), reliable: true);
        first.Link.Send(HostId, Amounts(HostId, 7).Encode(), reliable: true);
        stranger.Link.Send(HostId, Amounts(StrangerId, 7).Encode(), reliable: true);
        first.Link.Send(HostId, new Frame(PickupShare.AmountsType).Add(1).Add("x").Encode(), reliable: true);
        first.Link.Send(HostId, Amounts(FirstId, int.MaxValue).Encode(), reliable: true);
        check(Eventually(() => Replies(host, MissionService.ForgeCreditsActivity, 11, MissionPickupTable.MaxForgeCredits, 33)),
            "Own pickup amounts: a member set another player's amounts, or its own over the cap.");
        check(host.PickUp("own-stranger", MissionService.ForgeCreditsActivity, 10, HostId, StrangerId)[StrangerId] == 11, "Own pickup amounts: a stranger's amounts were taken.");
        check(log.Any(l => l.Contains("malformed", StringComparison.Ordinal)), "Own pickup amounts: a malformed frame was not dropped.");

        // Forgotten with the lobby.
        host.Lobby.PeerLost(FirstId);
        Beat();
        check(host.PickUp("own-gone", MissionService.ForgeCreditsActivity, 11, HostId, FirstId)[FirstId] == 11, "Own pickup amounts: a player who left still had theirs.");
    }
}
