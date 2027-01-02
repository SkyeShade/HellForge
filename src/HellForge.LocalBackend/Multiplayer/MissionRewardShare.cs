using System.Collections.Concurrent;
using System.Globalization;

namespace HellForge.LocalBackend.Multiplayer;

// Paid by lobby, not by Steam friendship: whoever may play in the lobby (Play with strangers, StrangerGate) is paid, and a
// joiner takes results from the host of the lobby it joined only.
public sealed class MissionRewardShare
{
    // v3/v4/hmo2 carry the recipient profile ID; old v1/hmo1/v2 frames are refused without it.
    public const string FrameType = "mission.settled.v3";
    public const string EconomyType = "mission.settled.hmo2";
    public const string WeaponFrameType = "mission.settled.v4";
    public const string AckType = "mission.received.v2";
    public const string LegacyFrameType = "mission.settled.v1";
    public const string LegacyEconomyType = "mission.settled.hmo1";
    public const string LegacyWeaponFrameType = "mission.settled.v2";
    public const string LegacyAckType = "mission.received.v1";
    public const string ProfileHelloType = "coop.profile.v1";
    public const string ProfileAckType = "coop.profile.ack.v1";
    // Backs the profile up and spaces out what hosts who are not Steam friends pay; null takes every result.
    public CoopRewardGuard? Guard { get; set; }
    static readonly TimeSpan HelloRetryInterval = TimeSpan.FromSeconds(5);
    long nextRetry;
    readonly IPeerTransport transport;
    readonly LobbyService lobby;
    readonly MissionRewardRelay relay;
    readonly Action<string> log;

    public MissionRewardShare(IPeerTransport transport, LobbyService lobby, MissionRewardRelay relay, Action<string> log)
    {
        (this.transport, this.lobby, this.relay, this.log) = (transport, lobby, relay, log);
        relay.Log = log;
        relay.Eligible = Eligible;
        relay.IsFriend = transport.IsFriend;
        relay.Paid = Send;
        relay.RecipientProfile = RecipientProfileFor;
        relay.Started = OnMissionStarted;
        lobby.HostedChanged += () => _ = Task.Run(() => OnLobbyChanged(false));
        lobby.LocalJoinFinished += (_, _, result) => { if (result == 0) _ = Task.Run(() => OnLobbyChanged(true)); };
        relay.Observed = (mission, host, guest) =>
            Volatile.Read(ref roster) is { } current && current.Mission == mission &&
            current.Guests.ContainsKey(guest) && CanHost(host, guest);
    }

    sealed record RosterMember(string? ProfileId, int Membership);
    sealed record Roster(string Mission)
    {
        internal readonly ConcurrentDictionary<ulong, RosterMember> Guests = new();
    }
    Roster? roster;
    sealed class PeerState
    {
        internal bool InLobby;
        internal int Membership;
        internal string? ProfileId;
        internal string? PeerNonce;
        internal string? HelloNonce;
        internal string? AckProfileId;
        internal bool OurHelloAcked;
        internal long NextHelloTicks;
    }
    readonly object profileGate = new();
    readonly Dictionary<ulong, PeerState> peers = new();
    readonly ConcurrentDictionary<string, byte> loggedUnbound = new();

    // A fresh ACK to our current HelloNonce is the authority for the peer's profile on this connection.
    static string? ConfirmedProfile(PeerState? state) =>
        state is { InLobby: true, OurHelloAcked: true } && CoopProfileIdentity.ValidId(state.AckProfileId) &&
        state.ProfileId == state.AckProfileId ? state.AckProfileId : null;

    // Only the active mission can remember a departed friend. Sending still requires a live lobby.
    void ObserveLocked(Roster? active, ulong[] hosted, ulong[] joined)
    {
        if (active == null || joined.Length != 0) return;
        foreach (var guest in hosted)
        {
            if (guest == transport.LocalId) continue;
            var state = peers.TryGetValue(guest, out var found) ? found : null;
            active.Guests.TryAdd(guest, new RosterMember(ConfirmedProfile(state), state?.Membership ?? 0));
        }
    }

