using System.Collections.Concurrent;
using System.Globalization;
using System.Text.Json;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;
using Machine = PickupShareTests.Machine;
using static HellForge.LocalBackend.MissionService;

static class RewardDeliveryTests
{
    const ulong Host = 0x110000100000041, Guest = Host + 1, Other = Host + 2;
    const uint Rare = 0xB1ED1C41, Super = 0xDAC0E9DB;
    static long XP(Machine m) => long.Parse(m.Store.Current()["progression"]!["experience"]!.ToString(), CultureInfo.InvariantCulture);
    static string StartMission(Machine host) =>
        host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();

    internal static void End(Machine host, string missionId, bool win, params ulong[] roster)
    {
        var body = JsonSerializer.SerializeToElement(new
        {
            missionId, difficultyType = win ? 11 : 1, missionSuccess = win,
            participants = roster.Select(id => new
            {
                platformAccountId = id.ToString(CultureInfo.InvariantCulture), extracted = win,
                lootedItems = win ? new[] { new { mixId = Rare, amount = 2 }, new { mixId = Super, amount = 1 } } : []
            })
        });
        host.Missions.Handle("/Operation/Mission/end", body);
    }

    // Steam friends, then players who are not: whoever is in the lobby is paid the same way.
    public static void Run(string root, Action<bool, string> check)
    {
        Run(Path.Combine(root, "friends"), friends: true, check);
        Run(Path.Combine(root, "not-friends"), friends: false, check);
    }

    static void Run(string root, bool friends, Action<bool, string> check)
    {
        var log = new ConcurrentQueue<string>();
        var network = new InMemoryNetwork();
        if (!friends) network.Strangers.UnionWith([Host, Guest, Other]);
        using var host = new Machine(network, Host, log, Path.Combine(root, "retry-host"));
        using var guest = new Machine(network, Guest, log, Path.Combine(root, "retry-guest"));
        using var other = new Machine(network, Other, log, Path.Combine(root, "retry-other"));
        host.Lobby.FromLocal(PrivacyTests.Create("create", Host, friends ? null : "0")); // Friends only, or Public
        check(host.Inbox.TryTake(out var created, TimeSpan.FromSeconds(5)), "No retry lobby.");
        void Join(Machine m, ulong id, string op)
        {
            m.Lobby.FromLocal(MultiplayerTests.Join(op, id, created!.Text(4)));
            check(PickupShareTests.Eventually(() => host.Lobby.InHostedLobby(id) && m.Lobby.HostsJoinedLobby(Host)), "Join failed.");
            if (!PickupShareTests.Eventually(() => host.Settlements.PeerConfirmed(id) && m.Settlements.PeerConfirmed(Host)))
                throw new InvalidDataException("Profile handshake failed.");
        }
        Join(guest, Guest, "g1");
        Join(other, Other, "g2");
        var xp = XP(guest);
        var otherXP = XP(other);
        var medals = guest.Held(MedalsMixId);
        var req = guest.Held(RequisitionMixId);
        var rare = guest.Held(Rare);
        var super = guest.Held(Super);
        var mission = StartMission(host);
        int received = 0, acknowledgements = 0;
        guest.Drop = frame => frame.Type == MissionRewardShare.FrameType && Interlocked.Increment(ref received) == 1;
        host.Drop = frame => frame.Type == MissionRewardShare.AckType && frame.Text(0) == mission &&
            Interlocked.Increment(ref acknowledgements) == 1;
        End(host, mission, true, Host, Guest);
        check(PickupShareTests.Eventually(() => Volatile.Read(ref received) == 1) && XP(guest) == xp, "Drop first delivery.");
        guest.Lobby.FromLocal(new Frame("lobby.leave").Add("leave").Add(created!.Text(3)).Add(LobbyService.EntityId(Guest)));
        check(PickupShareTests.Eventually(() => !host.Lobby.InHostedLobby(Guest) && !guest.Lobby.HostsJoinedLobby(Host)), "Leave failed.");
        var now = DateTime.UtcNow;
        host.Settlements.Retry(now.AddSeconds(10));
        Join(guest, Guest, "g3");
        host.Settlements.Retry(now.AddSeconds(30));
        check(PickupShareTests.Eventually(() => Volatile.Read(ref acknowledgements) == 1), "No receipt after rejoin.");
        host.Settlements.Retry(now.AddSeconds(50));
        check(PickupShareTests.Eventually(() => log.Any(s => s.Contains(mission + ": acknowledged", StringComparison.Ordinal))),
            "A repeated result must acknowledge the saved payout.");
        host.Settlements.Retry(now.AddSeconds(70));
        check(XP(guest) == xp + 2250 && guest.Held(MedalsMixId) == medals + 15 && guest.Held(RequisitionMixId) == req + 2200 &&
            guest.Held(Rare) == rare + 4 && guest.Held(Super) == super + 2, "payout after packet loss.");
        CheckRoster(host, guest, other, xp + 2250, otherXP, check);
        check(received == 4 && acknowledgements == 2, "Unexpected retry count.");
        check(PickupShareTests.Eventually(() => Pending(host) == 0), "Loss receipts still pending.");
        CheckListing(host, guest, other, log, check);
        CheckWrites(host, guest, other, friends, log, check);
        medals = guest.Held(MedalsMixId);
        host.PickUp(mission, MedalsActivity, 5, Host, Guest);
        check(PickupShareTests.Eventually(() => guest.Held(MedalsMixId) > medals), "A pickup did not reach the guest.");
        Console.WriteLine($"PASS {(friends ? "Steam friends" : "players who are not Steam friends")}: lost result, leave and rejoin, lost acknowledgement, two guests, roster checks and defeat");
    }

