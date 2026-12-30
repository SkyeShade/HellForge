using HellForge.Core;

namespace HellForge.LocalBackend.Multiplayer;

// Another player's machine names what this profile is paid for in co-op, and a modified one can name what never happened.
// So the profile is backed up before the first co-op reward of each lobby (Profile > Account sync restores it), and a host
// who is not a Steam friend has one mission paid here every BetweenMissions, with no more samples than MaxSamples, and names
// at most MaxPiles piles of each kind a mission. The limits are well above what a mission holds.
public sealed class CoopRewardGuard(IPeerTransport transport, LobbyService lobby, Func<ProfileStore?> profile, Action<string> log, Func<DateTime>? clock = null)
{
    public static readonly TimeSpan BetweenMissions = TimeSpan.FromMinutes(5);

    readonly object gate = new();
    readonly HashSet<string> backedUp = new(StringComparer.Ordinal);
    // By host: the last mission paid here and when, and the last one held (each is logged once).
    readonly Dictionary<ulong, (string Mission, DateTime At)> paid = [];
    readonly Dictionary<ulong, string> held = [];

    public const int MaxPiles = 25;
    public static readonly (long Common, long Rare, long Super) MaxSamples = (100, 100, 25);
    // By player: the piles they named since the mission began. A new mission id starts afresh only BetweenMissions after the
    // last one did, so made-up ids give no more.
    sealed record Named(string Mission, DateTime Since, HashSet<(string Mission, long Pile, uint Activity)> Piles);
    readonly Dictionary<ulong, Named> named = [];

    // A host's mission result. Null when it is held: it is not acknowledged, so the host sends it again until it is taken.
    internal bool? Mission(ulong host, string mission, Func<bool?> credit)
    {
        lock (gate)
        {
            var now = clock?.Invoke() ?? DateTime.UtcNow;
            if (Held(host, mission, now)) return null;
            BackUp(host);
            var credited = credit();
            if (credited == true) paid[host] = (mission, now);
            return credited;
        }
    }

    internal MissionRewardRelay.Result Limited(ulong host, MissionRewardRelay.Result result)
    {
        if (transport.IsFriend(host)) return result;
        var limited = result with { Common = Math.Min(result.Common, MaxSamples.Common), Rare = Math.Min(result.Rare, MaxSamples.Rare), Super = Math.Min(result.Super, MaxSamples.Super) };
        if (limited != result) log($"Mission reward {result.Mission}: {LobbyService.EntityId(host)} is not a Steam friend; samples cut from {result.Common}/{result.Rare}/{result.Super} to {limited.Common}/{limited.Rare}/{limited.Super}.");
        return limited;
    }

    static bool Pays(uint activity) => activity is MissionService.ForgeCreditsActivity or MissionService.MedalsActivity or MissionService.RequisitionActivity;

    // Whether a pile counts, here and for the players it is passed on to. One named again is let through: it pays nothing twice.
    internal bool Allows(ulong peer, PickupRelay.Pickup pickup)
    {
        // A kind that pays nothing is not remembered: made-up ones would fill the memory.
        if (transport.IsFriend(peer) || !Pays(pickup.Activity)) return true;
        lock (gate)
        {
            var now = clock?.Invoke() ?? DateTime.UtcNow;
            if (!named.TryGetValue(peer, out var since) || since.Mission != pickup.Mission && now - since.Since >= BetweenMissions)
                named[peer] = since = new(pickup.Mission, now, []);
            var pile = (pickup.Mission, pickup.Pile, pickup.Activity);
            if (since.Piles.Contains(pile)) return true;
            if (since.Piles.Count(p => p.Activity == pickup.Activity) >= MaxPiles) return false;
            return since.Piles.Add(pile);
        }
    }

    internal bool Pickup(ulong peer, Func<bool> credit)
    {
        lock (gate)
        {
            BackUp(peer);
            return credit();
        }
    }

    // The mission paid last is let through: it pays nothing again, and its host still waits for the acknowledgement.
    bool Held(ulong host, string mission, DateTime now)
    {
        if (transport.IsFriend(host) || !paid.TryGetValue(host, out var last) || last.Mission == mission || now - last.At >= BetweenMissions) return false;
        if (held.GetValueOrDefault(host) != mission)
            log($"Mission reward {mission}: held; {LobbyService.EntityId(host)} is not a Steam friend and had a mission paid here less than {BetweenMissions.TotalMinutes:0} minutes ago.");
        held[host] = mission;
        return true;
    }

    // A backup that fails is logged, and one with no profile to copy yet is not; either is tried again at the next reward, and
    // the reward is still paid.
    void BackUp(ulong peer)
    {
        if (lobby.SharedLobby(peer) is not { } id || backedUp.Contains(id)) return;
        try
        {
            if (profile()?.BackUp(ProfileBackups.CoopRewards) is not { } path) return;
            backedUp.Add(id);
            log($"Profile backed up before this lobby's first co-op reward: {Path.GetFileName(path)}.");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            log($"The profile could not be backed up before a co-op reward: {error.Message}");
        }
    }
}
