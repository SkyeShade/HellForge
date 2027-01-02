using System.Collections.Concurrent;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;
using Machine = PickupShareTests.Machine;
using static HellForge.LocalBackend.MissionService;

static class MissionRewardShareTests
{
    const ulong Host = 0x110000100000031, Guest = 0x110000100000032;
    const uint Common = 0xEDF6EAF5, Credits = PaidContentSet.ForgeCreditsWallet;
    static string Mission = "00000000-0000-4000-8000-000000000001";
    static string Start(Machine host) => host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();
    record Balance(long XP, long Medals, long Requisition, long ForgeCredits, long Samples, int Piles, int Receipts);

    static Balance Read(ProfileStore store)
    {
        var profile = store.Current();
        var progress = profile["progression"]!;
        var items = profile["inventory"]!["items"]!.AsArray().OfType<JsonObject>();
        long Held(uint id) => items.Where(i => i["mixId"]!.ToString() == id.ToString(System.Globalization.CultureInfo.InvariantCulture))
            .Sum(i => long.Parse(i["amount"]!.ToString(), System.Globalization.CultureInfo.InvariantCulture));
        int receipts = progress["paidMissions"]?.AsArray().Count(id => id?.ToString() == Mission) ?? 0;
        return new(long.Parse(progress["experience"]!.ToString(), System.Globalization.CultureInfo.InvariantCulture),
            Held(MedalsMixId), Held(RequisitionMixId), Held(Credits), Held(Common),
            progress["paidPiles"]?.AsArray().Count ?? 0, receipts);
    }

    static void Seed(ProfileStore store, Balance start)
    {
        store.TryChange((progress, items) =>
        {
            progress["experience"] = start.XP;
            foreach (var (id, amount) in new[] { (MedalsMixId, start.Medals), (RequisitionMixId, start.Requisition),
                (Credits, start.ForgeCredits), (Common, start.Samples) })
            {
                foreach (var row in items.OfType<JsonObject>().Where(i => i["mixId"]!.ToString() ==
                    id.ToString(System.Globalization.CultureInfo.InvariantCulture)).ToList()) items.Remove(row);
                items.Add(new JsonObject { ["mixId"] = id, ["amount"] = amount, ["isDiscovered"] = true });
            }
            return true;
        });
    }

    static void Join(Machine host, Machine guest, Action<bool, string> check)
    {
        host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
        check(host.Inbox.TryTake(out var created, TimeSpan.FromSeconds(5)), "No lobby reply.");
        guest.Lobby.FromLocal(MultiplayerTests.Join("join", Guest, created!.Text(4)));
        check(PickupShareTests.Eventually(() => host.Lobby.InHostedLobby(Guest) && guest.Lobby.HostsJoinedLobby(Host)),
            "Guest failed to join.");
        if (!PickupShareTests.Eventually(() => host.Settlements.PeerConfirmed(Guest) && guest.Settlements.PeerConfirmed(Host)))
            throw new InvalidDataException("Guest profile handshake failed.");
    }

    static void Play(Machine host, Machine guest, Action<bool, string> check)
    {
        Join(host, guest, check);
        Mission = Start(host);
        foreach (var pile in new long[] { 1, 2, 3, 4 }) host.PickUp(Mission, RequisitionActivity, pile, Host, Guest);
        host.PickUp(Mission, MedalsActivity, 5, Host, Guest);
        host.PickUp(Mission, ForgeCreditsActivity, 6, Host, Guest);
        guest.PickUp(Mission, ForgeCreditsActivity, 11, Host, Guest);
        var hostLoot = new Balance(1000, 11, 1250, 130, 10, 7, 0);
        var guestLoot = new Balance(2000, 21, 2250, 230, 30, 7, 0);
        check(PickupShareTests.Eventually(() => Read(host.Store) == hostLoot && Read(guest.Store) == guestLoot),
            "The seven pickups must reach both profiles before settlement.");
        Console.WriteLine($"Pickups: host {hostLoot}, guest {guestLoot}");

        // Only the host receives Mission/end. Each player extracts two samples, shared by the squad.
        var body = JsonSerializer.SerializeToElement(new
        {
            missionId = Mission, difficultyType = 1, missionSuccess = true, objectives = new[] { new { id = 1, succeeded = true } },
            participants = new[] { Host, Guest }.Select(id => new
            {
                platformAccountId = id.ToString(System.Globalization.CultureInfo.InvariantCulture), extracted = true,
                lootedItems = new[] { new { mixId = Common, amount = 2 } }
            })
        });
        host.Missions.Handle("/Operation/Mission/end", body);
        host.Missions.Handle("/Operation/Mission/end", body);
    }