    static int Pending(Machine host) =>
        host.Store.Current()["progression"]!["coopRewardOutboxV1"]?.AsObject().Count ?? 0;

    static void CheckWrites(Machine host, Machine guest, Machine other, bool friends, ConcurrentQueue<string> log, Action<bool, string> check)
    {
        var before = (XP(host), XP(guest), XP(other));
        var mission = StartMission(host);
        var blocker = host.Store.FilePath! + ".tmp";
        Directory.CreateDirectory(blocker);
        var failed = false;
        try { End(host, mission, false, Host, Guest, Other); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { failed = true; }
        finally { Directory.Delete(blocker); }
        check(failed && XP(host) == before.Item1 && Pending(host) == 0, "Failed host write committed a partial payout.");

        var guestBlocker = guest.Store.FilePath! + ".tmp";
        Directory.CreateDirectory(guestBlocker);
        try
        {
            End(host, mission, false, Host, Guest, Other);
            check(PickupShareTests.Eventually(() => log.Any(s => s.StartsWith("Mission reward rejected:", StringComparison.Ordinal))
                && Pending(host) == 1 && XP(other) == before.Item3 + 75), "Guest write failure must leave one delivery.");
            host.Settlements.FromPeer(Other, new Frame(MissionRewardShare.AckType).Add(mission));
            check(Pending(host) == 1 && XP(guest) == before.Item2, "A second guest cleared the blocked delivery.");
        }
        finally { Directory.Delete(guestBlocker); }
        host.Settlements.Retry(DateTime.UtcNow.AddMinutes(2));
        check(PickupShareTests.Eventually(() => Pending(host) == 0) && XP(guest) == before.Item2 + 75 &&
            XP(other) == before.Item3 + 75 && XP(host) == before.Item1 + 75, "Retry after write failure.");
        CheckExpiry(host, guest, friends, check);
        Console.WriteLine("PASS failed host and guest saves, per-guest acknowledgement, expiry");
    }

    static void CheckExpiry(Machine host, Machine guest, bool friends, Action<bool, string> check)
    {
        var xp = XP(guest);
        var dropped = 0;
        guest.Drop = frame => frame.Type == MissionRewardShare.FrameType && Interlocked.Increment(ref dropped) > 0;
        End(host, StartMission(host), false, Host, Guest);
        check(PickupShareTests.Eventually(() => Volatile.Read(ref dropped) == 1) && Pending(host) == 1, "Missing pending result.");
        host.Settlements.Retry(DateTime.UtcNow.AddMinutes(58));
        check(Pending(host) == 1, "An undelivered result was dropped within the hour.");
        host.Settlements.Retry(DateTime.UtcNow.AddMinutes(62));
        check(Pending(host) == (friends ? 1 : 0), "An undelivered result is kept for 30 days for a Steam friend, for an hour for anyone else.");
        check(PickupShareTests.Eventually(() => Volatile.Read(ref dropped) == (friends ? 3 : 2)), "A result was not sent again.");
        guest.Drop = null;
        host.Settlements.Retry(DateTime.UtcNow.AddDays(31));
        check(Pending(host) == 0 && XP(guest) == xp, "An expired reward was retained or paid.");
    }

    static void CheckRoster(Machine host, Machine guest, Machine other, long xp, long otherXP, Action<bool, string> check)
    {
        var medals = guest.Held(MedalsMixId);
        var req = guest.Held(RequisitionMixId);
        End(host, StartMission(host), true, Guest, Other);
        End(host, StartMission(host), false, Host, Guest, Other);
        check(PickupShareTests.Eventually(() => XP(guest) == xp + 75 && XP(other) == otherXP + 75),
            "Only the loss includes both guests and a valid host.");
        check(guest.Held(MedalsMixId) == medals && guest.Held(RequisitionMixId) == req, "A defeat paid victory rewards.");
    }

    // One entry that cannot be used costs that entry only: the others are paid, once each, and the log says so.
    static void CheckListing(Machine host, Machine guest, Machine other, ConcurrentQueue<string> log, Action<bool, string> check)
    {
        foreach (var (name, listed) in new (string, ulong[])[] { ("listed twice", [Host, Guest, Guest, Other]), ("no account", [Host, 0, Guest, Other]) })
        {
            var (xp, otherXP, mission) = (XP(guest), XP(other), StartMission(host));
            End(host, mission, false, listed);
            check(PickupShareTests.Eventually(() => XP(guest) == xp + 75 && XP(other) == otherXP + 75) && PickupShareTests.Eventually(() => Pending(host) == 0),
                $"A player {name}: the others were not paid once each.");
            check(log.Any(line => line.Contains(mission + ": 1 of 4 listed players left out", StringComparison.Ordinal)), $"A player {name} is not in the log.");
        }
        var alone = StartMission(host);
        End(host, alone, false, Guest, Other);
        check(log.Any(line => line.Contains(alone + ": nobody else is paid", StringComparison.Ordinal)), "A report without its host pays nobody, and the log does not say so.");
    }
}
