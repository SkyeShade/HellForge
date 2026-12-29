using HellForge.Core;

namespace HellForge.LocalBackend;

// The pile amounts a pickup pays: the player's own (backend --mission-pickups <file>), or the defaults with what the
// session's mods set (ModRewards). The file is read again once its write time changes, so a hand edit of it counts without
// a restart; the mods' amounts are the session's.
public sealed class MissionPickupSource(string? path, Action<string> log, ModRewards.Merged? mods = null)
{
    readonly object gate = new();
    MissionPickupTable table = new();
    DateTime stamp = DateTime.MinValue;
    bool loaded;

    public MissionPickupTable Current
    {
        get
        {
            lock (gate)
            {
                var now = path != null && File.Exists(path) ? File.GetLastWriteTimeUtc(path) : DateTime.MinValue;
                if (loaded && now == stamp) return table;
                (loaded, stamp) = (true, now);
                var (settings, fromMods) = (MissionPickupSettings.Load(path, log), mods ?? ModRewards.Merged.None);
                table = settings.InUse(fromMods);
                log("Mission pickups: " + (settings.Custom ? "the player's own amounts." :
                    fromMods.Count(pickups: true) is > 0 and var set ? $"the defaults, with {set} set by mods. Mods with rewards or pickups: {string.Join(", ", fromMods.Mods)}." : "the defaults."));
                return table;
            }
        }
    }

    // A pile this machine paid, for the pickups log.
    public void Note(string message) => log(message);
}
