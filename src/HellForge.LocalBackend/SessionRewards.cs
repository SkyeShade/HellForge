using System.Text.Json;
using HellForge.Core;

namespace HellForge.LocalBackend;

// What this session's missions pay (HellForge.Core MissionRewardSettings), read once as the backend starts, since the game
// reads the prices it shows once too. Its log is the evidence folder's mission-rewards.log: whose values count, then a line
// for each mission paid.
public sealed record SessionRewards(RewardTable Table, Action<string> Log)
{
    public const string LogName = "mission-rewards.log";
    // What the session's mods set, for the pickups too (MissionPickupSource).
    public ModRewards.Merged Mods { get; private init; } = ModRewards.Merged.None;

    // settingsFile: the player's (--mission-rewards). modsFile: what the session's mods set (--mod-rewards, from mods-stage).
    public static SessionRewards Open(string? settingsFile, string? modsFile, string evidence)
    {
        Action<string> Log = new EvidenceLog(Path.Combine(evidence, LogName)).Write;
        var settings = MissionRewardSettings.Load(settingsFile, Log);
        var mods = ModRewards.Merged.None;
        try { mods = ModRewards.ReadSession(modsFile); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or JsonException or KeyNotFoundException or InvalidOperationException or FormatException)
        {
            Log($"The mods' rewards could not be read, so none count: {error.Message}");
        }
        Log(settings.Custom ? "Missions pay by the player's own values." :
            mods.Count(pickups: false) is > 0 and var set ? $"Missions pay by the live game's values, with {set} set by mods. Mods with rewards or pickups: {string.Join(", ", mods.Mods)}." :
            "Missions pay by the live game's values.");
        return new(settings.InUse(mods), Log) { Mods = mods };
    }
}