    static Frame Packet(string mission, ulong sender = Host, ulong recipient = Guest, int difficulty = 1, int samples = 4,
        string type = MissionRewardShare.FrameType, string? profileId = null) =>
        new Frame(type).Add(sender.ToString(System.Globalization.CultureInfo.InvariantCulture))
            .Add(recipient.ToString(System.Globalization.CultureInfo.InvariantCulture)).Add(mission)
            .Add(difficulty).Add(1).Add(1).Add(samples).Add(0).Add(0).Add(profileId ?? "");

    static void CheckDelivery(Machine guest, Balance expected, Action<bool, string> check)
    {
        const ulong stranger = Guest + 1;
        const string other = "00000000-0000-4000-8000-000000000002";
        guest.Settlements.FromPeer(stranger, Packet(other, sender: stranger));
        guest.Settlements.FromPeer(Host, Packet(other, recipient: stranger));
        guest.Settlements.FromPeer(Host, Packet(other, sender: stranger));
        guest.Settlements.FromPeer(Host, Packet(other, difficulty: 12));
        guest.Settlements.FromPeer(Host, Packet(other, samples: -1));
        guest.Settlements.FromPeer(Host, Packet("invalid"));
        guest.Settlements.FromPeer(Host, new Frame(MissionRewardShare.FrameType));
        Frame Weapon() => Packet(other, type: MissionRewardShare.WeaponFrameType, profileId: guest.Store.ProfileId);
        guest.Settlements.FromPeer(Host, Weapon());
        guest.Settlements.FromPeer(Host, Weapon().Add(0));
        guest.Settlements.FromPeer(Host, Weapon().Add("4294967296"));
        guest.Settlements.FromPeer(Host, Weapon().Add(9042909).Add(9042909));
        var oversized = Weapon();
        for (var i = 1; i <= 16; i++) oversized.Add(i);
        guest.Settlements.FromPeer(Host, oversized);
        check(Read(guest.Store) == expected, "A foreign or malformed settlement changed the guest balance.");
        Parallel.For(0, 8, i => guest.Settlements.FromPeer(Host, Packet(Mission, samples: i, profileId: guest.Store.ProfileId)));
        check(Read(guest.Store) == expected, "Concurrent copies of one mission paid again.");
        Console.WriteLine("PASS sender, recipient, invalid fields and concurrent replay");
    }

    static void AfterRestart(string hostDir, string guestDir, Balance expected, Action<bool, string> check)
    {
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        using var host = new Machine(network, Host, log, hostDir);
        using var guest = new Machine(network, Guest, log, guestDir);
        Join(host, guest, check);
        guest.Settlements.FromPeer(Host, Packet(Mission, profileId: guest.Store.ProfileId));
        check(PickupShareTests.Eventually(() => log.Any(line => line.Contains("not credited", StringComparison.Ordinal))) &&
            Read(guest.Store) == expected, "The receipt did not reject a replay after reopening.");
        Console.WriteLine("PASS replay after profile reopen and lobby rejoin");
    }