    void FillPendingLocked(Roster? active)
    {
        if (active == null) return;
        foreach (var guest in active.Guests.Keys)
        {
            if (!active.Guests.TryGetValue(guest, out var member) || member.ProfileId != null) continue;
            if (peers.TryGetValue(guest, out var state) && state.Membership == member.Membership &&
                ConfirmedProfile(state) is { } profileId)
                active.Guests.TryUpdate(guest, member with { ProfileId = profileId }, member);
        }
    }

    void RefreshMembershipLocked(ulong[] current)
    {
        var set = current.ToHashSet();
        foreach (var (peer, state) in peers)
        {
            if (state.InLobby == set.Contains(peer)) continue;
            state.InLobby = !state.InLobby;
            state.Membership++;
            state.ProfileId = null;
            state.PeerNonce = null;
            state.HelloNonce = null;
            state.AckProfileId = null;
            state.OurHelloAcked = false;
            state.NextHelloTicks = 0;
        }
        foreach (var peer in current)
            if (!peers.ContainsKey(peer)) peers[peer] = new PeerState { InLobby = true, Membership = 1 };
    }

    bool IsCurrentLobbyPeer(ulong peer) =>
        peer != 0 && peer != transport.LocalId &&
        (lobby.InHostedLobby(peer) || lobby.HostsJoinedLobby(peer));

    ulong[] PeersNow() => [.. lobby.Peers().Where(peer => peer != transport.LocalId)];
    ulong[] HostedFriendsNow() => [.. lobby.HostedFriends().Where(peer => peer != transport.LocalId)];
    ulong[] JoinedHostsNow() => [.. lobby.JoinedHosts()];

    string? LocalProfileId()
    {
        try { return relay.Store?.Invoke(transport.LocalId)?.ProfileId; }
        catch (InvalidDataException) { return null; }
    }

    void PrepareHellosLocked(DateTime now, string? localProfileId, List<(ulong Peer, byte[] Bytes)> sends)
    {
        if (!CoopProfileIdentity.ValidId(localProfileId)) return;
        foreach (var (peer, state) in peers)
        {
            if (!state.InLobby || state.OurHelloAcked) continue;
            if (state.NextHelloTicks != 0 && now.Ticks < state.NextHelloTicks) continue;
            state.HelloNonce ??= Guid.NewGuid().ToString("N");
            sends.Add((peer, new Frame(ProfileHelloType).Add(1).Add(localProfileId!).Add(state.HelloNonce).Encode()));
            state.NextHelloTicks = now.Ticks + HelloRetryInterval.Ticks;
        }
    }

    void SendAll(List<(ulong Peer, byte[] Bytes)> sends)
    {
        foreach (var (peer, bytes) in sends) Deliver(peer, bytes);
    }

    void OnLobbyChanged(bool resetHello)
    {
        List<(ulong, byte[])> sends = [];
        lock (profileGate)
        {
            // Lobby state can change before this task acquires the gate; refresh and snapshot under the same lock.
            var current = PeersNow();
            var hosted = HostedFriendsNow();
            var joined = JoinedHostsNow();
            var localProfileId = LocalProfileId();
            var now = DateTime.UtcNow;
            RefreshMembershipLocked(current);
            var active = Volatile.Read(ref roster);
            ObserveLocked(active, hosted, joined);
            FillPendingLocked(active);
            if (resetHello)
                foreach (var state in peers.Values)
                {
                    if (!state.InLobby) continue;
                    state.Membership++;
                    state.ProfileId = null;
                    state.PeerNonce = null;
                    state.HelloNonce = null;
                    state.AckProfileId = null;
                    state.OurHelloAcked = false;
                    state.NextHelloTicks = 0;
                }
            PrepareHellosLocked(now, localProfileId, sends);
        }
        SendAll(sends);
    }

    void OnMissionStarted(string mission)
    {
        var next = new Roster(mission);
        lock (profileGate)
        {
            var current = PeersNow();
            var hosted = HostedFriendsNow();
            var joined = JoinedHostsNow();
            RefreshMembershipLocked(current);
            ObserveLocked(next, hosted, joined);
            Volatile.Write(ref roster, next);
        }
    }

