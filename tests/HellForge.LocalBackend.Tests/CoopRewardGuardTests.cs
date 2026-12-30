using System.Collections.Concurrent;
using System.Globalization;
using System.Text.Json;
using HellForge.Core;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;
using Machine = PickupShareTests.Machine;
using ProfileStore = HellForge.LocalBackend.ProfileStore;
using static HellForge.LocalBackend.MissionService;

// Co-op rewards are undoable and spaced out (CoopRewardGuard): one backup a lobby, from before its first reward; a mission
// every five minutes from a host who is not a Steam friend, the next one kept by the host until then, with limits on
// the samples and piles such a player names.
static class CoopRewardGuardTests
{
    const ulong Host = 0x110000100000051, Guest = Host + 1;

    static long XP(ProfileStore store) => long.Parse(store.Current()["progression"]!["experience"]!.ToString(), CultureInfo.InvariantCulture);

    public static void Run(string root, Action<bool, string> check)
    {
        Missions(Path.Combine(root, "guard-friends"), friends: true, check);
        Missions(Path.Combine(root, "guard-not-friends"), friends: false, check);
        Pickups(Path.Combine(root, "guard-pickups"), check);
        PileLimits(Path.Combine(root, "guard-piles-friend"), friends: true, check);
        PileLimits(Path.Combine(root, "guard-piles-stranger"), friends: false, check);
        Samples(Path.Combine(root, "guard-samples-friend"), friends: true, check);
        Samples(Path.Combine(root, "guard-samples-stranger"), friends: false, check);
        BackupFails(Path.Combine(root, "guard-no-backup"), check);
        BackupLater(Path.Combine(root, "guard-later-backup"), check);
        Console.WriteLine("PASS co-op reward guard: one backup a lobby and its restore, five minutes between a stranger's missions, and limits on the samples and piles they name, none for friends");
    }

    sealed class Lobby : IDisposable
    {
        public readonly ConcurrentQueue<string> Log = new();
        public readonly Machine Host, Guest;
        public readonly string GuestFolder;
        public DateTime Now = new(2026, 12, 27, 12, 0, 0, DateTimeKind.Utc);
        public volatile bool NoProfile;
        DateTime retry = DateTime.UtcNow;
        int lobbies;
        string? joined;

        public Lobby(string root, bool friends, Action<bool, string> check)
        {
            var network = new InMemoryNetwork();
            if (!friends) network.Strangers.UnionWith([CoopRewardGuardTests.Host, CoopRewardGuardTests.Guest]);
            GuestFolder = Path.Combine(root, "guest");
            Host = new Machine(network, CoopRewardGuardTests.Host, Log, Path.Combine(root, "host"));
            Guest = new Machine(network, CoopRewardGuardTests.Guest, Log, GuestFolder);
            var guard = new CoopRewardGuard(Guest.Link, Guest.Lobby, () => NoProfile ? null : Guest.Store, Log.Enqueue, () => Now);
            Guest.Settlements.Guard = guard;
            // the guest's pickups through a guarded share of its own, in place of the machine's
            var relay = new PickupRelay();
            _ = new MissionService(Guest.Store, relay);
            var pickups = new PickupShare(Guest.Link, Guest.Lobby, relay, Log.Enqueue) { Guard = guard };
            Guest.Drop = frame =>
            {
                if (frame.Type != PickupShare.FrameType) return false;
                pickups.FromPeer(CoopRewardGuardTests.Host, frame);
                return true;
            };
            Join(check);
        }

        // The host opens a Public lobby, and the guest joins it, out of the one before.
        public void Join(Action<bool, string> check)
        {
            if (joined != null)
            {
                Guest.Lobby.FromLocal(new Frame("lobby.leave").Add("leave").Add(joined).Add(LobbyService.EntityId(CoopRewardGuardTests.Guest)));
                check(PickupShareTests.Eventually(() => !Host.Lobby.InHostedLobby(CoopRewardGuardTests.Guest) && !Guest.Lobby.HostsJoinedLobby(CoopRewardGuardTests.Host)), "The guest did not leave.");
            }
            var op = "l" + ++lobbies;
            Host.Lobby.FromLocal(PrivacyTests.Create(op, CoopRewardGuardTests.Host, "0"));
            Frame? created = null;
            check(PickupShareTests.Eventually(() => Host.Inbox.TryTake(out created) && created.Type == "lobby.result" && created.Text(0) == op), "No lobby.");
            joined = created!.Text(3);
            Guest.Lobby.FromLocal(MultiplayerTests.Join("j" + lobbies, CoopRewardGuardTests.Guest, created!.Text(4)));
            check(PickupShareTests.Eventually(() => Guest.Lobby.HostsJoinedLobby(CoopRewardGuardTests.Host) &&
                Host.Settlements.PeerConfirmed(CoopRewardGuardTests.Guest)), "The guest did not join.");
        }

