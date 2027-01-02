using System.Globalization;
using HellForge.Core;

namespace HellForge.LocalBackend.Multiplayer;

// Pickups in co-op (PickupRelay): the game sends Mission/Activity to the picking player's backend only, which pays every
// participant in its reply; the game forwards each share to that player's game, and this tells their backends, so the
// share is kept in their profiles too.
//   "pickup.paid" [mission id, pile (objectId), activityId32, participant count, account ids...]
//   picker: a joiner sends it to the host of the lobby it joined, a host to every participant in its lobby.
//   host:   from a member of its lobby: credited here when it is a participant, and passed on to the other participants in
//           its lobby (joiners reach each other through their host, as with AssetShare).
//   joiner: from the host of the lobby it joined: credited here when it is a participant.
// The receiver works out the amount from the pile itself (MissionService.Rewards), and pays a pile once (ProfileStore.
// ApplyPickup), so a friend's frame can name a pile but not what it is worth.
public sealed class PickupShare
{
    public const string FrameType = "pickup.paid", AmountsType = "pickup.amounts";
    const int MaxParticipants = 16, MaxMissionChars = 128;
    static readonly TimeSpan Resend = TimeSpan.FromSeconds(15);
    readonly IPeerTransport transport;
    readonly LobbyService lobby;
    readonly PickupRelay relay;
    readonly Action<string> log;
    readonly object gate = new();
    // Each other player's amounts, and the machine that told them: the player's own, or the host of the lobby joined.
    readonly Dictionary<ulong, (MissionPickupTable Table, ulong From)> amounts = [];
    // What each machine was sent last, and when.
    readonly Dictionary<ulong, (string Text, DateTime At)> sent = [];

    public PickupShare(IPeerTransport transport, LobbyService lobby, PickupRelay relay, Action<string> log)
    {
        (this.transport, this.lobby, this.relay, this.log) = (transport, lobby, relay, log);
        relay.Paid += Paid;
        relay.AmountsOf = AmountsOf;
    }

    MissionPickupTable? AmountsOf(ulong account)
    {
        lock (gate) return amounts.TryGetValue(account, out var known) && Deals(known.From) ? known.Table : null;
    }

    bool Deals(ulong peer) => lobby.HostsJoinedLobby(peer) || lobby.InHostedLobby(peer);

    // The picker's reply names what each player's game shows, so every backend tells the lobby its player's own amounts, and
    // the picker's answers with each player's (AmountsOf). They decide only what is shown.
    //   "pickup.amounts" [player count, then per player: account id, the ten amounts (MissionPickupTable.Amounts)]
    //   joiner: its own, to the host. host: its own and its members', to every member.
    // On a join, on a change, and again every Resend.
    public void Share(DateTime now)
    {
        if (relay.Own?.Invoke() is not { } own) return;
        var hosts = lobby.JoinedHosts();
        var members = lobby.HostedFriends();
        List<(ulong Peer, Frame Frame)> send = [];
        lock (gate)
        {
            foreach (var gone in amounts.Where(a => !Deals(a.Value.From)).Select(a => a.Key).ToList()) amounts.Remove(gone);
            foreach (var gone in sent.Keys.Where(p => !hosts.Contains(p) && !members.Contains(p)).ToList()) sent.Remove(gone);
            foreach (var peer in hosts.Union(members))
            {
                List<(ulong Account, MissionPickupTable Table)> players = [(transport.LocalId, own)];
                if (members.Contains(peer))
                    players.AddRange(amounts.Where(a => a.Key != peer && a.Value.From == a.Key && members.Contains(a.Key)).OrderBy(a => a.Key)
                        .Take(MaxParticipants - 1).Select(a => (a.Key, a.Value.Table)));
                var text = string.Join(';', players.Select(p => p.Account.ToString(CultureInfo.InvariantCulture) + ":" + string.Join(',', p.Table.Amounts())));
                if (sent.TryGetValue(peer, out var last) && last.Text == text && now - last.At < Resend) continue;
                sent[peer] = (text, now);
                send.Add((peer, EncodeAmounts(players)));
            }
        }
        foreach (var (peer, frame) in send) transport.Send(peer, frame.Encode(), reliable: true);
    }

    // From the host of the lobby joined, anyone's amounts; from a member of a lobby here, its own.
    void AmountsFromPeer(ulong peer, Frame frame)
    {
        bool fromHost = lobby.HostsJoinedLobby(peer), fromMember = lobby.InHostedLobby(peer);
        if (!fromHost && !fromMember) return;
        List<(ulong Account, MissionPickupTable Table)> players;
        try { players = DecodeAmounts(frame); }
        catch (InvalidDataException error) { log("Pickup: dropped a malformed frame: " + error.Message); return; }
        lock (gate)
            foreach (var (account, table) in players)
            {
                if (account == transport.LocalId || account != peer && !fromHost) continue;
                if (!amounts.TryGetValue(account, out var had) || !had.Table.Amounts().SequenceEqual(table.Amounts()))
                    log($"Pickup: {LobbyService.EntityId(account)}'s own pile amounts are in use{(table.IsDefault ? " (the defaults)" : "")}.");
                amounts[account] = (table, peer);
            }
    }