    // Host: the recipient profile comes only from the frozen roster of this mission. Without a matching roster
    // (no host Start, host restart or another mission id) the delivery is unbound, never an account/current-peer guess.
    string? RecipientProfileFor(string mission, ulong guest)
    {
        if (string.IsNullOrEmpty(mission)) return null;
        lock (profileGate)
        {
            var current = PeersNow();
            var hosted = HostedFriendsNow();
            var joined = JoinedHostsNow();
            RefreshMembershipLocked(current);
            var active = Volatile.Read(ref roster);
            if (active == null || active.Mission != mission) return null;
            ObserveLocked(active, hosted, joined);
            FillPendingLocked(active);
            return active.Guests.TryGetValue(guest, out var member) && CoopProfileIdentity.ValidId(member.ProfileId)
                ? member.ProfileId : null;
        }
    }

    public bool PeerConfirmed(ulong peer)
    {
        lock (profileGate)
            return peers.TryGetValue(peer, out var state) && ConfirmedProfile(state) != null;
    }

    bool CanHost(ulong host, ulong guest) =>
        host == transport.LocalId && guest != host && lobby.JoinedHosts().Count == 0;

    bool Eligible(ulong host, ulong guest) => CanHost(host, guest) && lobby.InHostedLobby(guest);

    public const string DisplayType = "mission.mastery.v1";
    public const string ReadType = "mission.mastery.read.v1";
    sealed record Snapshot(ulong Host, string Mission, byte[] Bytes);
    Snapshot? lastDisplay;

    void ReplayDisplay(ulong peer, string mission)
    {
        if (Volatile.Read(ref lastDisplay) is { } saved && saved.Host == peer && saved.Mission == mission &&
            lobby.HostsJoinedLobby(peer))
            Deliver(peer, saved.Bytes);
    }

    sealed record Pending(uint[] Packages, TaskCompletionSource<WeaponMastery.Earned[]> Reply);
    readonly ConcurrentDictionary<(string Mission, ulong Guest), Pending> pending = new();

    // Only the live Mission/end can use the display values. Delivery and receipts survive a missing display reply.
    void TrackPending(MissionRewardOutbox.Delivery delivery, Dictionary<(string Mission, ulong Guest), Pending> waiting)
    {
        if (!CoopProfileIdentity.ValidId(delivery.RecipientProfileId) || delivery.Result.Packages is not { Length: > 0 } packages ||
            !Eligible(delivery.Host, delivery.Guest)) return;
        var key = (delivery.Result.Mission, delivery.Guest);
        var request = new Pending(packages, new(TaskCreationOptions.RunContinuationsAsynchronously));
        if (pending.TryAdd(key, request)) waiting.Add(key, request);
    }

    List<MissionRewardRelay.Display>? CollectDisplay((string Mission, ulong Guest) key, Pending request)
    {
        var reply = request.Reply.Task;
        var count = reply.IsCompletedSuccessfully ? reply.Result.Length : -1;
        log($"Mission mastery {key.Mission}: guest updates {count}");
        return count > 0 ? reply.Result.Select(w => new MissionRewardRelay.Display(key.Guest, w)).ToList() : null;
    }

    List<MissionRewardRelay.Display> Send(MissionRewardOutbox.Delivery[] deliveries)
    {
        var waiting = new Dictionary<(string Mission, ulong Guest), Pending>();
        try
        {
            foreach (var delivery in deliveries)
            {
                if (!CoopProfileIdentity.ValidId(delivery.RecipientProfileId)) LogUnbound(delivery);
                TrackPending(delivery, waiting);
                SendOne(delivery);
            }
            List<MissionRewardRelay.Display> updates = [];
            if (waiting.Count == 0) return updates;
            WaitForDisplay(waiting);
            foreach (var (key, request) in waiting)
                if (CollectDisplay(key, request) is { } display) updates.AddRange(display);
            return updates;
        }
        finally
        {
            foreach (var key in waiting.Keys) pending.TryRemove(key, out _);
        }
    }

    void LogUnbound(MissionRewardOutbox.Delivery delivery)
    {
        if (loggedUnbound.TryAdd(delivery.Key(), 0))
            log($"Mission reward {delivery.Result.Mission}: unbound recipient for guest (no profile announcement); queued until expiry");
    }

