using System.Collections.Concurrent;
using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;
using Machine = PickupShareTests.Machine;

// Co-op profile-binding probes over the local backend handlers. Synthetic profiles/profiles.json only.
static class ProfileBindingTests
{
    const ulong Host = 0x110000100000061, Guest = Host + 1, SecondGuest = Host + 2, ThirdGuest = Host + 3, Stranger = Host + 10;
    const uint Gun = 1350237306, Gun2 = 9042909;

    static long XP(Machine m) => long.Parse(m.Store.Current()["progression"]!["experience"]!.ToString(), CultureInfo.InvariantCulture);
    static JsonObject? Queue(Machine m) => m.Store.Current()["progression"]!["coopRewardOutboxV1"]?.AsObject();
    static int QueueCount(Machine m) => Queue(m)?.Count ?? 0;
    static JsonObject OutboxEntry(Machine host, ulong guest, string mission) =>
        Queue(host)![$"{Host:X}/{guest:X}/{mission}"]?.AsObject() ?? throw new InvalidDataException("Missing outbox entry " + mission + " keys=" + string.Join(",", Queue(host)?.Select(p => p.Key) ?? []));

    static long Held(Machine m, uint mixId) => Held(m.Store, mixId);
    static long Held(ProfileStore store, uint mixId) => store.Current()["inventory"]!["items"]!.AsArray().OfType<JsonObject>()
        .Where(i => i["mixId"]!.ToString() == mixId.ToString(CultureInfo.InvariantCulture))
        .Sum(i => long.Parse(i["amount"]!.ToString(), CultureInfo.InvariantCulture));

    static (long XP, long R, long Medals) Balance(Machine m) => (XP(m), Held(m, MissionService.RequisitionMixId), Held(m, MissionService.MedalsMixId));

    static void Require(bool condition, string message)
    {
        if (!condition) throw new InvalidDataException(message);
    }

    static (long XP, long R, long Medals) Payout(JsonNode reply)
    {
        long xp = long.Parse(reply["experience"]!.ToString(), CultureInfo.InvariantCulture), r = 0, m = 0;
        foreach (var row in reply["rewards"]!.AsArray())
        {
            var id = row!["mixId"]!.GetValue<uint>();
            var amount = long.Parse(row["amount"]!.ToString(), CultureInfo.InvariantCulture);
            if (id == MissionService.RequisitionMixId) r = amount;
            else if (id == MissionService.MedalsMixId) m = amount;
        }
        return (xp, r, m);
    }

    static (int Level, long Progress) Weapon(Machine m, uint package)
    {
        var rows = m.Store.Current()["progression"]!["packageProgress"]?.AsArray();
        var entry = rows?.OfType<JsonObject>().FirstOrDefault(e => e["id32"]?.ToString() == package.ToString(CultureInfo.InvariantCulture));
        return entry == null ? (0, 0) : (int.Parse(entry["level"]?.ToString() ?? "0", CultureInfo.InvariantCulture),
            long.Parse(entry["progress"]?.ToString() ?? "0", CultureInfo.InvariantCulture));
    }

    static string ReplayProfile(string root, string name)
    {
        var path = Directory.CreateDirectory(Path.Combine(root, name)).FullName;
        File.WriteAllText(Path.Combine(path, ProfileStore.FileName), """
            {"schemaVersion":1,"progression":{"experience":0,"onboardingState":0,"onboardingFlags":0},
             "inventory":{"items":[]},"customization":{}}
            """);
        return path;
    }

    static JsonObject EndBody(string missionId, params ulong[] participants)
    {
        var players = participants.Select(a => new { platformAccountId = a.ToString(CultureInfo.InvariantCulture) }).ToArray();
        return JsonSerializer.SerializeToNode(new
        {
            missionId, difficultyType = 5, missionSuccess = true,
            objectives = new[] { new { succeeded = true } },
            participants = players,
            badges = new object[] { new { id32 = 889185878L, amount = 1 }, new { id32 = 2320144617L, amount = 1 } }
        })!.AsObject();
    }

    static JsonObject D5EndBody(int fixture, string missionId, params (ulong Account, uint? Package)[] participants)
    {
        using var stream = typeof(ProfileBindingTests).Assembly.GetManifestResourceStream("D5." + fixture + ".json")
            ?? throw new InvalidDataException("Missing D5." + fixture);
        var body = JsonNode.Parse(stream)!.AsObject();
        body["missionId"] = missionId;
        var players = new JsonArray();
        foreach (var (account, package) in participants)
        {
            var player = new JsonObject { ["platformAccountId"] = account.ToString(CultureInfo.InvariantCulture) };
            if (package is { } id) player["progressedPackages"] = new JsonArray(new JsonObject { ["id32"] = id, ["factor"] = 1 });
            players.Add(player);
        }
        body["participants"] = players;
        return body;
    }