    static void WeaponProgress(string root, Action<bool, string> check)
    {
        const uint hostGun = 9042909, guestGun = 1350237306;
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        var folder = Path.Combine(root, "weapon-guest");
        static (int, long) Progress(ProfileStore store, uint id)
        {
            var rows = JsonSerializer.SerializeToElement(store.Current()["progression"]!["packageProgress"]);
            foreach (var e in rows.EnumerateArray())
                if (e.GetProperty("id32").GetUInt32() == id)
                    return (e.GetProperty("level").GetInt32(), e.GetProperty("progress").GetInt64());
            return default;
        }
        JsonElement Report(string missionId) => JsonSerializer.SerializeToElement(new
        {
            missionId, difficultyType = 1, missionSuccess = true,
            objectives = new[] { new { succeeded = true }, new { succeeded = true } },
            participants = new[] { Guest, Host }.Select(id => new
            {
                platformAccountId = id.ToString(System.Globalization.CultureInfo.InvariantCulture),
                progressedPackages = new[] { id == Guest ? guestGun : hostGun, id == Guest ? guestGun : hostGun, uint.MaxValue }
                    .Select(id32 => new { id32, factor = 1 })
            })
        });
        using (var host = new Machine(network, Host, log, Path.Combine(root, "weapon-host")))
        using (var guest = new Machine(network, Guest, log, folder))
        {
            Join(host, guest, check);
            Mission = Start(host);
            guest.Store.TryChange((progress, _) =>
            {
                var entry = WeaponMastery.Vanilla(guestGun)!.Entry(progress);
                entry["level"] = 8;
                entry["progress"] = 350L;
                return true;
            });
            var body = Report(Mission);
            var reply = (JsonObject)host.Missions.Handle("/Operation/Mission/end", body).Reply;
            var updates = reply["progressionPackageUpdates"]!.AsArray();
            check(updates.Count == 2 && updates.Any(u => (string?)u!["platformAccountId"] == Guest.ToString() &&
                (uint)u["id32"]! == guestGun && (int)u["level"]! == 8 && (long)u["progress"]! == 600),
                "Mission/end did not include the guest's saved weapon state.");
            check(PickupShareTests.Eventually(() => Read(guest.Store).Receipts == 1), "Guest settlement missing.");
            check(Progress(guest.Store, guestGun) == (8, 600), $"Guest weapon expected (8, 600), got {Progress(guest.Store, guestGun)}.");
            check(Progress(host.Store, hostGun) == (1, 250) && Progress(guest.Store, hostGun) == default &&
                Progress(host.Store, guestGun) == default, "Weapon XP crossed accounts.");
            host.Drop = frame => frame.Type == MissionRewardShare.DisplayType;
            var missing = Report(Start(host));
            var fallback = (JsonObject)host.Missions.Handle("/Operation/Mission/end", missing).Reply;
            check(fallback["progressionPackageUpdates"]!.AsArray().Count == 1 &&
                Progress(guest.Store, guestGun) == (8, 850), "Lost display should leave both payouts intact.");
            host.Drop = null;
            guest.Missions.Handle("/Operation/Mission/end", body);
            check(Progress(guest.Store, guestGun) == (8, 850), "A direct report after relay paid weapon XP twice.");
            var direct = Guid.NewGuid().ToString();
            guest.Missions.Handle("/Operation/Mission/end", Report(direct));
            check(Progress(guest.Store, guestGun) == (9, 100), "Direct mission missed weapon XP.");
            for (var i = 0; i < ProfileStore.PaidMissionsKept; i++)
                check(guest.Store.ApplyMissionRewards(0, new Dictionary<uint, long>(), Guid.NewGuid().ToString()), "Receipt rollover failed.");
            guest.Settlements.FromPeer(Host, Packet(direct, type: MissionRewardShare.WeaponFrameType, profileId: guest.Store.ProfileId).Add(guestGun));
            check(Progress(guest.Store, guestGun) == (9, 100), "A late relay duplicated a direct award.");
            host.Drop = frame =>
            {
                if (frame.Type != MissionRewardShare.DisplayType) return false;
                var mission = frame.Text(0);
                Frame Fake(string id, uint gun) => new Frame(MissionRewardShare.DisplayType).Add(id).Add(gun).Add(2).Add(1);
                host.Settlements.FromPeer(Guest + 1, Fake(mission, guestGun));
                host.Settlements.FromPeer(Guest, Fake(Mission, guestGun));
                host.Settlements.FromPeer(Guest, Fake(mission, hostGun));
                host.Settlements.FromPeer(Guest, Fake(mission, guestGun).Add(guestGun).Add(2).Add(1));
                return false;
            };
            var next = Report(Start(host));
            var rollover = (JsonObject)host.Missions.Handle("/Operation/Mission/end", next).Reply;
            check(rollover["progressionPackageUpdates"]!.AsArray().Any(u => (uint)u!["id32"]! == guestGun &&
                (int)u["level"]! == 9 && (long)u["progress"]! == 350), "Incorrect guest level after rollover.");
            var duplicate = (JsonObject)host.Missions.Handle("/Operation/Mission/end", next).Reply;
            check(duplicate["progressionPackageUpdates"]!.AsArray().Count == 0, "Duplicate display after retry.");
            check(PickupShareTests.Eventually(() => Progress(guest.Store, guestGun) == (9, 350)), "Weapon level did not carry XP.");
        }
        using var reopened = ProfileStore.Open(folder);
        check(Progress(reopened, guestGun) == (9, 350), "Guest weapon progress lost on restart.");
        Console.WriteLine("PASS guest weapon XP, display reply, roster checks, rollover, direct replay and reopen");
    }