    void WaitForDisplay(Dictionary<(string Mission, ulong Guest), Pending> waiting)
    {
        var tasks = waiting.Values.Select(w => (Task)w.Reply.Task).ToArray();
        var clock = System.Diagnostics.Stopwatch.StartNew();
        if (Task.WaitAll(tasks, 375)) return;
        foreach (var (key, request) in waiting)
            if (!request.Reply.Task.IsCompleted && Eligible(transport.LocalId, key.Guest))
                Deliver(key.Guest, new Frame(ReadType).Add(key.Mission).Encode());
        Task.WaitAll(tasks, (int)Math.Max(0, 750 - clock.ElapsedMilliseconds));
    }

    void Display(ulong peer, Frame frame)
    {
        if (frame.Count < 1 || frame.Count > 1 + 3 * MissionService.MaxPackageUpdates || frame.Count % 3 != 1 ||
            frame.Fields.Where((field,index) => field.Length > (frame.Type == EconomyType && index == 9 ? 8192 : 36)).Any() ||
            !pending.TryGetValue((frame.Text(0), peer), out var request) || !Eligible(transport.LocalId, peer)) return;
        List<WeaponMastery.Earned> updates = [];
        for (var i = 1; i < frame.Count; i += 3)
        {
            var package = frame.UInt(i);
            var level = frame.Int(i + 1);
            var progress = frame.Int(i + 2);
            if (!request.Packages.Contains(package) || updates.Any(u => u.Package == package) ||
                level is < 0 or > 1000 || progress < 0) return;
            updates.Add(new(package, level, progress));
        }
        request.Reply.TrySetResult(updates.ToArray());
    }

    void SendOne(MissionRewardOutbox.Delivery delivery)
    {
        var (host, guest, result, _, recipientProfileId) = delivery;
        if (!Eligible(host, guest)) return;
        if (!CoopProfileIdentity.ValidId(recipientProfileId))
        {
            LogUnbound(delivery);
            return;
        }
        var type = result.Rows != null ? EconomyType : result.Packages is { Length: > 0 } ? WeaponFrameType : FrameType;
        var frame = new Frame(type).Add(host.ToString(CultureInfo.InvariantCulture)).Add(guest.ToString(CultureInfo.InvariantCulture))
            .Add(result.Mission).Add(result.Difficulty).Add(result.Success ? 1 : 0).Add(result.Objectives)
            .Add(result.Common).Add(result.Rare).Add(result.Super).Add(recipientProfileId!);
        if (result.Rows != null) frame.Add(result.Rows);
        foreach (var package in result.Packages ?? []) frame.Add(package);
        Deliver(guest, frame.Encode());
    }

    void Deliver(ulong peer, byte[] bytes)
    {
        try { transport.Send(peer, bytes, reliable: true); }
        catch (Exception e) { log($"Mission reward send failed: {e.Message}"); }
    }

    void PumpHandshake(DateTime now)
    {
        List<(ulong, byte[])> sends = [];
        lock (profileGate)
        {
            var current = PeersNow();
            var hosted = HostedFriendsNow();
            var joined = JoinedHostsNow();
            var localProfileId = LocalProfileId();
            RefreshMembershipLocked(current);
            var active = Volatile.Read(ref roster);
            ObserveLocked(active, hosted, joined);
            FillPendingLocked(active);
            PrepareHellosLocked(now, localProfileId, sends);
        }
        SendAll(sends);
    }

    // The disk-backed profile is authoritative even when this backend never saw the original Mission/end.
    void Announce(ProfileStore store, DateTime now)
    {
        try { relay.Recover?.Invoke(store); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            log($"Deferred mastery save failed: {e.Message}");
        }
        try { PumpHandshake(now); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            log($"Profile announcement failed: {e.Message}");
        }
    }

    void RetryDeliveries(ProfileStore store, DateTime now)
    {
        if (store.PendingRewards() is not { } queue) return;
        foreach (var delivery in MissionRewardOutbox.Read(queue, transport.LocalId))
        {
            if (delivery.Until > now)
            {
                SendOne(delivery);
                continue;
            }
            try
            {
                if (MissionRewardOutbox.Remove(store, delivery.Host, delivery.Guest, delivery.Result.Mission))
                    log($"Mission reward {delivery.Result.Mission}: expired for guest");
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException)
            {
                log($"Mission reward {delivery.Result.Mission}: expiry failed: {e.Message}");
            }
        }
    }