        public string End()
        {
            var mission = (string)Host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!;
            RewardDeliveryTests.End(Host, mission, true, CoopRewardGuardTests.Host, CoopRewardGuardTests.Guest);
            return mission;
        }

        public void SendAgain() => Host.Settlements.Retry(retry += TimeSpan.FromSeconds(20));
        public bool Logged(string text) => Log.Any(line => line.Contains(text, StringComparison.Ordinal));
        public IReadOnlyList<ProfileBackups.Backup> Backups => ProfileBackups.List(GuestFolder);
        public void Dispose() { Host.Dispose(); Guest.Dispose(); }
    }

    static void Missions(string root, bool friends, Action<bool, string> check)
    {
        long before;
        ProfileBackups.Backup backup;
        string folder;
        using (var lobby = new Lobby(root, friends, check))
        {
            folder = lobby.GuestFolder;
            var saved = File.ReadAllText(Path.Combine(folder, ProfileStore.FileName));
            before = XP(lobby.Guest.Store);
            var first = lobby.End();
            check(PickupShareTests.Eventually(() => lobby.Logged(first + ": acknowledged")) && XP(lobby.Guest.Store) > before, "The first mission was not paid.");
            var each = XP(lobby.Guest.Store) - before;
            check(lobby.Backups is [{ Reason: ProfileBackups.CoopRewards, Before: "co-op rewards" }] && File.ReadAllText(lobby.Backups[0].Path) == saved,
                "The profile was not backed up as it was before the first reward.");
            backup = lobby.Backups[0];

            var second = lobby.End();
            if (friends)
                check(PickupShareTests.Eventually(() => lobby.Logged(second + ": acknowledged")) && XP(lobby.Guest.Store) == before + 2 * each, "A Steam friend's second mission had to wait.");
            else
            {
                check(PickupShareTests.Eventually(() => lobby.Logged(second + ": held")), "The second mission was not held.");
                lobby.Now += CoopRewardGuard.BetweenMissions - TimeSpan.FromSeconds(1);
                lobby.SendAgain();
                Thread.Sleep(300);
                check(XP(lobby.Guest.Store) == before + each && !lobby.Logged(second + ": acknowledged") && lobby.Log.Count(l => l.Contains(second + ": held")) == 1,
                    "A mission was paid within five minutes of the last, or the wait was logged again.");
                lobby.Now += TimeSpan.FromSeconds(1);
                lobby.SendAgain();
                check(PickupShareTests.Eventually(() => lobby.Logged(second + ": acknowledged")) && XP(lobby.Guest.Store) == before + 2 * each, "The held mission was not paid after five minutes.");
            }
            check(lobby.Backups.Count == 1, "One lobby has more than one backup.");
        }
        check(AccountCommands.Restore(folder, backup.Path, TextWriter.Null, TextWriter.Null) == 0 && XP(ProfileStore.Open(folder)) == before, "Restoring the backup did not undo the rewards.");
    }

    static void Pickups(string root, Action<bool, string> check)
    {
        using var lobby = new Lobby(root, friends: false, check);
        var saved = File.ReadAllText(Path.Combine(lobby.GuestFolder, ProfileStore.FileName));
        for (var pile = 1; pile <= 20; pile++) lobby.Host.PickUp("m1", RequisitionActivity, pile, Host, Guest);
        check(PickupShareTests.Eventually(() => lobby.Log.Count(l => l.Contains("Pickup: credited pile")) == 20), "A stranger's piles were not all paid.");
        check(lobby.Backups.Count == 1 && File.ReadAllText(lobby.Backups[0].Path) == saved, "The profile was not backed up as it was before the first pile.");
        // the next lobby has its own
        lobby.Join(check);
        lobby.Host.PickUp("m2", RequisitionActivity, 41, Host, Guest);
        check(PickupShareTests.Eventually(() => lobby.Backups.Count == 2), "The next lobby's first reward did not back the profile up.");
    }

