using HellForge.Core;

namespace HellForge.LocalBackend;

// The mission rewards a mission pays (backend --mission-rewards <file>). The file is read again once its write time changes,
// so a hand edit of it counts without a restart.
public sealed class MissionRewardSource(string? path, Action<string> log)
{
    readonly object gate = new();
    MissionRewardTable table = new();
    DateTime stamp = DateTime.MinValue;
    bool loaded;

    public MissionRewardTable Current
    {
        get
        {
            lock (gate)
            {
                var now = path != null && File.Exists(path) ? File.GetLastWriteTimeUtc(path) : DateTime.MinValue;
                if (loaded && now == stamp) return table;
                (loaded, stamp) = (true, now);
                table = MissionRewardTable.Load(path, log);
                if (path != null && now != DateTime.MinValue) log(table.IsDefault ? "Mission rewards: the defaults." : "Mission rewards: the player's changes are in use.");
                return table;
            }
        }
    }
}