    public void Retry(DateTime now)
    {
        var prior = Interlocked.Read(ref nextRetry);
        if (now.Ticks < prior || Interlocked.CompareExchange(ref nextRetry, now.AddSeconds(15).Ticks, prior) != prior) return;
        var store = relay.Store?.Invoke(transport.LocalId);
        if (store == null) return;
        Announce(store, now);
        RetryDeliveries(store, now);
    }

    void Acknowledge(ulong peer, Frame frame)
    {
        if (frame.Count != 2 || frame.Bytes(0).Length != 36 || !CoopProfileIdentity.ValidId(frame.Text(1)) ||
            !lobby.InHostedLobby(peer)) return;
        var mission = frame.Text(0);
        var profileId = frame.Text(1);
        var store = relay.Store?.Invoke(transport.LocalId);
        if (store == null) return;
        var queue = store.PendingRewards();
        if (queue == null) return;
        var delivery = MissionRewardOutbox.Read(queue, transport.LocalId)
            .FirstOrDefault(item => item.Guest == peer && item.Result.Mission == mission);
        if (delivery?.RecipientProfileId != profileId) return;
        if (MissionRewardOutbox.Remove(store, transport.LocalId, peer, mission))
            log($"Mission reward {mission}: acknowledged by guest");
    }

    bool TryParseProfileFrame(ulong peer, Frame frame, out string profileId, out string nonce)
    {
        profileId = "";
        nonce = "";
        if (frame.Count != 3 || !int.TryParse(frame.Text(0), NumberStyles.None, CultureInfo.InvariantCulture, out var schema) ||
            schema != 1 || !CoopProfileIdentity.ValidId(frame.Text(1)) || !CoopProfileIdentity.ValidId(frame.Text(2)) ||
            !IsCurrentLobbyPeer(peer)) return false;
        profileId = frame.Text(1);
        nonce = frame.Text(2);
        return true;
    }

    void ReceiveHello(ulong peer, Frame frame)
    {
        if (!TryParseProfileFrame(peer, frame, out var profileId, out var nonce)) return;
        List<(ulong, byte[])> sends = [];
        lock (profileGate)
        {
            var current = PeersNow();
            var localProfileId = LocalProfileId();
            RefreshMembershipLocked(current);
            if (!peers.TryGetValue(peer, out var state) || !state.InLobby) return;
            // An unconfirmed hello is not tied to our fresh HelloNonce. Once this connection is confirmed, a
            // different profile announcement cannot replace it directly; issue a fresh challenge so only a live
            // peer that receives this nonce can switch the confirmed profile through ReceiveAck.
            if (ConfirmedProfile(state) is { } confirmed && confirmed != profileId)
            {
                state.HelloNonce = Guid.NewGuid().ToString("N");
                state.NextHelloTicks = 0;
                if (CoopProfileIdentity.ValidId(localProfileId))
                {
                    sends.Add((peer, new Frame(ProfileHelloType).Add(1).Add(localProfileId!).Add(state.HelloNonce).Encode()));
                    sends.Add((peer, new Frame(ProfileAckType).Add(1).Add(localProfileId!).Add(nonce).Encode()));
                }
            }
            else
            {
                state.ProfileId = profileId;
                state.PeerNonce = nonce;
                FillPendingLocked(Volatile.Read(ref roster));
                if (CoopProfileIdentity.ValidId(localProfileId))
                    sends.Add((peer, new Frame(ProfileAckType).Add(1).Add(localProfileId!).Add(nonce).Encode()));
            }
        }
        SendAll(sends);
    }

    void ReceiveAck(ulong peer, Frame frame)
    {
        if (!TryParseProfileFrame(peer, frame, out var profileId, out var nonce)) return;
        lock (profileGate)
        {
            var current = PeersNow();
            RefreshMembershipLocked(current);
            if (!peers.TryGetValue(peer, out var state) || !state.InLobby || state.HelloNonce != nonce) return;
            state.ProfileId = profileId;
            state.AckProfileId = profileId;
            state.OurHelloAcked = true;
            FillPendingLocked(Volatile.Read(ref roster));
        }
    }

