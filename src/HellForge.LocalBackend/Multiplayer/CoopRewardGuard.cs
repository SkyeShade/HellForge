using HellForge.Core;

namespace HellForge.LocalBackend.Multiplayer;

// Another player's machine names what this profile is paid for in co-op, and a modified one can name what never happened.
// So the profile is backed up before the first co-op reward of each lobby (Profile > Account sync restores it), and a host
// who is not a Steam friend has one mission paid here every BetweenMissions. Piles have no limit: a mission has many.
public sealed class CoopRewardGuard(IPeerTransport transport, LobbyService lobby, Func<ProfileStore?> profile, Action<string> log, Func<DateTime>? clock = null)
{
    public static readonly TimeSpan BetweenMissions = TimeSpan.FromMinutes(5);

    readonly object gate = new();
    readonly HashSet<string> backedUp = new(StringComparer.Ordinal);
    // By host: the last mission paid here and when, and the last one held (each is logged once).
    readonly Dictionary<ulong, (string Mission, DateTime At)> paid = [];
    readonly Dictionary<ulong, string> held = [];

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