    static Frame EncodeAmounts(IReadOnlyList<(ulong Account, MissionPickupTable Table)> players)
    {
        var frame = new Frame(AmountsType).Add(players.Count);
        foreach (var (account, table) in players)
        {
            frame.Add(account.ToString(CultureInfo.InvariantCulture));
            foreach (var amount in table.Amounts()) frame.Add(amount);
        }
        return frame;
    }

    static List<(ulong Account, MissionPickupTable Table)> DecodeAmounts(Frame frame)
    {
        var count = frame.Int(0);
        if (count is < 0 or > MaxParticipants) throw new InvalidDataException("bad player count");
        var players = new List<(ulong, MissionPickupTable)>(count);
        var at = 1;
        for (var i = 0; i < count; i++)
        {
            if (!ulong.TryParse(frame.Text(at++), NumberStyles.None, CultureInfo.InvariantCulture, out var account)) throw new InvalidDataException("bad player");
            var values = new int[MissionPickupTable.AmountCount];
            for (var v = 0; v < values.Length; v++) values[v] = frame.Int(at++);
            players.Add((account, MissionPickupTable.FromAmounts(values)!));
        }
        return players;
    }

    // This machine's game picked up a pile and its backend paid it.
    void Paid(PickupRelay.Pickup pickup)
    {
        var local = transport.LocalId;
        var hosts = lobby.JoinedHosts();
        var targets = hosts.Count > 0 ? hosts.ToList() : [.. pickup.Participants.Where(p => p != local && lobby.InHostedLobby(p))];
        if (targets.Count == 0) return;
        var frame = Encode(pickup).Encode();
        foreach (var target in targets) transport.Send(target, frame, reliable: true);
        log($"Pickup: told {targets.Count} friend(s)' backend(s) of pile {pickup.Pile} (activity {pickup.Activity:X8}).");
    }

    public void FromPeer(ulong peer, Frame frame)
    {
        if (frame.Type == AmountsType) AmountsFromPeer(peer, frame);
        if (frame.Type != FrameType) return;
        PickupRelay.Pickup pickup;
        try { pickup = Decode(frame); }
        catch (InvalidDataException error) { log("Pickup: dropped a malformed frame: " + error.Message); return; }
        bool fromHost = lobby.HostsJoinedLobby(peer), fromMember = lobby.InHostedLobby(peer);
        if (!fromHost && !fromMember || !pickup.Participants.Contains(peer))
        {
            log($"Pickup: ignored pile {pickup.Pile} from a machine not in a lobby with this one.");
            return;
        }
        var local = transport.LocalId;
        if (pickup.Participants.Contains(local))
            log(relay.Credit?.Invoke(pickup) == true ? $"Pickup: credited pile {pickup.Pile} (activity {pickup.Activity:X8}) a friend picked up."
                : $"Pickup: pile {pickup.Pile} already paid here.");
        if (!fromMember) return;
        var bytes = frame.Encode();
        foreach (var other in pickup.Participants.Where(p => p != peer && p != local && lobby.InHostedLobby(p)))
            transport.Send(other, bytes, reliable: true);
    }

    static Frame Encode(PickupRelay.Pickup pickup)
    {
        var frame = new Frame(FrameType).Add(pickup.Mission).Add(pickup.Pile).Add(pickup.Activity).Add(pickup.Participants.Count);
        foreach (var participant in pickup.Participants) frame.Add(participant.ToString(CultureInfo.InvariantCulture));
        return frame;
    }

    static PickupRelay.Pickup Decode(Frame frame)
    {
        var mission = frame.Text(0);
        if (mission.Length > MaxMissionChars) throw new InvalidDataException("mission id too long");
        if (!long.TryParse(frame.Text(1), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var pile))
            throw new InvalidDataException("bad pile");
        var activity = frame.UInt(2);
        var count = frame.Int(3);
        if (count is < 0 or > MaxParticipants) throw new InvalidDataException("bad participant count");
        var participants = new List<ulong>(count);
        for (var i = 0; i < count; i++)
            participants.Add(ulong.TryParse(frame.Text(4 + i), NumberStyles.None, CultureInfo.InvariantCulture, out var id)
                ? id : throw new InvalidDataException("bad participant"));
        return new PickupRelay.Pickup(mission, pile, activity, participants);
    }
}