    public void FromPeer(ulong peer, Frame frame)
    {
        try
        {
            if (frame.Type == ReadType && frame.Count == 1 && frame.Bytes(0).Length == 36) ReplayDisplay(peer, frame.Text(0));
            else if (frame.Type == DisplayType) Display(peer, frame);
            else if (frame.Type == ProfileHelloType) ReceiveHello(peer, frame);
            else if (frame.Type == ProfileAckType) ReceiveAck(peer, frame);
            else if (frame.Type == AckType) Acknowledge(peer, frame);
            else if (frame.Type is FrameType or WeaponFrameType or EconomyType) Receive(peer, frame);
            else if (frame.Type is LegacyFrameType or LegacyEconomyType or LegacyWeaponFrameType or LegacyAckType)
                log("Mission reward: legacy message without recipient binding ignored");
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException)
        {
            log($"Mission reward rejected: {e.Message}");
        }
    }

    static bool InvalidPayload(Frame frame) =>
        (frame.Type == EconomyType ? frame.Count is < 11 or > 11 + MissionService.MaxPackageUpdates :
            frame.Type == FrameType ? frame.Count != 10 : frame.Count is < 11 or > 10 + MissionService.MaxPackageUpdates) ||
        frame.Fields.Where((field, index) => field.Length > (frame.Type == EconomyType && index == 10 ? 8192 : 36)).Any();

    void Receive(ulong peer, Frame frame)
    {
        if (peer == transport.LocalId || !lobby.HostsJoinedLobby(peer) ||
            InvalidPayload(frame) ||
            frame.Text(0) != peer.ToString(CultureInfo.InvariantCulture) ||
            frame.Text(1) != transport.LocalId.ToString(CultureInfo.InvariantCulture)) return;
        if (frame.Text(4) is not ("0" or "1")) return;
        var recipientProfileId = frame.Text(9);
        var start = frame.Type == EconomyType ? 11 : 10;
        var result = new MissionRewardRelay.Result(frame.Text(2), frame.Int(3), frame.Text(4) == "1",
            frame.Int(5), frame.Int(6), frame.Int(7), frame.Int(8),
            Enumerable.Range(start, frame.Count - start).Select(frame.UInt).ToArray(), frame.Type == EconomyType ? frame.Text(10) : null);
        if (!result.Valid || !CoopProfileIdentity.ValidId(recipientProfileId)) return;
        var localProfileId = LocalProfileId();
        if (localProfileId == null || recipientProfileId != localProfileId)
        {
            log($"Mission reward {result.Mission}: not credited (recipient profile mismatch)");
            return;
        }
        List<WeaponMastery.Earned> updates = [];
        // Limited as it is paid, not as it is held, so the log has it once.
        bool? Credit() => relay.Credit?.Invoke(transport.LocalId, Guard?.Limited(peer, result) ?? result, updates);
        if ((Guard == null ? Credit() : Guard.Mission(peer, result.Mission, Credit)) is not bool paid) return;
        SendMasteryDisplay(peer, frame, result, paid, updates);
        Deliver(peer, new Frame(AckType).Add(result.Mission).Add(localProfileId).Encode());
        log($"Mission reward {result.Mission}: {(paid ? "credited" : "not credited")}");
    }

    void SendMasteryDisplay(ulong peer, Frame frame, MissionRewardRelay.Result result, bool paid, List<WeaponMastery.Earned> updates)
    {
        if (frame.Type is not (WeaponFrameType or EconomyType)) return;
        if (!paid)
        {
            ReplayDisplay(peer, result.Mission);
            return;
        }
        var display = new Frame(DisplayType).Add(result.Mission);
        foreach (var weapon in updates) display.Add(weapon.Package).Add(weapon.Level).Add(weapon.Progress);
        var bytes = display.Encode();
        Volatile.Write(ref lastDisplay, new Snapshot(peer, result.Mission, bytes));
        Deliver(peer, bytes);
    }
}