    static JsonNode End(Machine host, JsonObject body) =>
        host.Missions.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(body)).Reply;

    static string Start(Machine host) =>
        host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();

    static bool Eventually(Func<bool> test) => PickupShareTests.Eventually(test);

    static bool ValidId(string? value) =>
        value is { Length: 32 } && !value.All(c => c == '0') &&
        value.All(c => c is >= '0' and <= '9' or >= 'a' and <= 'f');

    static void RequireNoRewardIdentifiers(ConcurrentQueue<string> log, Pair pair)
    {
        var secrets = new[] { pair.HostId, pair.GuestId }
            .SelectMany(id => new[] { id.ToString("X", CultureInfo.InvariantCulture), id.ToString(CultureInfo.InvariantCulture) })
            .Concat(new[] { pair.Host.Store.ProfileId, pair.Guest.Store.ProfileId });
        Require(!log.Any(line => secrets.Any(secret => line.Contains(secret, StringComparison.OrdinalIgnoreCase))),
            "Reward log leaked an account or profile identifier.");
    }

    sealed class Wire(IPeerTransport inner) : IPeerTransport
    {
        public ulong LocalId => inner.LocalId;
        public event Action<ulong, byte[]>? Received { add => inner.Received += value; remove => inner.Received -= value; }
        public readonly List<(ulong Peer, byte[] Bytes, Frame Frame)> Sent = new();
        public readonly List<(ulong Peer, byte[] Bytes, Frame Frame)> Held = new();
        public Func<ulong, Frame, bool>? Hold = null;
        public void Start() => inner.Start();
        public void Send(ulong peer, byte[] bytes, bool reliable)
        {
            var frame = Frame.Decode(bytes);
            lock (Sent) Sent.Add((peer, bytes.ToArray(), frame));
            if (Hold?.Invoke(peer, frame) == true)
            {
                lock (Held) Held.Add((peer, bytes.ToArray(), frame));
                return;
            }
            inner.Send(peer, bytes, reliable);
        }
        public bool IsFriend(ulong peer) => inner.IsFriend(peer);
        public void Release((ulong Peer, byte[] Bytes, Frame Frame) item) => inner.Send(item.Peer, item.Bytes, true);
        public void Dispose() => inner.Dispose();
        public int CountSent(string type) { lock (Sent) return Sent.Count(item => item.Frame.Type == type); }
        public List<(ulong Peer, byte[] Bytes, Frame Frame)> SnapshotSent() { lock (Sent) return Sent.ToList(); }
        public List<(ulong Peer, byte[] Bytes, Frame Frame)> SnapshotHeld() { lock (Held) return Held.ToList(); }
    }

    sealed class Pair : IDisposable
    {
        public readonly InMemoryNetwork Network = new();
        public readonly ConcurrentQueue<string> Log = new();
        public readonly Dictionary<ulong, Wire> Wires = new();
        public readonly ulong HostId, GuestId;
        public readonly Machine Host, Guest;
        public string Connection = "", LobbyId = "";
        public Pair(string hostDir, string guestDir, ulong hostId = ProfileBindingTests.Host, ulong guestId = ProfileBindingTests.Guest)
        {
            HostId = hostId; GuestId = guestId;
            Host = Make(hostId, hostDir);
            Guest = Make(guestId, guestDir);
        }
        public Machine Make(ulong id, string directory) =>
            new(Network, id, Log, directory, wrap: inner => Wires[id] = new Wire(inner));
        public void CreateLobby()
        {
            Host.Lobby.FromLocal(MultiplayerTests.Create("create", HostId));
            Require(Host.Inbox.TryTake(out var lobby, TimeSpan.FromSeconds(5)), "No lobby reply.");
            Connection = lobby!.Text(4); LobbyId = lobby.Text(3);
        }
        public bool JoinGuest(Machine guest, ulong id, string op = "join")
        {
            guest.Lobby.FromLocal(MultiplayerTests.Join(op, id, Connection));
            return Eventually(() => Host.Lobby.InHostedLobby(id) && guest.Lobby.HostsJoinedLobby(HostId));
        }
        public void Join(bool waitHandshake = true)
        {
            CreateLobby();
            Require(JoinGuest(Guest, GuestId), "Join failed.");
            if (waitHandshake) WaitHandshake();
        }
        public void WaitHandshake() =>
            Require(Eventually(() => Host.Settlements.PeerConfirmed(GuestId) && Guest.Settlements.PeerConfirmed(HostId)), "Profile handshake failed.");
        public void AddGuest(Machine guest, ulong id)
        {
            Require(JoinGuest(guest, id), "Extra guest join failed.");
            Require(Eventually(() => Host.Settlements.PeerConfirmed(id) && guest.Settlements.PeerConfirmed(HostId)), "Extra guest handshake failed.");
        }
        public void LeaveGuest(Machine guest, ulong id, string op = "leave")
        {
            guest.Lobby.FromLocal(new Frame("lobby.leave").Add(op).Add(LobbyId).Add(LobbyService.EntityId(id)));
            Require(Eventually(() => !Host.Lobby.InHostedLobby(id) && !guest.Lobby.HostsJoinedLobby(HostId)), "Leave failed.");
        }
        public void Dispose() { Host.Dispose(); Guest.Dispose(); }
    }

    // ---------- Profile identity ----------

    static void TestProfileIdentity(string root)
    {
        static string Json(ProfileStore s) => s.TryGetResponse("/Progression", out var body) ? body.GetRawText() : "";
        var basic = ReplayProfile(root, "id-basic");
        string id;
        using (var s = ProfileStore.Open(basic, "starter"))
        {
            id = s.ProfileId;
            Require(id.Length == 32 && id.All(c => c is >= '0' and <= '9' or >= 'a' and <= 'f'), "id format");
            Require(s.Current()["progression"]!["coopProfileV1"]!["profileId"]!.ToString() == id, "hidden identity stored");
            Require(!Json(s).Contains("coopProfileV1", StringComparison.Ordinal) && !Json(s).Contains(id, StringComparison.Ordinal), "identity leaked in /Progression");
        }
        using (var reopened = ProfileStore.Open(basic))
            Require(reopened.ProfileId == id, "id changed on restart");

        var old = ReplayProfile(root, "id-old");
        string oldId;
        using (var s = ProfileStore.Open(old, "starter")) oldId = s.ProfileId;
        using (var again = ProfileStore.Open(old)) Require(again.ProfileId == oldId, "auto-created id not stable");
        Require(oldId != id, "old profile got same id as another profile");

        using (var a = ProfileStore.Open(ReplayProfile(root, "id-p1"), "starter"))
        using (var b = ProfileStore.Open(ReplayProfile(root, "id-p2"), "starter"))
            Require(a.ProfileId != b.ProfileId, "P1/P2 share an id");

        // Write failure during automatic creation: old file stays untouched, no id is returned.
        var wf = ReplayProfile(root, "id-writefail");
        var wfFile = Path.Combine(wf, ProfileStore.FileName);
        var wfBefore = File.ReadAllText(wfFile);
        var blocker = wfFile + ".tmp";
        Directory.CreateDirectory(blocker);
        var failed = false;
        try { using var s = ProfileStore.Open(wf, "starter"); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { failed = true; }
        finally { Directory.Delete(blocker); }
        Require(failed && File.ReadAllText(wfFile) == wfBefore, "write failure must not return/change profile");
        using (var s = ProfileStore.Open(wf, "starter")) Require(s.ProfileId.Length == 32, "id after write failure");

        // Corruption is an error, never silently regenerated.
        var bad = ReplayProfile(root, "id-corrupt");
        var badFile = Path.Combine(bad, ProfileStore.FileName);
        var badNode = JsonNode.Parse(File.ReadAllText(badFile))!.AsObject();
        badNode["progression"]!["coopProfileV1"] = new JsonObject { ["schemaVersion"] = 1, ["profileId"] = "BAD" };
        var badText = badNode.ToJsonString();
        File.WriteAllText(badFile, badText);
        var corruptRejected = false;
        try { using var s = ProfileStore.Open(bad, "starter"); }
        catch (InvalidDataException) { corruptRejected = true; }
        Require(corruptRejected && File.ReadAllText(badFile) == badText, "corrupted id must refuse without overwrite");

        // Parallel open is refused by the existing profile lease; id is unchanged.
        var par = ReplayProfile(root, "id-parallel");
        using (var first = ProfileStore.Open(par, "starter"))
        {
            var parId = first.ProfileId;
            var secondFailed = false;
            try { using var second = ProfileStore.Open(par); }
            catch (IOException) { secondFailed = true; }
            Require(secondFailed, "parallel open accepted");
            Require(first.ProfileId == parId, "id changed during parallel attempt");
        }

        // Copy keeps the same opaque id (identity is copied, not regenerated).
        var copy = ReplayProfile(root, "id-copy");
        File.Copy(Path.Combine(basic, ProfileStore.FileName), Path.Combine(copy, ProfileStore.FileName), true);
        using (var copied = ProfileStore.Open(copy)) Require(copied.ProfileId == id, "copy regenerated id");

        // Restore preserves a valid id from backup; a legacy backup without the section gets one and saves it.
        var restoreDir = ReplayProfile(root, "id-restore");
        string restoredId;
        using (var s = ProfileStore.Open(restoreDir, "starter")) restoredId = s.ProfileId;
        var backup = Path.Combine(root, "id-backup.json");
        File.Copy(Path.Combine(restoreDir, ProfileStore.FileName), backup, true);
        var backupWithId = backup + ".with-id";
        File.Copy(Path.Combine(restoreDir, ProfileStore.FileName), backupWithId, true);
        // Closed edit: replace id with another valid id.
        var curFile = Path.Combine(restoreDir, ProfileStore.FileName);
        var curNode = JsonNode.Parse(File.ReadAllText(curFile))!.AsObject();
        var otherId = Guid.NewGuid().ToString("N");
        curNode["progression"]!["coopProfileV1"]!["profileId"] = otherId;
        File.WriteAllText(curFile, curNode.ToJsonString());
        using (var s = ProfileStore.Open(restoreDir))
        {
            Require(s.ProfileId == otherId, "closed id edit not loaded");
            s.Restore(backupWithId);
            Require(s.ProfileId == restoredId, "restore did not preserve backup id");
        }
        var legacyBackup = backup + ".legacy";
        var legacyNode = JsonNode.Parse(File.ReadAllText(backupWithId))!.AsObject();
        legacyNode["progression"]!.AsObject().Remove("coopProfileV1");
        File.WriteAllText(legacyBackup, legacyNode.ToJsonString());
        using (var s = ProfileStore.Open(restoreDir))
        {
            s.Restore(legacyBackup);
            Require(s.ProfileId.Length == 32 && s.ProfileId != restoredId, "legacy restore should add a new id");
        }
        Console.WriteLine("PASS profile identity: random hidden persistent id, auto-create old, P1!=P2, write error, corruption, parallel, copy, restore, legacy backup");
    }

    // ---------- Lobby exchange ----------

    static void TestLobbyExchange(string root)
    {
        var pair = new Pair(ReplayProfile(root, "hello-host"), ReplayProfile(root, "hello-guest"));
        try
        {
            pair.Join();
            var hostId = pair.Host.Store.ProfileId;
            var guestId = pair.Guest.Store.ProfileId;
            Require(pair.Host.Settlements.PeerConfirmed(pair.GuestId) && pair.Guest.Settlements.PeerConfirmed(Host), "handshake not confirmed");
            Require(!pair.Log.Any(line => line.Contains(hostId, StringComparison.Ordinal) || line.Contains(guestId, StringComparison.Ordinal)), "profile id leaked in logs");
            var hostSent = pair.Wires[Host].SnapshotSent();
            var guestSent = pair.Wires[pair.GuestId].SnapshotSent();
            var hellos = hostSent.Concat(guestSent).Where(x => x.Frame.Type == MissionRewardShare.ProfileHelloType).ToList();
            var acks = hostSent.Concat(guestSent).Where(x => x.Frame.Type == MissionRewardShare.ProfileAckType).ToList();
            Require(hellos.Count >= 2 && acks.Count >= 2, "expected versioned hello and ack frames");
            Require(hellos.All(x => x.Frame.Count == 3 && x.Frame.Text(0) == "1" && ValidId(x.Frame.Text(1)) && ValidId(x.Frame.Text(2))), "hello schema/version");
            Require(acks.All(x => x.Frame.Count == 3 && x.Frame.Text(0) == "1" && ValidId(x.Frame.Text(1)) && ValidId(x.Frame.Text(2))), "ack schema/version");
            Require(hellos.Any(x => x.Frame.Text(1) == hostId) && hellos.Any(x => x.Frame.Text(1) == guestId), "both sides announce their id");
            Require(pair.Host.Settlements.PeerConfirmed(pair.GuestId) && pair.Guest.Settlements.PeerConfirmed(Host), "confirmed after frames");

            var now = DateTime.UtcNow.AddMinutes(1);
            var beforeHellos = pair.Wires[Host].CountSent(MissionRewardShare.ProfileHelloType) + pair.Wires[pair.GuestId].CountSent(MissionRewardShare.ProfileHelloType);
            pair.Host.Settlements.Retry(now);
            pair.Guest.Settlements.Retry(now);
            Thread.Sleep(150);
            var afterHellos = pair.Wires[Host].CountSent(MissionRewardShare.ProfileHelloType) + pair.Wires[pair.GuestId].CountSent(MissionRewardShare.ProfileHelloType);
            Require(afterHellos == beforeHellos, "confirmed handshake must stop repeating hello");

            // Unknown peer, invalid schema/version are ignored.
            var stranger = pair.Make(Stranger, ReplayProfile(root, "hello-stranger"));
            try
            {
                var forged = new Frame(MissionRewardShare.ProfileHelloType).Add("1").Add(Guid.NewGuid().ToString("N")).Add(Guid.NewGuid().ToString("N")).Encode();
                stranger.Link.Send(Host, forged, true);
                stranger.Link.Send(pair.GuestId, forged, true);
                pair.Host.Settlements.FromPeer(pair.GuestId, new Frame(MissionRewardShare.ProfileHelloType).Add("2").Add(guestId).Add(Guid.NewGuid().ToString("N")));
                Thread.Sleep(150);
                Require(!pair.Host.Settlements.PeerConfirmed(Stranger) && pair.Host.Settlements.PeerConfirmed(pair.GuestId), "unknown/invalid hello accepted");
            }
            finally { stranger.Dispose(); }

            var oldAck = pair.Wires[pair.GuestId].Sent.First(item => item.Frame.Type == MissionRewardShare.ProfileAckType).Bytes;
            // Leave stops announcements and clears the binding.
            pair.LeaveGuest(pair.Guest, pair.GuestId);
            Require(Eventually(() => !pair.Host.Settlements.PeerConfirmed(pair.GuestId)), "binding survived leave");
            var beforeLeaveRetry = pair.Wires[Host].CountSent(MissionRewardShare.ProfileHelloType) + pair.Wires[pair.GuestId].CountSent(MissionRewardShare.ProfileHelloType);
            pair.Host.Settlements.Retry(now.AddMinutes(2));
            pair.Guest.Settlements.Retry(now.AddMinutes(2));
            Thread.Sleep(150);
            Require(pair.Wires[Host].CountSent(MissionRewardShare.ProfileHelloType) + pair.Wires[pair.GuestId].CountSent(MissionRewardShare.ProfileHelloType) == beforeLeaveRetry,
                "hello repeated after leave");

            // Rejoin: block profile frames, inject the old ack (stale nonce), then let a fresh handshake finish.
            pair.Host.Drop = frame => frame.Type is MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType;
            pair.Guest.Drop = frame => frame.Type is MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType;
            Require(pair.JoinGuest(pair.Guest, pair.GuestId, "rejoin"), "rejoin failed");
            Thread.Sleep(200);
            Require(!pair.Host.Settlements.PeerConfirmed(pair.GuestId) && !pair.Guest.Settlements.PeerConfirmed(Host), "blocked handshake should not confirm");
            pair.Host.Settlements.FromPeer(pair.GuestId, Frame.Decode(oldAck));
            Require(!pair.Host.Settlements.PeerConfirmed(pair.GuestId), "stale ack confirmed a new session");
            pair.Host.Drop = null; pair.Guest.Drop = null;
            var rejoinTime = now.AddMinutes(10);
            pair.Host.Settlements.Retry(rejoinTime);
            pair.Guest.Settlements.Retry(rejoinTime);
            Require(Eventually(() => pair.Host.Settlements.PeerConfirmed(pair.GuestId) && pair.Guest.Settlements.PeerConfirmed(Host)), "renegotiation after reconnect");
            Require(pair.Wires[Host].CountSent(MissionRewardShare.ProfileHelloType) + pair.Wires[pair.GuestId].CountSent(MissionRewardShare.ProfileHelloType) > beforeLeaveRetry, "no fresh hello after reconnect");
            Console.WriteLine("PASS lobby exchange: versioned hello/ack over real handlers, peer/lobby checks, rate-limited stop on leave, reconnect renegotiation, stale ack rejected, no id in logs");
        }
        finally { pair.Dispose(); }
    }

    // ---------- Mission roster, queue storage, delivery and ACK ----------

    static Frame BoundFrame(ulong host, ulong guest, string mission, string recipientProfileId, string type = MissionRewardShare.FrameType, uint? package = null)
    {
        var frame = new Frame(type).Add(host.ToString(CultureInfo.InvariantCulture)).Add(guest.ToString(CultureInfo.InvariantCulture))
            .Add(mission).Add(5).Add(1).Add(1).Add(4).Add(0).Add(0).Add(recipientProfileId);
        if (type == MissionRewardShare.WeaponFrameType) frame.Add(package ?? Gun);
        return frame;
    }

    static string Leave(Machine guest, string lobbyId, ulong id, string op = "leave")
    {
        guest.Lobby.FromLocal(new Frame("lobby.leave").Add(op).Add(lobbyId).Add(LobbyService.EntityId(id)));
        return op;
    }

    static void TestMissionBinding(string root)
    {
        Directory.CreateDirectory(root);

        // 1. Normal Start, no guest Start/Activity, bound outbox, lost ACK retry clears.
        {
            var pair = new Pair(ReplayProfile(root, "normal-host"), ReplayProfile(root, "normal-guest"));
            try
            {
                pair.Join();
                var dropped = 0;
                pair.Host.Drop = frame => frame.Type == MissionRewardShare.AckType && Interlocked.Increment(ref dropped) == 1;
                var mission = Start(pair.Host); // guest never calls Start/Activity
                Require(Payout(End(pair.Host, EndBody(mission, pair.HostId, pair.GuestId))) == (175, 875, 8), "normal host payout");
                Require(Eventually(() => XP(pair.Guest) == 175 && QueueCount(pair.Host) == 1), "normal guest credit / queue kept");
                var entry = OutboxEntry(pair.Host, pair.GuestId, mission);
                Require(entry["RecipientProfileId"]?.ToString() == pair.Guest.Store.ProfileId, "outbox must store recipient profile id");
                var until = DateTime.Parse(entry["Until"]!.ToString(), CultureInfo.InvariantCulture, DateTimeStyles.RoundtripKind);
                Require(Math.Abs((until - DateTime.UtcNow.AddDays(30)).TotalMinutes) < 5, "outbox 30d window");
                Require(pair.Host.Store.Current()["progression"]!["coopRewardOutboxV1"]![$"{pair.HostId:X}/{pair.GuestId:X}/{mission}"]!["RecipientProfileId"]!.ToString() == pair.Guest.Store.ProfileId,
                    "binding persisted in profile");
                pair.Host.Drop = null;
                pair.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => QueueCount(pair.Host) == 0), "lost ACK retry clears queue");
                RequireNoRewardIdentifiers(pair.Log, pair);
                Require(XP(pair.Guest) == 175 && XP(pair.Host) == 175, "normal balances once");
                Console.WriteLine("PASS normal Start/no guest Start: recipientProfileId stored with payout, 30d Until, lost ACK retry 0+ACK, balances 175/875/8");
            }
            finally { pair.Dispose(); }
        }

        // 2. Guest joins on the fly after host Start.
        {
            var pair = new Pair(ReplayProfile(root, "late-host"), ReplayProfile(root, "late-guest"));
            try
            {
                pair.CreateLobby();
                var mission = Start(pair.Host);
                Require(pair.JoinGuest(pair.Guest, pair.GuestId), "mid-mission join");
                Require(Eventually(() => pair.Host.Settlements.PeerConfirmed(pair.GuestId) && pair.Guest.Settlements.PeerConfirmed(Host)), "mid-mission handshake");
                End(pair.Host, EndBody(mission, pair.HostId, pair.GuestId));
                Require(Eventually(() => XP(pair.Guest) == 175 && XP(pair.Host) == 175 && QueueCount(pair.Host) == 0), "mid-mission guest paid");
                Console.WriteLine("PASS mid-mission join: guest bound and paid once after Start");
            }
            finally { pair.Dispose(); }
        }

        // 3. Guest leaves mid-mission; delivery keeps departed profile binding; return pays once.
        {
            var pair = new Pair(ReplayProfile(root, "left-host"), ReplayProfile(root, "left-guest"));
            try
            {
                pair.Join();
                var guestId = pair.Guest.Store.ProfileId;
                var mission = Start(pair.Host);
                pair.LeaveGuest(pair.Guest, pair.GuestId);
                End(pair.Host, EndBody(mission, pair.HostId, pair.GuestId));
                Require(XP(pair.Guest) == 0 && QueueCount(pair.Host) == 1, "departed guest delivery queued");
                Require(OutboxEntry(pair.Host, pair.GuestId, mission)["RecipientProfileId"]?.ToString() == guestId, "departed recipient frozen");
                Require(pair.JoinGuest(pair.Guest, pair.GuestId, "rejoin"), "departed guest rejoin");
                Require(Eventually(() => pair.Host.Settlements.PeerConfirmed(pair.GuestId) && pair.Guest.Settlements.PeerConfirmed(Host)), "departed guest handshake");
                pair.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => XP(pair.Guest) == 175 && QueueCount(pair.Host) == 0), "departed guest paid on return");
                Console.WriteLine("PASS leave mid-mission: P1 binding kept in roster/outbox, P1 paid 175 once on return");
            }
            finally { pair.Dispose(); }
        }

        // 4. P1 leaves mid-mission, P2 joins same account before End: delivery stays bound to P1; P2 gets 0/no ACK; P1 return pays.
        {
            var profiles = Path.Combine(root, "profiles"); Directory.CreateDirectory(profiles);
            var p1Dir = ReplayProfile(profiles, "switch-P1"); var p2Dir = ReplayProfile(profiles, "switch-P2");
            var hostDir = ReplayProfile(root, "switch-host");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            using var host = new Machine(network, Host, log, hostDir);
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), "switch create");
            var connection = created!.Text(4); var lobbyId = created.Text(3);
            string p1Id, p2Id, mission;
            var p1 = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), "P1 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1.Settlements.PeerConfirmed(Host)), "P1 handshake");
                p1Id = p1.Store.ProfileId;
                mission = Start(host);
                Leave(p1, lobbyId, Guest);
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), "P1 leave");
            }
            finally { p1.Dispose(); }
            var p2 = new Machine(network, Guest, log, p2Dir);
            try
            {
                p2Id = p2.Store.ProfileId;
                Require(p2Id != p1Id, "P1/P2 ids must differ");
                p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "P2 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "P2 handshake");
                End(host, EndBody(mission, Host, Guest));
                Require(Eventually(() => QueueCount(host) == 1), "P1/P2 outbox queued");
                Require(OutboxEntry(host, Guest, mission)["RecipientProfileId"]?.ToString() == p1Id, "P2 late hello must not rebind mission");
                Thread.Sleep(150);
                Require(XP(p2) == 0 && QueueCount(host) == 1, "P2 must receive 0 and not ACK P1 delivery");
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Thread.Sleep(150);
                Require(XP(p2) == 0 && QueueCount(host) == 1, "P2 retry still refused");
            }
            finally { p2.Dispose(); }
            var p1Return = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1Return.Lobby.FromLocal(MultiplayerTests.Join("j3", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1Return.Lobby.HostsJoinedLobby(Host)), "P1 return join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1Return.Settlements.PeerConfirmed(Host)), "P1 return handshake");
                Require(OutboxEntry(host, Guest, mission)["RecipientProfileId"]?.ToString() == p1Id, "outbox still P1");
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(40));
                Require(Eventually(() => XP(p1Return) == 175 && QueueCount(host) == 0), "P1 return paid original once");
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(60));
                Thread.Sleep(100);
                using var p2Store = ProfileStore.Open(p2Dir);
                Require(XP(p1Return) == 175 && long.Parse(p2Store.Current()["progression"]!["experience"]!.ToString(), CultureInfo.InvariantCulture) == 0,
                    "P1 paid once, P2 stays zero");
            }
            finally { p1Return.Dispose(); }
            Console.WriteLine("PASS P1->P2 before delivery: outbox frozen to P1; P2=0/no ACK/queue kept; P1 return=175 once; late hello no rebind");
        }

        // 5. End without Start (guest Start is never used): no roster/mission record -> fail closed.
        {
            var pair = new Pair(ReplayProfile(root, "nostart-host"), ReplayProfile(root, "nostart-guest"));
            try
            {
                pair.Join();
                var mission = Guid.NewGuid().ToString("D");
                End(pair.Host, EndBody(mission, pair.HostId, pair.GuestId));
                Require(Eventually(() => QueueCount(pair.Host) == 1), "no-Start unbound queue");
                Require(OutboxEntry(pair.Host, pair.GuestId, mission)["RecipientProfileId"] == null, "no-Start must stay unbound");
                Require(XP(pair.Guest) == 0, "no-Start paid without roster");
                Console.WriteLine("PASS no-Start End without roster: unbound fail-closed, guest not paid");
            }
            finally { pair.Dispose(); }
        }

        // 6. Reject wrong recipient/legacy before balance, weapon and display; ACK must match host/peer/mission/recipient.
        {
            var pair = new Pair(ReplayProfile(root, "ack-host"), ReplayProfile(root, "ack-guest"));
            try
            {
                pair.Join();
                var guestId = pair.Guest.Store.ProfileId;
                var before = (XP(pair.Guest), Held(pair.Guest, MissionService.RequisitionMixId), Held(pair.Guest, MissionService.MedalsMixId), Weapon(pair.Guest, Gun));
                var wrongId = Guid.NewGuid().ToString("N");
                var randomMission = Guid.NewGuid().ToString("D");
                var acksBefore = pair.Wires[pair.GuestId].CountSent(MissionRewardShare.AckType);
                pair.Guest.Settlements.FromPeer(Host, BoundFrame(Host, pair.GuestId, randomMission, wrongId));
                pair.Guest.Settlements.FromPeer(Host, BoundFrame(Host, pair.GuestId, randomMission, wrongId, MissionRewardShare.WeaponFrameType, Gun));
                pair.Guest.Settlements.FromPeer(Host, new Frame(MissionRewardShare.LegacyFrameType)
                    .Add(Host.ToString(CultureInfo.InvariantCulture)).Add(pair.GuestId.ToString(CultureInfo.InvariantCulture)).Add(randomMission)
                    .Add(5).Add(1).Add(1).Add(4).Add(0).Add(0));
                Thread.Sleep(150);
                Require((XP(pair.Guest), Held(pair.Guest, MissionService.RequisitionMixId), Held(pair.Guest, MissionService.MedalsMixId), Weapon(pair.Guest, Gun)) == before,
                    "wrong recipient/legacy frame changed balance/weapon");
                Require(pair.Wires[pair.GuestId].CountSent(MissionRewardShare.AckType) == acksBefore, "wrong recipient/legacy frame sent ACK");
                Require(pair.Log.Any(line => line.Contains("recipient profile mismatch", StringComparison.Ordinal)) && pair.Log.Any(line => line.Contains("legacy message without recipient binding", StringComparison.Ordinal)),
                    "expected rejection logs");

                var dropped = 0;
                pair.Host.Drop = frame => frame.Type == MissionRewardShare.AckType && Interlocked.Increment(ref dropped) == 1;
                var mission = Start(pair.Host);
                End(pair.Host, EndBody(mission, pair.HostId, pair.GuestId));
                Require(Eventually(() => XP(pair.Guest) == 175 && QueueCount(pair.Host) == 1), "ACK test pending");
                pair.Host.Settlements.FromPeer(pair.GuestId, new Frame(MissionRewardShare.LegacyAckType).Add(mission));
                pair.Host.Settlements.FromPeer(pair.GuestId, new Frame(MissionRewardShare.AckType).Add(mission));
                pair.Host.Settlements.FromPeer(pair.GuestId, new Frame(MissionRewardShare.AckType).Add(mission).Add(wrongId));
                pair.Host.Settlements.FromPeer(pair.GuestId, new Frame(MissionRewardShare.AckType).Add(Guid.NewGuid().ToString("D")).Add(guestId));
                Require(QueueCount(pair.Host) == 1, "legacy/wrong ACK removed outbox");
                pair.Host.Drop = null;
                pair.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => QueueCount(pair.Host) == 0), "bound retry ACK clears outbox");
                Require(XP(pair.Guest) == 175, "guest paid once");
                Console.WriteLine("PASS recipient/ACK checks: wrong id/legacy rejected before balance/weapon/display; forged/legacy ACK ignored; retry duplicate 0+bound ACK clears");
            }
            finally { pair.Dispose(); }
        }

        // 7. Storage survives reopen, does not extend Until; legacy/invalid recipient entries never pay or get pruned early.
        {
            var hostDir = ReplayProfile(root, "storage-host"); var guestDir = ReplayProfile(root, "storage-guest");
            string mission, until;
            var network1 = new InMemoryNetwork(); var log1 = new ConcurrentQueue<string>();
            using (var host = new Machine(network1, Host, log1, hostDir))
            using (var guest = new Machine(network1, Guest, log1, guestDir))
            {
                host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
                Require(host.Inbox.TryTake(out var lobby, 5000), "storage create");
                guest.Lobby.FromLocal(MultiplayerTests.Join("j", Guest, lobby!.Text(4)));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && guest.Lobby.HostsJoinedLobby(Host)), "storage join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && guest.Settlements.PeerConfirmed(Host)), "storage handshake");
                guest.Drop = frame => frame.Type is MissionRewardShare.FrameType or MissionRewardShare.EconomyType or MissionRewardShare.WeaponFrameType;
                mission = Start(host);
                End(host, EndBody(mission, Host, Guest));
                Require(Eventually(() => QueueCount(host) == 1), "storage pending");
                var entry = OutboxEntry(host, Guest, mission);
                until = entry["Until"]!.ToString();
                Require(entry["RecipientProfileId"]?.ToString() == guest.Store.ProfileId, "storage recipient");
            }
            var network2 = new InMemoryNetwork(); var log2 = new ConcurrentQueue<string>();
            using (var host = new Machine(network2, Host, log2, hostDir))
            using (var guest = new Machine(network2, Guest, log2, guestDir))
            {
                host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
                Require(host.Inbox.TryTake(out var lobby, 5000), "storage create2");
                guest.Lobby.FromLocal(MultiplayerTests.Join("j", Guest, lobby!.Text(4)));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && guest.Lobby.HostsJoinedLobby(Host)), "storage join2");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && guest.Settlements.PeerConfirmed(Host)), "storage handshake2");
                Require(QueueCount(host) == 1 && OutboxEntry(host, Guest, mission)["RecipientProfileId"]?.ToString() == guest.Store.ProfileId, "binding restored");
                Require(OutboxEntry(host, Guest, mission)["Until"]!.ToString() == until, "Until changed on reopen");
            }
            // Legacy (missing RecipientProfileId) and corrupt id entries: no payout, no early deletion, expiry still removes.
            foreach (var variant in new[] { "legacy", "corrupt" })
            {
                var hDir = ReplayProfile(root, variant + "-host"); var gDir = ReplayProfile(root, variant + "-guest");
                string m; string key;
                var net = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
                using (var h = new Machine(net, Host, log, hDir))
                using (var g = new Machine(net, Guest, log, gDir))
                {
                    h.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
                    Require(h.Inbox.TryTake(out var lobby, 5000), "legacy create");
                    g.Lobby.FromLocal(MultiplayerTests.Join("j", Guest, lobby!.Text(4)));
                    Require(Eventually(() => h.Lobby.InHostedLobby(Guest) && g.Lobby.HostsJoinedLobby(Host)), "legacy join");
                    Require(Eventually(() => h.Settlements.PeerConfirmed(Guest) && g.Settlements.PeerConfirmed(Host)), "legacy handshake");
                    g.Drop = frame => frame.Type is MissionRewardShare.FrameType or MissionRewardShare.EconomyType or MissionRewardShare.WeaponFrameType;
                    m = Start(h); key = $"{Host:X}/{Guest:X}/{m}";
                    End(h, EndBody(m, Host, Guest));
                    Require(Eventually(() => QueueCount(h) == 1), "legacy pending");
                }
                var file = Path.Combine(hDir, ProfileStore.FileName);
                var node = JsonNode.Parse(File.ReadAllText(file))!.AsObject();
                var outbox = node["progression"]!["coopRewardOutboxV1"]![key]!.AsObject();
                if (variant == "legacy") outbox.Remove("RecipientProfileId");
                else outbox["RecipientProfileId"] = "bad";
                var text = node.ToJsonString(); File.WriteAllText(file, text);
                using (var h = new Machine(new InMemoryNetwork(), Host, new ConcurrentQueue<string>(), hDir))
                    Require(h.Store.Current()["progression"]!["coopRewardOutboxV1"]![key] != null, "edited outbox load");
                var net2 = new InMemoryNetwork(); var legacyLog = new ConcurrentQueue<string>();
                using (var h = new Machine(net2, Host, legacyLog, hDir))
                using (var g = new Machine(net2, Guest, legacyLog, gDir))
                {
                    h.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
                    Require(h.Inbox.TryTake(out var lobby, 5000), "legacy create2");
                    g.Lobby.FromLocal(MultiplayerTests.Join("j", Guest, lobby!.Text(4)));
                    Require(Eventually(() => h.Lobby.InHostedLobby(Guest) && g.Lobby.HostsJoinedLobby(Host)), "legacy join2");
                    Require(Eventually(() => h.Settlements.PeerConfirmed(Guest) && g.Settlements.PeerConfirmed(Host)), "legacy handshake2");
                    var now = DateTime.UtcNow;
                    h.Settlements.Retry(now.AddSeconds(20));
                    Thread.Sleep(150);
                    Require(XP(g) == 0 && QueueCount(h) == 1, variant + " entry must not pay or vanish early");
                    Require(legacyLog.Any(line => line.Contains("unbound recipient", StringComparison.Ordinal)), variant + " missing unbound log");
                    h.Settlements.Retry(now.AddDays(31));
                    Require(Eventually(() => QueueCount(h) == 0), variant + " expiry cleanup");
                    Require(XP(g) == 0, variant + " expiry must not pay");
                }
                Console.WriteLine($"PASS {variant} outbox: no account-only payout, entry kept until normal expiry, no id guess");
            }
            Console.WriteLine("PASS queue storage: binding restored with payout, Until not extended, legacy/corrupt fail closed and expire");
        }
    }

    // ---------- Controlled loss, reorder, delay across lobby change ----------

    static bool IsRewardFrame(Frame frame) =>
        frame.Type is MissionRewardShare.FrameType or MissionRewardShare.EconomyType or MissionRewardShare.WeaponFrameType;

    static void TestLosses(string root)
    {
        Directory.CreateDirectory(root);

        // 1. First profile hello lost at host: retries recover the binding; mission pays once.
        {
            var pair = new Pair(ReplayProfile(root, "hello-loss-host"), ReplayProfile(root, "hello-loss-guest"));
            try
            {
                int seen = 0, dropped = 0;
                pair.Host.Drop = frame =>
                {
                    if (frame.Type != MissionRewardShare.ProfileHelloType) return false;
                    if (Interlocked.Increment(ref seen) != 1) return false;
                    Interlocked.Exchange(ref dropped, 1);
                    return true;
                };
                pair.CreateLobby();
                Require(pair.JoinGuest(pair.Guest, pair.GuestId), "hello-loss join");
                var now = DateTime.UtcNow;
                pair.Host.Settlements.Retry(now.AddSeconds(20));
                pair.Guest.Settlements.Retry(now.AddSeconds(20));
                Require(Eventually(() => pair.Host.Settlements.PeerConfirmed(pair.GuestId) && pair.Guest.Settlements.PeerConfirmed(Host)), "hello-loss handshake recovery");
                Require(Volatile.Read(ref dropped) == 1, "first hello not dropped");
                var m = Start(pair.Host);
                End(pair.Host, EndBody(m, Host, pair.GuestId));
                Require(Eventually(() => XP(pair.Guest) == 175 && QueueCount(pair.Host) == 0), "hello-loss mission paid once");
                Console.WriteLine("PASS first profile hello lost: retry recovered handshake, recipient paid 175 once, queue=0");
            }
            finally { pair.Dispose(); }
        }

        // 2. First profile ack lost at guest: retry recovers; mission pays once.
        {
            var pair = new Pair(ReplayProfile(root, "ack-loss-host"), ReplayProfile(root, "ack-loss-guest"));
            try
            {
                int seen = 0, dropped = 0;
                pair.Guest.Drop = frame =>
                {
                    if (frame.Type != MissionRewardShare.ProfileAckType) return false;
                    if (Interlocked.Increment(ref seen) != 1) return false;
                    Interlocked.Exchange(ref dropped, 1);
                    return true;
                };
                pair.CreateLobby();
                Require(pair.JoinGuest(pair.Guest, pair.GuestId), "profile-ack-loss join");
                pair.Guest.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => pair.Host.Settlements.PeerConfirmed(pair.GuestId) && pair.Guest.Settlements.PeerConfirmed(Host)), "profile-ack-loss handshake recovery");
                Require(Volatile.Read(ref dropped) == 1, "first profile ack not dropped");
                var m = Start(pair.Host);
                End(pair.Host, EndBody(m, Host, pair.GuestId));
                Require(Eventually(() => XP(pair.Guest) == 175 && QueueCount(pair.Host) == 0), "profile-ack-loss mission paid once");
                Console.WriteLine("PASS first profile confirmation lost: retry recovered, recipient paid 175 once, queue=0");
            }
            finally { pair.Dispose(); }
        }

        // 3. First result lost: host keeps queue; retry delivers once.
        {
            var pair = new Pair(ReplayProfile(root, "result-loss-host"), ReplayProfile(root, "result-loss-guest"));
            try
            {
                pair.Join();
                int dropped = 0;
                pair.Guest.Drop = frame => IsRewardFrame(frame) && Interlocked.Increment(ref dropped) == 1;
                var m = Start(pair.Host);
                End(pair.Host, EndBody(m, Host, pair.GuestId));
                Require(Eventually(() => Volatile.Read(ref dropped) == 1 && XP(pair.Guest) == 0 && QueueCount(pair.Host) == 1), "first result dropped");
                pair.Guest.Drop = null;
                pair.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => XP(pair.Guest) == 175 && QueueCount(pair.Host) == 0), "result retry paid once");
                pair.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(40));
                Thread.Sleep(100);
                Require(XP(pair.Guest) == 175, "result retry duplicate paid");
                Console.WriteLine("PASS first result lost: queue=1, retry paid 175 once, duplicate 0, queue=0");
            }
            finally { pair.Dispose(); }
        }

        // 4. First reward ACK lost: retry duplicate 0 + bound ACK clears.
        {
            var pair = new Pair(ReplayProfile(root, "reward-ack-host"), ReplayProfile(root, "reward-ack-guest"));
            try
            {
                pair.Join();
                int dropped = 0;
                pair.Host.Drop = frame => frame.Type == MissionRewardShare.AckType && Interlocked.Increment(ref dropped) == 1;
                var m = Start(pair.Host);
                End(pair.Host, EndBody(m, Host, pair.GuestId));
                Require(Eventually(() => Volatile.Read(ref dropped) == 1 && XP(pair.Guest) == 175 && QueueCount(pair.Host) == 1), "first reward ack dropped");
                pair.Host.Drop = null;
                pair.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => QueueCount(pair.Host) == 0), "reward ack retry clears");
                Require(XP(pair.Guest) == 175, "reward ack retry paid twice");
                Console.WriteLine("PASS first reward ACK lost: guest=175 once, retry duplicate 0 + bound ACK, queue=0");
            }
            finally { pair.Dispose(); }
        }

        // 5. Reordered results: held frames delivered second-then-first still pay both once and ACK both.
        {
            var pair = new Pair(ReplayProfile(root, "reorder-host"), ReplayProfile(root, "reorder-guest"));
            try
            {
                pair.Join();
                pair.Wires[Host].Hold = (_, frame) => IsRewardFrame(frame);
                var m1 = Start(pair.Host);
                End(pair.Host, EndBody(m1, Host, pair.GuestId));
                var m2 = Start(pair.Host);
                End(pair.Host, EndBody(m2, Host, pair.GuestId));
                Require(Eventually(() => pair.Wires[Host].SnapshotHeld().Count == 2 && QueueCount(pair.Host) == 2), "held results");
                pair.Wires[Host].Hold = null;
                var held = pair.Wires[Host].SnapshotHeld();
                foreach (var item in held.AsEnumerable().Reverse())
                    pair.Guest.Settlements.FromPeer(Host, Frame.Decode(item.Bytes));
                Require(Eventually(() => XP(pair.Guest) == 350 && QueueCount(pair.Host) == 0), "reordered results paid both");
                Require(Balance(pair.Guest) == (350, 1750, 16), "reordered balance");
                pair.Guest.Settlements.FromPeer(Host, Frame.Decode(held[0].Bytes));
                Thread.Sleep(100);
                Require(XP(pair.Guest) == 350, "replayed reordered result paid twice");
                Console.WriteLine("PASS reordered results (second then first): both paid once, balances 350/1750/16, queue=0");
            }
            finally { pair.Dispose(); }
        }

        // 6. Delayed result arrives after lobby switch P1->P2: P2 rejects; P1 return pays once.
        {
            var profiles = Path.Combine(root, "profiles"); Directory.CreateDirectory(profiles);
            var p1Dir = ReplayProfile(profiles, "delay-P1"); var p2Dir = ReplayProfile(profiles, "delay-P2");
            var hostDir = ReplayProfile(root, "delay-host");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            Wire wHost = null!;
            using var host = new Machine(network, Host, log, hostDir, wrap: inner => wHost = new Wire(inner));
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), "delay create");
            var connection = created!.Text(4); var lobbyId = created.Text(3);
            string mission; string p1Id;
            (ulong Peer, byte[] Bytes, Frame Frame) heldItem = default;
            var p1 = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), "delay P1 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1.Settlements.PeerConfirmed(Host)), "delay P1 handshake");
                p1Id = p1.Store.ProfileId;
                mission = Start(host);
                wHost.Hold = (_, frame) => IsRewardFrame(frame);
                End(host, EndBody(mission, Host, Guest));
                Require(Eventually(() => wHost.SnapshotHeld().Count == 1 && QueueCount(host) == 1), "delayed result held");
                heldItem = wHost.SnapshotHeld()[0];
                Require(XP(p1) == 0, "P1 got held result early");
                Leave(p1, lobbyId, Guest);
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), "delay P1 leave");
            }
            finally { p1.Dispose(); }
            var p2 = new Machine(network, Guest, log, p2Dir);
            try
            {
                p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "delay P2 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "delay P2 handshake");
                // Deliver the old held packet to P2 directly (reordered/delayed across the lobby change).
                p2.Settlements.FromPeer(Host, Frame.Decode(heldItem.Bytes));
                Thread.Sleep(150);
                Require(XP(p2) == 0 && QueueCount(host) == 1, "P2 accepted delayed P1 packet");
                Require(log.Any(line => line.Contains("recipient profile mismatch", StringComparison.Ordinal)), "missing P2 mismatch log");
            }
            finally { p2.Dispose(); }
            wHost.Hold = null;
            var p1Return = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1Return.Lobby.FromLocal(MultiplayerTests.Join("j3", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1Return.Lobby.HostsJoinedLobby(Host)), "delay P1 return join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1Return.Settlements.PeerConfirmed(Host)), "delay P1 return handshake");
                Require(OutboxEntry(host, Guest, mission)["RecipientProfileId"]?.ToString() == p1Id, "held delivery binding changed");
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => XP(p1Return) == 175 && QueueCount(host) == 0), "P1 return paid once");
            }
            finally { p1Return.Dispose(); }
            Console.WriteLine("PASS delayed result across lobby change: P2=0/no ACK/queue kept, binding stayed P1, P1 return=175 once");
        }

        // 7. All profile hello/ack lost until mission end: unbound frozen, late hello must not rebind, expires day 31.
        {
            var pair = new Pair(ReplayProfile(root, "nohello-host"), ReplayProfile(root, "nohello-guest"));
            try
            {
                pair.Host.Drop = frame => frame.Type is MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType;
                pair.Guest.Drop = frame => frame.Type is MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType;
                pair.CreateLobby();
                Require(pair.JoinGuest(pair.Guest, pair.GuestId), "nohello join");
                Thread.Sleep(200);
                Require(!pair.Host.Settlements.PeerConfirmed(pair.GuestId) && !pair.Guest.Settlements.PeerConfirmed(Host), "blocked handshake confirmed");
                var mission = Start(pair.Host);
                End(pair.Host, EndBody(mission, Host, pair.GuestId));
                Require(QueueCount(pair.Host) == 1 && XP(pair.Guest) == 0, "unbound delivery paid");
                Require(OutboxEntry(pair.Host, pair.GuestId, mission)["RecipientProfileId"] == null, "unbound recipient must have no id");
                Require(pair.Log.Any(line => line.Contains("unbound recipient", StringComparison.Ordinal)), "missing unbound log");
                pair.Host.Drop = null; pair.Guest.Drop = null;
                var now = DateTime.UtcNow;
                pair.Host.Settlements.Retry(now.AddSeconds(20));
                pair.Guest.Settlements.Retry(now.AddSeconds(20));
                Require(Eventually(() => pair.Host.Settlements.PeerConfirmed(pair.GuestId) && pair.Guest.Settlements.PeerConfirmed(Host)), "late handshake");
                Require(OutboxEntry(pair.Host, pair.GuestId, mission)["RecipientProfileId"] == null, "late hello rebound frozen mission");
                pair.Host.Settlements.Retry(now.AddSeconds(40));
                Thread.Sleep(150);
                Require(XP(pair.Guest) == 0 && QueueCount(pair.Host) == 1, "late hello paid or removed unbound entry");
                pair.Host.Settlements.Retry(now.AddDays(31));
                Require(Eventually(() => QueueCount(pair.Host) == 0), "unbound entry expiry");
                Require(XP(pair.Guest) == 0, "expired unbound entry paid");
                RequireNoRewardIdentifiers(pair.Log, pair);
                Console.WriteLine("PASS all hello/ack lost until end: unbound frozen/queue kept/guest=0; late hello no rebind; day31 expiry no payout");
            }
            finally { pair.Dispose(); }
        }
    }

    // ---------- Two real backends, five no-Start missions, P1/P2, restart, role change ----------

    static void TestTwoBackends(string root)
    {
        Directory.CreateDirectory(root);
        var hostDir = ReplayProfile(root, "two-host");
        var guestDir = ReplayProfile(root, "two-guest");
        var pair = new Pair(hostDir, guestDir);
        try
        {
            pair.Join();
            for (var i = 1; i <= 2; i++)
            {
                var m = Start(pair.Host);
                var reply = End(pair.Host, D5EndBody(3, m, (Host, Gun), (pair.GuestId, Gun)));
                Require(Payout(reply) == (500, 2308, 8), "D5 fixture3 host payout");
                Require(Eventually(() => Balance(pair.Guest) == (500L * i, 2308L * i, 8L * i) && QueueCount(pair.Host) == 0),
                    "D5 guest cumulative " + Format(Balance(pair.Guest)));
            }
            Require(Balance(pair.Host) == (1000, 4616, 16), "host after two");
            Require(Weapon(pair.Host, Gun) == Weapon(pair.Guest, Gun), "weapon after two differs");
            RequireNoRewardIdentifiers(pair.Log, pair);
        }
        finally { pair.Dispose(); }

        var reopened = new Pair(hostDir, guestDir);
        try
        {
            reopened.Join();
            Require(Balance(reopened.Host) == (1000, 4616, 16) && Balance(reopened.Guest) == (1000, 4616, 16), "balances after restart");
            var weaponAfterTwo = Weapon(reopened.Host, Gun);
            Require(weaponAfterTwo == Weapon(reopened.Guest, Gun), "weapon after restart differs");
            for (var i = 3; i <= 5; i++)
            {
                var m = Start(reopened.Host);
                var reply = End(reopened.Host, D5EndBody(3, m, (Host, Gun), (reopened.GuestId, Gun)));
                Require(Payout(reply) == (500, 2308, 8), "D5 host payout " + i);
                Require(Eventually(() => Balance(reopened.Guest) == (500L * i, 2308L * i, 8L * i) && QueueCount(reopened.Host) == 0),
                    "D5 guest cumulative " + i + " " + Format(Balance(reopened.Guest)));
            }
            Require(Balance(reopened.Host) == (2500, 11540, 40) && Balance(reopened.Guest) == (2500, 11540, 40), "five-mission totals");
            Require(Weapon(reopened.Host, Gun) == Weapon(reopened.Guest, Gun) && Weapon(reopened.Host, Gun) != (0, 0), "five-mission weapon state");
            Console.WriteLine($"PASS two backends: 5 guest-no-Start/no-Activity D5 missions host/guest 2500/11540/40, weapon {Weapon(reopened.Host, Gun)}, per mission 500/2308/8, queue=0, restart preserved");
        }
        finally { reopened.Dispose(); }

        // P1->P2 before first delivery, D5 + weapon; P2=0, P1 original once.
        {
            var profiles = Path.Combine(root, "profiles"); Directory.CreateDirectory(profiles);
            var p1Dir = ReplayProfile(profiles, "two-P1"); var p2Dir = ReplayProfile(profiles, "two-P2");
            var hDir = ReplayProfile(root, "two-switch-host");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            using var host = new Machine(network, Host, log, hDir);
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), "switch create");
            var connection = created!.Text(4); var lobbyId = created.Text(3);
            string p1Id, mission;
            var p1 = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), "switch P1 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1.Settlements.PeerConfirmed(Host)), "switch P1 handshake");
                p1Id = p1.Store.ProfileId;
                mission = Start(host);
                p1.Drop = IsRewardFrame;
                var reply = End(host, D5EndBody(3, mission, (Host, Gun), (Guest, Gun)));
                Require(Payout(reply) == (500, 2308, 8), "switch host payout");
                Require(Eventually(() => QueueCount(host) == 1) && XP(p1) == 0, "switch P1 first delivery lost");
                Leave(p1, lobbyId, Guest);
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), "switch P1 leave");
            }
            finally { p1.Dispose(); }
            var p2 = new Machine(network, Guest, log, p2Dir);
            try
            {
                p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "switch P2 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "switch P2 handshake");
                Require(OutboxEntry(host, Guest, mission)["RecipientProfileId"]?.ToString() == p1Id, "switch P1 binding frozen");
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Thread.Sleep(150);
                Require(Balance(p2) == (0, 0, 0) && Weapon(p2, Gun) == (0, 0) && QueueCount(host) == 1, "switch P2 must get 0/no weapon/no ACK");
            }
            finally { p2.Dispose(); }
            var p1Return = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1Return.Lobby.FromLocal(MultiplayerTests.Join("j3", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1Return.Lobby.HostsJoinedLobby(Host)), "switch P1 return join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1Return.Settlements.PeerConfirmed(Host)), "switch P1 return handshake");
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(40));
                Require(Eventually(() => Balance(p1Return) == (500, 2308, 8) && QueueCount(host) == 0), "switch P1 return original payout");
                var p1Weapon = Weapon(p1Return, Gun);
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(60));
                Thread.Sleep(100);
                Require(Balance(p1Return) == (500, 2308, 8) && Weapon(p1Return, Gun) == p1Weapon, "switch P1 duplicate after return");
                using var p2Store = ProfileStore.Open(p2Dir);
                Require(long.Parse(p2Store.Current()["progression"]!["experience"]!.ToString(), CultureInfo.InvariantCulture) == 0, "switch P2 persisted 0");
                Console.WriteLine($"PASS P1->P2 before delivery (D5): outbox frozen P1; P2 0/no ACK/queue kept; P1 return=500/2308/8 once, weapon {p1Weapon}");
            }
            finally { p1Return.Dispose(); }
        }

        // P1->P2 after lost reward ACK: P2 cannot clear; P1 return duplicate 0 + bound ACK clears; weapon preserved once.
        {
            var profiles = Path.Combine(root, "profiles"); Directory.CreateDirectory(profiles);
            var p1Dir = ReplayProfile(profiles, "twoack-P1"); var p2Dir = ReplayProfile(profiles, "twoack-P2");
            var hDir = ReplayProfile(root, "twoack-host");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            using var host = new Machine(network, Host, log, hDir);
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), "ack create");
            var connection = created!.Text(4); var lobbyId = created.Text(3);
            string p1Id, mission;
            var p1 = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), "ack P1 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1.Settlements.PeerConfirmed(Host)), "ack P1 handshake");
                p1Id = p1.Store.ProfileId;
                mission = Start(host);
                var dropped = 0;
                host.Drop = frame => frame.Type == MissionRewardShare.AckType && Interlocked.Increment(ref dropped) == 1;
                var reply = End(host, D5EndBody(3, mission, (Host, Gun), (Guest, Gun)));
                Require(Payout(reply) == (500, 2308, 8), "ack host payout");
                Require(Eventually(() => Balance(p1) == (500, 2308, 8) && QueueCount(host) == 1), "ack P1 credited/queue");
                host.Drop = null;
                Leave(p1, lobbyId, Guest);
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), "ack P1 leave");
            }
            finally { p1.Dispose(); }
            var p2 = new Machine(network, Guest, log, p2Dir);
            try
            {
                p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "ack P2 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "ack P2 handshake");
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Thread.Sleep(150);
                Require(Balance(p2) == (0, 0, 0) && QueueCount(host) == 1, "ack P2 cleared/credited P1 queue");
            }
            finally { p2.Dispose(); }
            var p1Return = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1Return.Lobby.FromLocal(MultiplayerTests.Join("j3", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1Return.Lobby.HostsJoinedLobby(Host)), "ack P1 return join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1Return.Settlements.PeerConfirmed(Host)), "ack P1 return handshake");
                host.Settlements.Retry(DateTime.UtcNow.AddSeconds(40));
                Require(Eventually(() => QueueCount(host) == 0), "ack P1 return bound ACK");
                Require(Balance(p1Return) == (500, 2308, 8), "ack P1 duplicate changed balance");
            }
            finally { p1Return.Dispose(); }
            Console.WriteLine("PASS P1->P2 after lost ACK (D5): P2=0/no ACK/queue kept; P1 return duplicate 0 + bound ACK, balance 500/2308/8 once");
        }

        // Late join and role swap (previous guest hosts, previous host joins).
        {
            var late = new Pair(ReplayProfile(root, "two-late-host"), ReplayProfile(root, "two-late-guest"));
            try
            {
                late.CreateLobby();
                var mission = Start(late.Host);
                Require(late.JoinGuest(late.Guest, late.GuestId), "two late join");
                Require(Eventually(() => late.Host.Settlements.PeerConfirmed(late.GuestId) && late.Guest.Settlements.PeerConfirmed(Host)), "two late handshake");
                End(late.Host, D5EndBody(3, mission, (Host, Gun), (late.GuestId, Gun)));
                Require(Eventually(() => Balance(late.Guest) == (500, 2308, 8) && QueueCount(late.Host) == 0), "two late guest paid");
            }
            finally { late.Dispose(); }
        }
        {
            var swapHostDir = ReplayProfile(root, "two-swap-host");
            var swapGuestDir = ReplayProfile(root, "two-swap-guest");
            var first = new Pair(swapHostDir, swapGuestDir);
            string hostProfileId, guestProfileId;
            try
            {
                first.Join();
                hostProfileId = first.Host.Store.ProfileId;
                guestProfileId = first.Guest.Store.ProfileId;
                var m = Start(first.Host);
                End(first.Host, D5EndBody(3, m, (Host, Gun), (first.GuestId, Gun)));
                Require(Eventually(() => Balance(first.Guest) == (500, 2308, 8) && QueueCount(first.Host) == 0), "swap seed");
            }
            finally { first.Dispose(); }
            var net = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            using var newHost = new Machine(net, Host, log, swapGuestDir); // previous guest profile now hosts
            using var newGuest = new Machine(net, Guest, log, swapHostDir); // previous host profile now joins
            Require(newHost.Store.ProfileId == guestProfileId && newGuest.Store.ProfileId == hostProfileId, "role swap profiles");
            newHost.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(newHost.Inbox.TryTake(out var created, 5000), "swap create");
            newGuest.Lobby.FromLocal(MultiplayerTests.Join("j", Guest, created!.Text(4)));
            Require(Eventually(() => newHost.Lobby.InHostedLobby(Guest) && newGuest.Lobby.HostsJoinedLobby(Host)), "swap join");
            Require(Eventually(() => newHost.Settlements.PeerConfirmed(Guest) && newGuest.Settlements.PeerConfirmed(Host)), "swap handshake");
            var mission = Start(newHost);
            End(newHost, D5EndBody(3, mission, (Host, Gun), (Guest, Gun)));
            Require(Eventually(() => Balance(newGuest) == (1000, 4616, 16) && QueueCount(newHost) == 0), "role swap delivery");
            Require(Balance(newHost) == (1000, 4616, 16), "role swap host balance");
            Console.WriteLine("PASS late join and role change: guest joined mid-mission paid once; swapped roles bound and paid 500/2308/8, queue=0");
        }
    }

    // ---------- Several guests, independent ACKs, disconnect/rejoin, isolation, incomplete/defeat/solo ----------

    static void TestMultipleGuests(string root)
    {
        Directory.CreateDirectory(root);
        var pair = new Pair(ReplayProfile(root, "multi-host"), ReplayProfile(root, "multi-g1"));
        using var g2 = pair.Make(SecondGuest, ReplayProfile(root, "multi-g2"));
        using var g3 = pair.Make(ThirdGuest, ReplayProfile(root, "multi-g3"));
        try
        {
            pair.Join();
            pair.AddGuest(g2, SecondGuest);
            pair.AddGuest(g3, ThirdGuest);
            var ids = new[] { Guest, SecondGuest, ThirdGuest };
            Require(ids.All(id => pair.Host.Settlements.PeerConfirmed(id)), "host peers not all confirmed");
            Require(pair.Guest.Settlements.PeerConfirmed(Host) && g2.Settlements.PeerConfirmed(Host) && g3.Settlements.PeerConfirmed(Host), "guest host confirmations");

            var joinTraffic = pair.Wires.Values.SelectMany(w => w.SnapshotSent()).ToList();
            var profileFrames = joinTraffic.Where(x => x.Frame.Type is MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType).ToList();
            Console.WriteLine($"traffic estimate: 3 guests join: profile hello/ack frames={profileFrames.Count} bytes={profileFrames.Sum(x => x.Bytes.Length)} (~{profileFrames.Sum(x => x.Bytes.Length) / 3} B/guest); total join frames={joinTraffic.Count} bytes={joinTraffic.Sum(x => x.Bytes.Length)}");

            // D5 fixture3 with host + 3 guests; independent recipient binding and ACK.
            var m1 = Start(pair.Host);
            Require(Payout(End(pair.Host, D5EndBody(3, m1, (Host, Gun), (Guest, Gun), (SecondGuest, Gun), (ThirdGuest, Gun)))) == (500, 2308, 8), "multi host payout");
            Require(Eventually(() => Balance(pair.Guest) == (500, 2308, 8) && Balance(g2) == (500, 2308, 8) && Balance(g3) == (500, 2308, 8) && QueueCount(pair.Host) == 0),
                "three guests D5 settlement");
            Require(Weapon(pair.Guest, Gun) == Weapon(g2, Gun) && Weapon(g2, Gun) == Weapon(g3, Gun), "three guests weapon mismatch");
            Console.WriteLine($"PASS three guests D5: each 500/2308/8 once, queue=0, weapon {Weapon(pair.Guest, Gun)}");

            // G2 ACK held -> only G2 remains pending; G2 leaves/rejoins, other queues unaffected; return clears with duplicate 0.
            pair.Wires[SecondGuest].Hold = (_, frame) => frame.Type == MissionRewardShare.AckType;
            var m2 = Start(pair.Host);
            Require(Payout(End(pair.Host, D5EndBody(3, m2, (Host, Gun), (Guest, Gun), (SecondGuest, Gun), (ThirdGuest, Gun)))) == (500, 2308, 8), "multi2 host payout");
            Require(Eventually(() => Balance(pair.Guest) == (1000, 4616, 16) && Balance(g2) == (1000, 4616, 16) && Balance(g3) == (1000, 4616, 16) && QueueCount(pair.Host) == 1),
                "only G2 ack missing");
            Require(OutboxEntry(pair.Host, SecondGuest, m2)["RecipientProfileId"]?.ToString() == g2.Store.ProfileId, "G2 pending binding wrong");
            pair.LeaveGuest(g2, SecondGuest);
            pair.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
            Thread.Sleep(150);
            Require(QueueCount(pair.Host) == 1, "G2 left queue changed");
            Require(pair.JoinGuest(g2, SecondGuest, "g2-rejoin"), "G2 rejoin");
            Require(Eventually(() => pair.Host.Settlements.PeerConfirmed(SecondGuest) && g2.Settlements.PeerConfirmed(Host)), "G2 rejoin handshake");
            pair.Wires[SecondGuest].Hold = null;
            pair.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(40));
            Require(Eventually(() => QueueCount(pair.Host) == 0), "G2 bound retry ACK");
            Require(Balance(g2) == (1000, 4616, 16) && Balance(pair.Guest) == (1000, 4616, 16) && Balance(g3) == (1000, 4616, 16), "G2 retry duplicate changed balances");
            Console.WriteLine("PASS one guest ACK held/left/rejoined: only G2 pending, G2 duplicate 0 + bound ACK, others untouched");

            // Incomplete report: success with no badges/objectives; each guest gets the same standard amount as host once.
            var beforeHost = Balance(pair.Host);
            var beforeGuests = new[] { Balance(pair.Guest), Balance(g2), Balance(g3) };
            var m3 = Start(pair.Host);
            var body = JsonSerializer.SerializeToNode(new
            {
                missionId = m3, difficultyType = 5, missionSuccess = true,
                participants = new[] { Host, Guest, SecondGuest, ThirdGuest }.Select(a => new { platformAccountId = a.ToString(CultureInfo.InvariantCulture) }).ToArray()
            })!.AsObject();
            var reply = Payout(End(pair.Host, body));
            Require(Eventually(() => Balance(pair.Guest) == Add(beforeGuests[0], reply) && Balance(g2) == Add(beforeGuests[1], reply) &&
                Balance(g3) == Add(beforeGuests[2], reply) && Balance(pair.Host) == Add(beforeHost, reply) && QueueCount(pair.Host) == 0),
                "incomplete report binding/payout mismatch");
            Console.WriteLine($"PASS incomplete report (success, no badges/objectives): host and 3 guests each +{Format(reply)}, queue=0");

            // Defeat: 75 XP each, no victory medals/requisition, bound and acknowledged.
            var winGuests = new[] { Balance(pair.Guest), Balance(g2), Balance(g3) };
            var m4 = Start(pair.Host);
            RewardDeliveryTests.End(pair.Host, m4, false, Host, Guest, SecondGuest, ThirdGuest);
            Require(Eventually(() => {
                var a = Balance(pair.Guest); var b = Balance(g2); var c = Balance(g3);
                return a == (winGuests[0].XP + 75, winGuests[0].R, winGuests[0].Medals) &&
                       b == (winGuests[1].XP + 75, winGuests[1].R, winGuests[1].Medals) &&
                       c == (winGuests[2].XP + 75, winGuests[2].R, winGuests[2].Medals) && QueueCount(pair.Host) == 0;
            }), "defeat bound payouts");
            Console.WriteLine("PASS defeat: 3 guests +75 XP each, no medals/requisition, queue=0");

            // Recipient isolation: mission with only G1 does not touch G2/G3.
            var isoG1Before = Balance(pair.Guest); var g2Before = Balance(g2); var g3Before = Balance(g3);
            var m5 = Start(pair.Host);
            End(pair.Host, D5EndBody(3, m5, (Host, Gun), (Guest, Gun)));
            Require(Eventually(() => Balance(pair.Guest) == Add(isoG1Before, (500, 2308, 8)) && QueueCount(pair.Host) == 0), "isolation G1 payout");
            Require(Balance(g2) == g2Before && Balance(g3) == g3Before, "G1-only mission changed G2/G3");
            Console.WriteLine("PASS recipient isolation: G1-only mission paid host/G1 only; G2/G3 unchanged");

            // Mixed version: legacy frame to G1 is refused without crash or payout.
            var g1Before = Balance(pair.Guest);
            pair.Guest.Settlements.FromPeer(Host, new Frame(MissionRewardShare.LegacyFrameType)
                .Add(Host.ToString(CultureInfo.InvariantCulture)).Add(Guest.ToString(CultureInfo.InvariantCulture)).Add(Guid.NewGuid().ToString("D"))
                .Add(5).Add(1).Add(1).Add(4).Add(0).Add(0));
            Thread.Sleep(100);
            Require(Balance(pair.Guest) == g1Before && pair.Log.Any(line => line.Contains("legacy message without recipient binding", StringComparison.Ordinal)),
                "legacy mixed-version frame changed balance");
            Console.WriteLine("PASS mixed-version legacy frame ignored: no payout, no crash");
        }
        finally { pair.Dispose(); }

        // Ordinary solo with D5 fixture3: unchanged standard 500/2308/8, no outbox.
        var soloDir = ReplayProfile(root, "solo");
        using (var solo = ProfileStore.Open(soloDir, "starter"))
        {
            var service = new MissionService(solo);
            var reply = Payout(service.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(D5EndBody(3, Guid.NewGuid().ToString("D"), (Host, Gun)))).Reply);
            Require(reply == (500, 2308, 8), "solo standard payout");
            Require(solo.Current()["progression"]!["coopRewardOutboxV1"] == null && Held(solo, MissionService.RequisitionMixId) == 2308, "solo outbox/balance");
        }
        Console.WriteLine("PASS ordinary solo: D5 fixture3 500/2308/8, no outbox");
    }

    static (long XP, long R, long Medals) Add((long XP, long R, long Medals) a, (long XP, long R, long Medals) b) =>
        (a.XP + b.XP, a.R + b.R, a.Medals + b.Medals);

    // ---------- Restart, day 29/31, 60-day receipt + 64, write failures, process crash ----------

    static void TestRetentionAndRecovery(string root)
    {
        Directory.CreateDirectory(root);
        var hostDir = ReplayProfile(root, "retention-host");
        var guestDir = ReplayProfile(root, "retention-guest");
        string m29, m31, guestId, until29;
        var now = DateTime.UtcNow;
        var pair = new Pair(hostDir, guestDir);
        try
        {
            pair.Join();
            guestId = pair.Guest.Store.ProfileId;
            pair.Guest.Drop = IsRewardFrame;
            m29 = Start(pair.Host);
            End(pair.Host, EndBody(m29, Host, Guest));
            Require(Eventually(() => QueueCount(pair.Host) == 1) && XP(pair.Guest) == 0, "retention pending before restart");
            var entry = OutboxEntry(pair.Host, Guest, m29);
            until29 = entry["Until"]!.ToString();
            Require(entry["RecipientProfileId"]?.ToString() == guestId, "retention binding before restart");
        }
        finally { pair.Dispose(); }

        var reopened = new Pair(hostDir, guestDir);
        try
        {
            reopened.Join();
            Require(QueueCount(reopened.Host) == 1 && OutboxEntry(reopened.Host, Guest, m29)["RecipientProfileId"]?.ToString() == guestId &&
                OutboxEntry(reopened.Host, Guest, m29)["Until"]!.ToString() == until29, "binding/until changed after host+guest restart");
            reopened.Host.Settlements.Retry(now.AddDays(29));
            Require(Eventually(() => XP(reopened.Guest) == 175 && QueueCount(reopened.Host) == 0), "day29 payout after restart");
            reopened.Guest.Drop = IsRewardFrame;
            m31 = Start(reopened.Host);
            End(reopened.Host, EndBody(m31, Host, Guest));
            Require(Eventually(() => QueueCount(reopened.Host) == 1), "day31 pending");
            var until31 = OutboxEntry(reopened.Host, Guest, m31)["Until"]!.ToString();
            reopened.Host.Settlements.Retry(now.AddDays(29).AddHours(1));
            Thread.Sleep(100);
            Require(QueueCount(reopened.Host) == 1 && OutboxEntry(reopened.Host, Guest, m31)["Until"]!.ToString() == until31, "retry extended Until");
            reopened.Host.Settlements.Retry(now.AddDays(31));
            Require(Eventually(() => QueueCount(reopened.Host) == 0), "day31 expiry");
            Require(XP(reopened.Guest) == 175, "day31 expired delivery paid");
            Console.WriteLine("PASS restart/day29/day31: bound entry survived both restarts, day29 paid 175 once, retry did not extend Until, day31 expired unpaid");
        }
        finally { reopened.Dispose(); }

        // 60-day receipt + 64 paidMissions limit on the guest profile after the real payout.
        using (var guest = ProfileStore.Open(guestDir))
        {
            var receipts = guest.Current()["progression"]!["coopRewardReceiptsV1"] as JsonObject;
            Require(receipts != null && receipts[m29] != null && receipts[$"{m29}/{Guest:X}"] != null, "guest receipt map");
            var expiry = receipts![m29]!.GetValue<long>();
            Require(expiry > DateTime.UtcNow.AddDays(59).Ticks && expiry <= DateTime.UtcNow.AddDays(60).Ticks, "60-day receipt window");
            Require(receipts[$"{m29}/{Guest:X}"]!.GetValue<long>() == expiry, "guest receipt account key");
            for (var i = 0; i < ProfileStore.PaidMissionsKept; i++)
                Require(guest.ApplyMissionRewards(0, new Dictionary<uint, long>(), Guid.NewGuid().ToString("D")), "paidMissions rollover");
            Require(guest.Current()["progression"]!["paidMissions"]!.AsArray().Count == ProfileStore.PaidMissionsKept, "paidMissions limit 64");
            Require(!guest.ApplyMissionRewards(0, new Dictionary<uint, long>(), m29), "60d receipt failed to block after 64 rollover");
            guest.TryChange((progression, _) =>
            {
                if (progression["coopRewardReceiptsV1"] is not JsonObject seen || seen[m29] == null) return false;
                seen[m29] = DateTime.UtcNow.AddSeconds(-1).Ticks;
                seen[$"{m29}/{Guest:X}"] = DateTime.UtcNow.AddSeconds(-1).Ticks;
                return true;
            });
            Require(guest.ApplyMissionRewards(0, new Dictionary<uint, long>(), m29), "expired receipt + evicted mission should pay duplicate");
        }
        Console.WriteLine("PASS receipts/64: 60-day receipt blocks duplicate after 64 paidMissions; expired receipt + evicted mission pays (the 30/60/64 retention limits)");

        // Write failure before host commit and guest commit; retry after guest save recovers.
        {
            var p = new Pair(ReplayProfile(root, "writefail-host"), ReplayProfile(root, "writefail-guest"));
            try
            {
                p.Join();
                var hostBefore = Balance(p.Host); var guestBefore = Balance(p.Guest);
                var blocker = p.Host.Store.FilePath! + ".tmp";
                Directory.CreateDirectory(blocker);
                var failed = false;
                try { End(p.Host, EndBody(Start(p.Host), Host, Guest)); }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException) { failed = true; }
                finally { Directory.Delete(blocker); }
                Require(failed && Balance(p.Host) == hostBefore && QueueCount(p.Host) == 0 && Balance(p.Guest) == guestBefore,
                    "host write failure must not commit payout/outbox/delivery");

                var guestBlocker = p.Guest.Store.FilePath! + ".tmp";
                Directory.CreateDirectory(guestBlocker);
                try
                {
                    var m = Start(p.Host);
                    End(p.Host, EndBody(m, Host, Guest));
                    Require(Eventually(() => QueueCount(p.Host) == 1 && XP(p.Guest) == guestBefore.XP), "guest write failure queue kept");
                    Require(Balance(p.Host).XP == hostBefore.XP + 175, "host payout after failed guest save");
                }
                finally { Directory.Delete(guestBlocker); }
                p.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => QueueCount(p.Host) == 0 && XP(p.Guest) == guestBefore.XP + 175), "guest write failure retry recovery");
                Console.WriteLine("PASS write failures: host pre-commit failure leaves no payout/outbox; guest write failure leaves queue, retry pays once");
            }
            finally { p.Dispose(); }
        }

        // Existing process-exit crash probes (before result and before ACK) over the bound protocol.
        RewardCrashTests.Run((ok, why) => Require(ok, why));
        Console.WriteLine("PASS process-crash before result/ACK + durable rejoin (RewardCrashTests)");
    }


    // ---------- Late hello from a previous connection ----------

    static void TestLateHello(string root)
    {
        Directory.CreateDirectory(root);
        var profiles = Path.Combine(root, "profiles"); Directory.CreateDirectory(profiles);

        // Helper: run a fresh host + P1 (first hello held) -> P1 leaves -> P2 joins (same account).
        // Returns the live host/P2 and the held P1 hello; caller owns disposal.
        (Machine Host, Wire HostWire, Machine P2, Wire P2Wire, Func<ulong, Frame, bool>? P2Hold,
            (ulong Peer, byte[] Bytes, Frame Frame) P1Hello, string P1Id, string P2Id, ConcurrentQueue<string> Log,
            InMemoryNetwork Network, string Connection, string LobbyId, List<IDisposable> Owned)
            Setup(string tag, bool holdP2ProfileFrames)
        {
            var hostDir = ReplayProfile(root, tag + "-host");
            var p1Dir = ReplayProfile(profiles, tag + "-P1");
            var p2Dir = ReplayProfile(profiles, tag + "-P2");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            Wire hostWire = null!, p1Wire = null!, p2Wire = null!;
            var host = new Machine(network, Host, log, hostDir, wrap: inner => hostWire = new Wire(inner));
            var owned = new List<IDisposable> { host };
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), tag + " create");
            var connection = created!.Text(4); var lobbyId = created.Text(3);
            var p1 = new Machine(network, Guest, log, p1Dir, wrap: inner => p1Wire = new Wire(inner));
            var p1Held = 0;
            p1Wire.Hold = (_, frame) => frame.Type == MissionRewardShare.ProfileHelloType && Interlocked.Increment(ref p1Held) == 1;
            string p1Id;
            (ulong Peer, byte[] Bytes, Frame Frame) p1Hello;
            try
            {
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), tag + " P1 join");
                Require(Eventually(() => p1Wire.SnapshotHeld().Any(x => x.Frame.Type == MissionRewardShare.ProfileHelloType)), tag + " P1 hello not held");
                p1Hello = p1Wire.SnapshotHeld().First(x => x.Frame.Type == MissionRewardShare.ProfileHelloType);
                p1Id = p1.Store.ProfileId;
                p1.Lobby.FromLocal(new Frame("lobby.leave").Add("leave").Add(lobbyId).Add(LobbyService.EntityId(Guest)));
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), tag + " P1 leave");
            }
            finally { p1.Dispose(); }
            var p2 = new Machine(network, Guest, log, p2Dir, wrap: inner => p2Wire = new Wire(inner));
            owned.Add(p2);
            Func<ulong, Frame, bool>? p2Hold = null;
            if (holdP2ProfileFrames)
            {
                p2Hold = (_, frame) => frame.Type is MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType;
                p2Wire.Hold = p2Hold;
            }
            p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection));
            Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), tag + " P2 join");
            var p2Id = p2.Store.ProfileId;
            Require(p2Id != p1Id, tag + " P1/P2 ids must differ");
            return (host, hostWire, p2, p2Wire, p2Hold, p1Hello, p1Id, p2Id, log, network, connection, lobbyId, owned);
        }

        void DeliverStale((Machine Host, Wire HostWire, Machine P2, Wire P2Wire, Func<ulong, Frame, bool>? P2Hold,
            (ulong Peer, byte[] Bytes, Frame Frame) P1Hello, string P1Id, string P2Id, ConcurrentQueue<string> Log,
            InMemoryNetwork Network, string Connection, string LobbyId, List<IDisposable> Owned) fixture)
        {
            fixture.Host.Settlements.FromPeer(Guest, fixture.P1Hello.Frame);
            Thread.Sleep(150);
        }

        static string RecipientLabel(Machine host, string mission, ulong guest, string p1Id)
        {
            var q = Queue(host);
            var entry = q?[$"{Host:X}/{guest:X}/{mission}"] as JsonObject;
            var r = entry?["RecipientProfileId"]?.ToString();
            return r == null ? "none" : (r == p1Id ? "P1" : "other/P2");
        }

        // 1. Stale P1 hello after P2's fresh ACK, before a new Start; then a new mission must bind P2.
        {
            var f = Setup("late-after-ack", false);
            try
            {
                Require(Eventually(() => f.Host.Settlements.PeerConfirmed(Guest) && f.P2.Settlements.PeerConfirmed(Host)), "late-after-ack P2 handshake");
                DeliverStale(f);
                var hc = f.Host.Settlements.PeerConfirmed(Guest);
                var pc = f.P2.Settlements.PeerConfirmed(Host);
                var m = Start(f.Host);
                End(f.Host, EndBody(m, Host, Guest));
                var paid = Eventually(() => XP(f.P2) > 0 && QueueCount(f.Host) == 0);
                var q = QueueCount(f.Host); var p2xp = XP(f.P2);
                Console.WriteLine($"after-ack observed: hostConfirmed={hc} p2Confirmed={pc} p2XP={p2xp} queue={q} recipient={RecipientLabel(f.Host, m, Guest, f.P1Id)}");
                Require(hc && pc, "late P1 hello after P2 ACK disturbed current confirmation");
                Require(p2xp > 0 && q == 0, $"late P1 hello after P2 ACK: P2 not paid; recipient={RecipientLabel(f.Host, m, Guest, f.P1Id)} queue={q}");
                Console.WriteLine("PASS stale P1 hello after P2 ACK ignored; new mission bound P2 and paid once");
            }
            finally { foreach (var x in f.Owned) x.Dispose(); }
        }

        // 2. Stale P1 hello delivered before P2's fresh ACK, then Start, then fresh ACK before End: P2 must bind and be paid.
        {
            var f = Setup("late-before-ack", true);
            try
            {
                Thread.Sleep(200);
                Require(!f.Host.Settlements.PeerConfirmed(Guest) && !f.P2.Settlements.PeerConfirmed(Host), "late-before-ack P2 unexpectedly confirmed before hold released");
                DeliverStale(f);
                var m = Start(f.Host);
                // Release P2's held hello/ack; new frames pass live.
                f.P2Wire.Hold = null;
                foreach (var item in f.P2Wire.SnapshotHeld())
                    if (item.Frame.Type is MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType)
                        f.P2Wire.Release(item);
                Require(Eventually(() => f.Host.Settlements.PeerConfirmed(Guest) && f.P2.Settlements.PeerConfirmed(Host)), "late-before-ack fresh P2 handshake after release");
                End(f.Host, EndBody(m, Host, Guest));
                Require(Eventually(() => XP(f.P2) > 0 && QueueCount(f.Host) == 0), "late-before-ack P2 paid after fresh ACK");
                Console.WriteLine("PASS stale P1 hello before P2 ACK: frozen roster not poisoned; fresh P2 ACK bound and paid P2 once");
            }
            finally { foreach (var x in f.Owned) x.Dispose(); }
        }

        // 3. Stale P1 hello before P2's fresh ACK and End before ACK: must fail closed (unbound), not bind P1.
        {
            var f = Setup("late-before-ack-end", true);
            try
            {
                Thread.Sleep(200);
                DeliverStale(f);
                var m = Start(f.Host);
                End(f.Host, EndBody(m, Host, Guest));
                Require(Eventually(() => QueueCount(f.Host) == 1), "late-before-ack-end queued");
                var rec = RecipientLabel(f.Host, m, Guest, f.P1Id);
                Console.WriteLine($"before-ack-before-End observed: queue=1 recipient={rec} p2XP={XP(f.P2)}");
                Require(rec == "none", "stale P1 hello before fresh ACK bound P1 when no current confirmation existed");
                Require(XP(f.P2) == 0, "unconfirmed delivery credited P2");
                Console.WriteLine("PASS stale P1 hello before P2 ACK and End before ACK: unbound fail-closed, P1/P2 not credited");
            }
            finally { foreach (var x in f.Owned) x.Dispose(); }
        }

        // 4. Stale P1 hello after Start of M1: M1 stays P2 (roster frozen), M2 must also bind P2.
        {
            var f = Setup("late-after-start", false);
            try
            {
                Require(Eventually(() => f.Host.Settlements.PeerConfirmed(Guest) && f.P2.Settlements.PeerConfirmed(Host)), "late-after-start P2 handshake");
                var m1 = Start(f.Host); // roster freezes P2
                DeliverStale(f);
                End(f.Host, EndBody(m1, Host, Guest));
                Require(Eventually(() => XP(f.P2) > 0 && QueueCount(f.Host) == 0), "late-after-start M1 P2 paid");
                var p2AfterM1 = XP(f.P2);
                var m2 = Start(f.Host);
                End(f.Host, EndBody(m2, Host, Guest));
                var paid2 = Eventually(() => XP(f.P2) > p2AfterM1 && QueueCount(f.Host) == 0);
                var rec2 = RecipientLabel(f.Host, m2, Guest, f.P1Id);
                Console.WriteLine($"after-start observed: M1P2={p2AfterM1} M2P2={XP(f.P2)} queue={QueueCount(f.Host)} recipientM2={rec2}");
                Require(paid2 && XP(f.P2) > p2AfterM1 && QueueCount(f.Host) == 0, $"late P1 hello after Start poisoned next mission; M2 recipient={rec2}");
                Console.WriteLine("PASS stale P1 hello after M1 Start: M1 stayed P2; M2 still bound P2 and paid once");
            }
            finally { foreach (var x in f.Owned) x.Dispose(); }
        }

        // 5. Reverse direction: stale old host hello (different host profile id) delivered to confirmed P2 must not clear P2's confirmation or bind old host profile.
        {
            var f = Setup("late-reverse", false);
            try
            {
                Require(Eventually(() => f.Host.Settlements.PeerConfirmed(Guest) && f.P2.Settlements.PeerConfirmed(Host)), "late-reverse P2 handshake");
                var oldHostId = Guid.NewGuid().ToString("N");
                f.P2.Settlements.FromPeer(Host, new Frame(MissionRewardShare.ProfileHelloType).Add(1).Add(oldHostId).Add(Guid.NewGuid().ToString("N")));
                Thread.Sleep(150);
                var pc = f.P2.Settlements.PeerConfirmed(Host);
                var m = Start(f.Host); End(f.Host, EndBody(m, Host, Guest));
                var paid = Eventually(() => XP(f.P2) > 0 && QueueCount(f.Host) == 0);
                Console.WriteLine($"reverse observed: p2ConfirmedHost={pc} p2XP={XP(f.P2)} queue={QueueCount(f.Host)}");
                Require(pc, "stale host hello cleared P2 confirmation");
                Require(paid, "reverse stale host hello blocked P2 payout");
                Console.WriteLine("PASS reverse stale host hello ignored; P2 confirmation and delivery stayed current");
            }
            finally { foreach (var x in f.Owned) x.Dispose(); }
        }

        // 6. Queued recipient immutable: P2 delivery queued; stale P1 hello then retry must keep P2 binding and pay P2 once.
        {
            var f = Setup("late-queued", false);
            try
            {
                Require(Eventually(() => f.Host.Settlements.PeerConfirmed(Guest) && f.P2.Settlements.PeerConfirmed(Host)), "late-queued P2 handshake");
                f.P2.Drop = IsRewardFrame;
                var m = Start(f.Host); End(f.Host, EndBody(m, Host, Guest));
                Require(Eventually(() => QueueCount(f.Host) == 1), "late-queued pending");
                var before = RecipientLabel(f.Host, m, Guest, f.P1Id);
                DeliverStale(f);
                var still = RecipientLabel(f.Host, m, Guest, f.P1Id);
                f.P2.Drop = null;
                f.Host.Settlements.Retry(DateTime.UtcNow.AddSeconds(20));
                Require(Eventually(() => XP(f.P2) > 0 && QueueCount(f.Host) == 0), "late-queued P2 paid after retry");
                Require(before == "other/P2" && still == "other/P2", $"queued recipient changed before={before} after={still}");
                Console.WriteLine("PASS queued P2 recipient stayed immutable across stale P1 hello and retry; paid once");
            }
            finally { foreach (var x in f.Owned) x.Dispose(); }
        }
    }


    // ---------- Missing roster fallback and legitimate no-guest-Start flows ----------

    static void TestRosterNoFallback(string root)
    {
        Directory.CreateDirectory(root);
        var profiles = Path.Combine(root, "profiles"); Directory.CreateDirectory(profiles);

        static string Recipient(Machine host, string mission, string p1Id, string p2Id)
        {
            var q = Queue(host);
            var key = $"{Host:X}/{Guest:X}/{mission}";
            var entry = q?[key] as JsonObject;
            var r = entry?["RecipientProfileId"]?.ToString();
            return r == null ? (entry == null ? "no-entry" : "none") : (r == p1Id ? "P1" : (r == p2Id ? "P2" : "other"));
        }

        // A. End with another missionId: no roster for m2; must fail closed, not fall back to current P2.
        {
            var hostDir = ReplayProfile(root, "diff-host");
            var p1Dir = ReplayProfile(profiles, "diff-P1"); var p2Dir = ReplayProfile(profiles, "diff-P2");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            using var host = new Machine(network, Host, log, hostDir);
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), "diff create");
            var connection = created!.Text(4); var lobbyId = created.Text(3);
            string p1Id, p2Id;
            var p1 = new Machine(network, Guest, log, p1Dir);
            try
            {
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), "diff P1 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1.Settlements.PeerConfirmed(Host)), "diff P1 handshake");
                p1Id = p1.Store.ProfileId;
                var m1 = Start(host);
                Require(m1.Length == 36, "diff start m1");
                Leave(p1, lobbyId, Guest);
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), "diff P1 leave");
            }
            finally { p1.Dispose(); }
            var p2 = new Machine(network, Guest, log, p2Dir);
            try
            {
                p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "diff P2 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "diff P2 handshake");
                p2Id = p2.Store.ProfileId;
                var m2 = Guid.NewGuid().ToString("D");
                End(host, EndBody(m2, Host, Guest));
                Thread.Sleep(200);
                var rec = Recipient(host, m2, p1Id, p2Id);
                Console.WriteLine($"other-missionId observed: recipient={rec} p2XP={XP(p2)} queue={QueueCount(host)}");
                Require(XP(p2) == 0, "End with another missionId paid current P2 via fallback");
                Require(rec == "none", $"End with another missionId bound recipient={rec}");
                Console.WriteLine("PASS other missionId: no fallback; unbound queued, P2 not paid");
            }
            finally { p2.Dispose(); }
        }

        // B. Host restart loses roster before End: P1 played, P2 joins after restart; must fail closed, not pay P2.
        {
            var hostDir = ReplayProfile(root, "restart-host");
            var p1Dir = ReplayProfile(profiles, "restart-P1"); var p2Dir = ReplayProfile(profiles, "restart-P2");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            string connection; string m1; string p1Id;
            using (var host = new Machine(network, Host, log, hostDir))
            {
                host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
                Require(host.Inbox.TryTake(out var created, 5000), "restart create");
                connection = created!.Text(4);
                using var p1 = new Machine(network, Guest, log, p1Dir);
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), "restart P1 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1.Settlements.PeerConfirmed(Host)), "restart P1 handshake");
                p1Id = p1.Store.ProfileId;
                m1 = Start(host);
                Leave(p1, created.Text(3), Guest);
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), "restart P1 leave");
            }
            using var host2 = new Machine(network, Host, log, hostDir);
            host2.Lobby.FromLocal(MultiplayerTests.Create("create2", Host));
            Require(host2.Inbox.TryTake(out var created2, 5000), "restart create2");
            var connection2 = created2!.Text(4);
            using var p2 = new Machine(network, Guest, log, p2Dir);
            p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection2));
            Require(Eventually(() => host2.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "restart P2 join");
            Require(Eventually(() => host2.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "restart P2 handshake");
            var p2Id = p2.Store.ProfileId;
            End(host2, EndBody(m1, Host, Guest));
            Thread.Sleep(200);
            var rec = Recipient(host2, m1, p1Id, p2Id);
            Console.WriteLine($"restart observed: recipient={rec} p2XP={XP(p2)} queue={QueueCount(host2)}");
            Require(XP(p2) == 0, "host restart roster loss paid P2 via fallback");
            Require(rec == "none", $"host restart roster loss bound recipient={rec}");
            Console.WriteLine("PASS host restart/roster loss: no fallback to post-restart P2; unbound, P2 not paid");
        }

        // C. P1 frozen at Start; P1 leaves, P2 rejoins: End must still bind P1, not P2.
        {
            var hostDir = ReplayProfile(root, "freeze-host");
            var p1Dir = ReplayProfile(profiles, "freeze-P1"); var p2Dir = ReplayProfile(profiles, "freeze-P2");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            using var host = new Machine(network, Host, log, hostDir);
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), "freeze create");
            var connection = created!.Text(4); var lobbyId = created.Text(3);
            string p1Id, m;
            using (var p1 = new Machine(network, Guest, log, p1Dir))
            {
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), "freeze P1 join");
                Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p1.Settlements.PeerConfirmed(Host)), "freeze P1 handshake");
                p1Id = p1.Store.ProfileId;
                m = Start(host);
                Leave(p1, lobbyId, Guest);
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), "freeze P1 leave");
            }
            using var p2 = new Machine(network, Guest, log, p2Dir);
            p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection));
            Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "freeze P2 join");
            Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "freeze P2 handshake");
            var p2Id = p2.Store.ProfileId;
            End(host, EndBody(m, Host, Guest));
            Require(Eventually(() => QueueCount(host) == 1), "freeze queued");
            var rec = Recipient(host, m, p1Id, p2Id);
            Require(rec == "P1" && XP(p2) == 0, $"frozen P1 roster changed to {rec}, p2XP={XP(p2)}");
            Console.WriteLine("PASS frozen P1 roster kept across P1->P2 rejoin; P2 not paid");
        }

        // D. Legitimate play: guest never Start/Activity, host Start creates roster; P2 bound and paid.
        {
            var hostDir = ReplayProfile(root, "normal-host");
            var p2Dir = ReplayProfile(profiles, "normal-P2");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            using var host = new Machine(network, Host, log, hostDir);
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), "normal create");
            using var p2 = new Machine(network, Guest, log, p2Dir);
            p2.Lobby.FromLocal(MultiplayerTests.Join("j", Guest, created!.Text(4)));
            Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "normal join");
            Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "normal handshake");
            var p2Id = p2.Store.ProfileId;
            var m = Start(host); // guest never Start/Activity
            End(host, EndBody(m, Host, Guest));
            Require(Eventually(() => XP(p2) > 0 && QueueCount(host) == 0), "normal P2 not paid");
            Require(Recipient(host, m, "not-p1", p2Id) == "no-entry", "normal delivery still queued after ACK");
            Console.WriteLine("PASS legitimate host Start, guest no Start/Activity: P2 bound and paid once");
        }

        // E. No confirmation at Start (profile frames dropped), P1 leaves, P2 rejoins: roster must stay unbound.
        {
            var hostDir = ReplayProfile(root, "nohello-host");
            var p1Dir = ReplayProfile(profiles, "nohello-P1"); var p2Dir = ReplayProfile(profiles, "nohello-P2");
            var network = new InMemoryNetwork(); var log = new ConcurrentQueue<string>();
            using var host = new Machine(network, Host, log, hostDir);
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var created, 5000), "nohello create");
            var connection = created!.Text(4); var lobbyId = created.Text(3);
            string p1Id, m;
            host.Drop = frame => frame.Type is MissionRewardShare.ProfileHelloType or MissionRewardShare.ProfileAckType;
            using (var p1 = new Machine(network, Guest, log, p1Dir))
            {
                p1.Lobby.FromLocal(MultiplayerTests.Join("j1", Guest, connection));
                Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p1.Lobby.HostsJoinedLobby(Host)), "nohello P1 join");
                Thread.Sleep(200);
                Require(!host.Settlements.PeerConfirmed(Guest), "nohello unexpectedly confirmed");
                p1Id = p1.Store.ProfileId;
                m = Start(host);
                Leave(p1, lobbyId, Guest);
                Require(Eventually(() => !host.Lobby.InHostedLobby(Guest) && !p1.Lobby.HostsJoinedLobby(Host)), "nohello P1 leave");
            }
            host.Drop = null;
            using var p2 = new Machine(network, Guest, log, p2Dir);
            p2.Lobby.FromLocal(MultiplayerTests.Join("j2", Guest, connection));
            Require(Eventually(() => host.Lobby.InHostedLobby(Guest) && p2.Lobby.HostsJoinedLobby(Host)), "nohello P2 join");
            Require(Eventually(() => host.Settlements.PeerConfirmed(Guest) && p2.Settlements.PeerConfirmed(Host)), "nohello P2 handshake");
            var p2Id = p2.Store.ProfileId;
            End(host, EndBody(m, Host, Guest));
            Require(Eventually(() => QueueCount(host) == 1), "nohello queued");
            var rec = Recipient(host, m, p1Id, p2Id);
            Require(rec == "none" && XP(p2) == 0, $"unbound roster got rebound to {rec}, p2XP={XP(p2)}");
            Console.WriteLine("PASS missing hello at Start: roster stayed unbound after P1->P2 rejoin; P2 not paid");
        }
    }

    static string Format((long XP, long R, long Medals) v) => $"{v.XP}/{v.R}/{v.Medals}";

    internal static int Run(string mode, string root)
    {
        try
        {
            Directory.CreateDirectory(root);
            var write = false;
            if (mode is "--profile-binding" or "--binding-profile") { TestProfileIdentity(Path.Combine(root, "id")); write = true; }
            if (mode is "--profile-binding" or "--binding-lobby") { TestLobbyExchange(Path.Combine(root, "lobby")); write = true; }
            if (mode is "--profile-binding" or "--binding-mission") { TestMissionBinding(Path.Combine(root, "mission")); write = true; }
            if (mode is "--profile-binding" or "--binding-loss") { TestLosses(Path.Combine(root, "losses")); write = true; }
            if (mode is "--profile-binding" or "--binding-two") { TestTwoBackends(Path.Combine(root, "two")); write = true; }
            if (mode is "--profile-binding" or "--binding-guests") { TestMultipleGuests(Path.Combine(root, "guests")); write = true; }
            if (mode is "--profile-binding" or "--binding-retention") { TestRetentionAndRecovery(Path.Combine(root, "retention")); write = true; }
            if (mode is "--profile-binding" or "--binding-late-hello") { TestLateHello(Path.Combine(root, "late-hello")); write = true; }
            if (mode is "--profile-binding" or "--binding-roster") { TestRosterNoFallback(Path.Combine(root, "roster")); write = true; }
            if (write)
            {
                Console.WriteLine("PASS profile binding mode " + mode);
                return 0;
            }
            throw new ArgumentException("unknown profile binding mode " + mode);
        }
        catch (Exception error)
        {
            Console.Error.WriteLine("FAIL " + mode + ": " + error);
            return 1;
        }
    }
}