    // 30 piles of each kind: a friend's all count; a stranger's stop at 25 of each, and another mission id gives no more until
    // five minutes after the first.
    static void PileLimits(string root, bool friends, Action<bool, string> check)
    {
        using var lobby = new Lobby(root, friends, check);
        int Paid() => lobby.Log.Count(l => l.Contains("Pickup: credited pile"));
        void Name(string mission, int from, int count)
        {
            foreach (var activity in new[] { ForgeCreditsActivity, MedalsActivity, RequisitionActivity })
                for (var pile = from; pile < from + count; pile++) lobby.Host.PickUp(mission, activity, activity % 1000 * 1000 + pile, Host, Guest);
        }
        Name("first", 1, 30);
        var each = friends ? 30 : CoopRewardGuard.MaxPiles;
        check(PickupShareTests.Eventually(() => Paid() + lobby.Log.Count(l => l.Contains("of its kind this mission")) == 90) && Paid() == 3 * each, $"{Paid()} of 90 piles were paid, not {3 * each}.");
        if (friends) return;
        Name("second", 101, 1);
        check(PickupShareTests.Eventually(() => lobby.Log.Count(l => l.Contains("of its kind this mission")) == 18) && Paid() == 75, "Another mission id gave a stranger more piles at once.");
        lobby.Now += CoopRewardGuard.BetweenMissions;
        Name("second", 201, 1);
        check(PickupShareTests.Eventually(() => Paid() == 78), "The next mission's piles were not paid.");
    }

    static void Samples(string root, bool friends, Action<bool, string> check)
    {
        using var lobby = new Lobby(root, friends, check);
        uint[] kinds = [0xEDF6EAF5, 0xB1ED1C41, 0xDAC0E9DB]; // common, rare, super
        var before = kinds.Select(lobby.Guest.Held).ToArray();
        var mission = (string)lobby.Host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!;
        void End(string id) => lobby.Host.Missions.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(new
        {
            missionId = id, difficultyType = 1, missionSuccess = false,
            participants = new[] { Host, Guest }.Select(player => new { platformAccountId = player.ToString(CultureInfo.InvariantCulture),
                lootedItems = player == Host ? kinds.Zip([140, 130, 40], (mixId, amount) => new { mixId, amount }).ToArray() : [] })
        }));
        End(mission);
        check(PickupShareTests.Eventually(() => lobby.Logged(mission + ": acknowledged")), "The mission was not paid.");
        var gained = kinds.Select((kind, i) => lobby.Guest.Held(kind) - before[i]).ToArray();
        check(gained.SequenceEqual(friends ? [140L, 130, 40] : [100L, 100, 25]), "The samples paid are " + string.Join("/", gained));
        check(friends != lobby.Logged("samples cut from 140/130/40 to 100/100/25"), "The cut is not in the log, or a friend's is.");
        if (friends) return;
        End((string)lobby.Host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!);
        check(PickupShareTests.Eventually(() => lobby.Logged(": held;")) && lobby.Log.Count(l => l.Contains("samples cut")) == 1, "A held mission's cut is in the log before it is paid.");
    }

    // A file has the backups folder's name: the reward is still paid, and the backup is made once it can be.
    static void BackupFails(string root, Action<bool, string> check)
    {
        using var lobby = new Lobby(root, friends: true, check);
        var blocker = Path.Combine(lobby.GuestFolder, ProfileBackups.Folder);
        File.WriteAllText(blocker, "");
        var mission = lobby.End();
        check(PickupShareTests.Eventually(() => lobby.Logged(mission + ": acknowledged")) && lobby.Logged("could not be backed up"), "A failed backup stopped the reward, or was not logged.");
        File.Delete(blocker);
        var next = lobby.End();
        check(PickupShareTests.Eventually(() => lobby.Logged(next + ": acknowledged")) && lobby.Backups.Count == 1, "The backup was not made at the next reward.");
    }

    // No profile to copy at a lobby's first reward: the reward is let through, and the backup is made at the next one.
    static void BackupLater(string root, Action<bool, string> check)
    {
        using var lobby = new Lobby(root, friends: true, check);
        bool Paid(int pile)
        {
            lobby.Host.PickUp("later", RequisitionActivity, pile, Host, Guest);
            return PickupShareTests.Eventually(() => lobby.Log.Count(l => l.Contains("Pickup: credited pile")) == pile);
        }
        lobby.NoProfile = true;
        check(Paid(1) && lobby.Backups.Count == 0, "A reward waited for a profile to back up.");
        lobby.NoProfile = false;
        check(Paid(2) && lobby.Backups.Count == 1, "The backup was not made once there was a profile.");
        check(Paid(3) && lobby.Backups.Count == 1, "One lobby has more than one backup.");
    }
}