    public static void Run(string root, Action<bool, string> check)
    {
        WeaponProgress(root, check);
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        var hostDir = Path.Combine(root, "settlement-host");
        var guestDir = Path.Combine(root, "settlement-guest");
        var hostExpected = new Balance(1200, 13, 1450, 130, 14, 7, 1);
        var guestExpected = new Balance(2200, 23, 2450, 230, 34, 7, 1);
        Balance live;
        using (var host = new Machine(network, Host, log, hostDir))
        using (var guest = new Machine(network, Guest, log, guestDir))
        {
            Seed(host.Store, new(1000, 10, 1000, 100, 10, 0, 0));
            Seed(guest.Store, new(2000, 20, 2000, 200, 30, 0, 0));
            Play(host, guest, check);
            check(Read(host.Store) == hostExpected, $"Host settlement mismatch: {Read(host.Store)}");
            PickupShareTests.Eventually(() => log.Any(line => line.EndsWith(": credited", StringComparison.Ordinal)));
            live = Read(guest.Store);
            if (live == guestExpected)
            {
                check(log.Count(line => line.Contains("Mission reward", StringComparison.Ordinal) &&
                    line.EndsWith(": credited", StringComparison.Ordinal)) == 1, "Expected one guest credit.");
                CheckDelivery(guest, guestExpected, check);
                // a host this player is not in the lobby of, a Steam friend or not
                guest.Settlements.FromPeer(Guest + 1, Packet(Guid.NewGuid().ToString(), sender: Guest + 1, profileId: guest.Store.ProfileId));
                network.Strangers.Add(Guest + 1);
                guest.Settlements.FromPeer(Guest + 1, Packet(Guid.NewGuid().ToString(), sender: Guest + 1, profileId: guest.Store.ProfileId));
                check(Read(guest.Store) == guestExpected, "An unrelated public host changed the profile.");
            }
            Console.WriteLine($"Mission/end: host {Read(host.Store)}, guest {live}");
        }
        AfterRestart(hostDir, guestDir, guestExpected, check);
        RewardDeliveryTests.Run(root, check);
        RewardCrashTests.Run(check);
        using var reopenedHost = ProfileStore.Open(hostDir);
        using var reopenedGuest = ProfileStore.Open(guestDir);
        var saved = Read(reopenedGuest);
        Console.WriteLine($"Reopened: host {Read(reopenedHost)}, guest {saved}");
        check(Read(reopenedHost) == hostExpected, "Host reward did not survive reopen.");
        check(live == guestExpected && saved == guestExpected,
            $"Guest settlement: expected {guestExpected}, live {live}, reopened {saved}.");
    }
}
