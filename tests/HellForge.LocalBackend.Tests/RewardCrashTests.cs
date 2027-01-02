using System.Collections.Concurrent;
using System.Diagnostics;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;
using Machine = PickupShareTests.Machine;

static class RewardCrashTests
{
    const ulong Host = 0x110000100000051, Guest = Host + 1;
    const string Queue = "coopRewardOutboxV1";
    const int Interrupted = 73;

    sealed class Interrupt(IPeerTransport link, string stop) : IPeerTransport
    {
        public ulong LocalId => link.LocalId;
        public event Action<ulong, byte[]>? Received { add => link.Received += value; remove => link.Received -= value; }
        public void Start() => link.Start();
        public void Dispose() => link.Dispose();
        public bool IsFriend(ulong id) => link.IsFriend(id);
        public void Send(ulong peer, byte[] frame, bool reliable)
        {
            // No Dispose or graceful shutdown may flush any state after the commit.
            if (Frame.Decode(frame).Type == stop) Environment.Exit(Interrupted);
            link.Send(peer, frame, reliable);
        }
    }

    static void Join(Machine host, Machine guest, Action<bool, string> check)
    {
        host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
        check(host.Inbox.TryTake(out var created, TimeSpan.FromSeconds(5)), "No crash test lobby.");
        guest.Lobby.FromLocal(MultiplayerTests.Join("g", Guest, created!.Text(4)));
        check(PickupShareTests.Eventually(() => host.Lobby.InHostedLobby(Guest) && guest.Lobby.HostsJoinedLobby(Host)),
            "No guest in crash test.");
        if (!PickupShareTests.Eventually(() => host.Settlements.PeerConfirmed(Guest) && guest.Settlements.PeerConfirmed(Host)))
            throw new InvalidDataException("Profile handshake in crash test failed.");
    }

    public static void Child(string root, string phase, Action<bool, string> check)
    {
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        var stop = phase == "result" ? MissionRewardShare.WeaponFrameType : MissionRewardShare.AckType;
        using var host = new Machine(network, Host, log, Path.Combine(root, "h"), link => new Interrupt(link, stop));
        using var guest = new Machine(network, Guest, log, Path.Combine(root, "g"), link => new Interrupt(link, stop));
        Join(host, guest, check);
        var mission = (string)host.Missions.Handle("/Operation/Mission/Start", System.Text.Json.JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!;
        File.WriteAllText(Path.Combine(root, "mission.txt"), mission);
        host.Missions.Handle("/Operation/Mission/end", System.Text.Json.JsonSerializer.SerializeToElement(new
        {
            missionId = mission, difficultyType = 11, missionSuccess = true,
            participants = new[] { Host, Guest }.Select(id => new
            {
                platformAccountId = id.ToString(System.Globalization.CultureInfo.InvariantCulture),
                progressedPackages = new[] { new { id32 = id == Guest ? 1350237306 : 9042909 } }
            })
        }));
        Thread.Sleep(TimeSpan.FromSeconds(5));
    }

    static string InterruptProcess(string phase, Action<bool, string> check)
    {
        var info = new ProcessStartInfo("dotnet") { UseShellExecute = false, RedirectStandardOutput = true, CreateNoWindow = true };
        info.ArgumentList.Add(typeof(RewardCrashTests).Assembly.Location);
        info.ArgumentList.Add("--reward-crash-child");
        info.ArgumentList.Add(phase);
        using var child = Process.Start(info)!;
        check(child.WaitForExit(30000) && child.ExitCode == Interrupted, $"Child did not exit before {phase}.");
        return child.StandardOutput.ReadLine() ?? throw new InvalidDataException("No crash fixture.");
    }

    static JsonObject Progress(ProfileStore store) => store.Current()["progression"]!.AsObject();
    static bool HasReceipt(ProfileStore store, string mission) =>
        Progress(store)["paidMissions"]?.AsArray().Any(id => id?.ToString() == mission) == true;

    static void RollOver(ProfileStore store, string mission, Action<bool, string> check)
    {
        for (var i = 0; i < ProfileStore.PaidMissionsKept; i++)
            check(store.ApplyMissionRewards(0, new Dictionary<uint, long>(), Guid.NewGuid().ToString()), "Receipt setup failed.");
        check(!HasReceipt(store, mission), "Original receipt still in short history.");
    }

    static void Recover(string root, bool credited, Action<bool, string> check)
    {
        var mission = File.ReadAllText(Path.Combine(root, "mission.txt"));
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        using var host = new Machine(network, Host, log, Path.Combine(root, "h"));
        using var guest = new Machine(network, Guest, log, Path.Combine(root, "g"));
        check(HasReceipt(host.Store, mission) && Progress(host.Store)[Queue]?.AsObject().Count == 1, "Host commit lost its queue.");
        check(HasReceipt(guest.Store, mission) == credited, "Wrong interruption point.");
        check(host.Store.TryGetResponse("/Progression", out var served) && !served.TryGetProperty(Queue, out _) &&
            !served.TryGetProperty("coopRewardReceiptsV1", out _), "Private delivery state exposed.");
        if (credited) RollOver(guest.Store, mission, check);
        Join(host, guest, check);
        host.Settlements.FromPeer(Guest + 1, new Frame(MissionRewardShare.AckType).Add(mission));
        check(Progress(host.Store)[Queue] != null, "Another player removed the pending reward.");
        host.Settlements.Retry(DateTime.UtcNow.AddDays(29));
        check(PickupShareTests.Eventually(() => Progress(host.Store)[Queue] == null), "No durable acknowledgement.");
        var receipts = Progress(guest.Store)["coopRewardReceiptsV1"]!.AsObject();
        var expiry = receipts[mission]!.GetValue<long>();
        check(expiry > DateTime.UtcNow.AddDays(59).Ticks && expiry <= DateTime.UtcNow.AddDays(60).Ticks &&
            receipts[$"{mission}/{Guest:X}"]!.GetValue<long>() == expiry, "Expected 60-day mission and guest receipts.");
        check(PickupShareTests.Eventually(() => log.Any(s => s.EndsWith(credited ? ": not credited" : ": credited", StringComparison.Ordinal))),
            "Unexpected outcome for resumed reward.");
    }

    public static void Run(Action<bool, string> check)
    {
        foreach (var phase in new[] { "result", "ack" })
        {
            var root = InterruptProcess(phase, check);
            Recover(root, phase == "ack", check);
            var mission = File.ReadAllText(Path.Combine(root, "mission.txt"));
            using var host = ProfileStore.Open(Path.Combine(root, "h"));
            using var guest = ProfileStore.Open(Path.Combine(root, "g"));
            check(Progress(host)[Queue] == null && Progress(host)["experience"]!.ToString() == Progress(guest)["experience"]!.ToString(),
                "Reopening after recovery changed the result.");
            check(!guest.ApplyMissionRewards(2250, new Dictionary<uint, long>(), mission), "Duplicate after recovery.");
            var gun = Progress(guest)["packageProgress"]!.AsArray().Single(e => e?["id32"]?.ToString() == "1350237306")!;
            check(gun["level"]!.ToString() == "5" && gun["progress"]!.ToString() == "650", "Weapon XP lost or repeated on recovery.");
            Console.WriteLine($"PASS process exit before {phase}, rejoin, durable credit and durable acknowledgement");
        }
    }
}
