namespace HellForge.Core;

// Whose amounts a pile pays by (Settings > Mission Pickups, docs/mission-pickups.md). Without Custom they are HellForge's
// own, with the changes of the session's mods (ModRewards). With it they are the player's own, which no mod changes.
// mission-pickups.json holds only the player's changes, so an amount left out follows the defaults.
public sealed class MissionPickupSettings
{
    public const string FileName = "mission-pickups.json";

    public bool Custom { get; set; }
    // The player's own amounts, kept while they are not in use.
    public MissionPickupTable Own { get; set; } = new();

    public static string PathFor(string hostRoot) => Path.Combine(hostRoot, FileName);

    public bool IsDefault => !Custom && Own.IsDefault;

    public MissionPickupTable InUse(ModRewards.Merged mods) => Custom ? Own : mods.Pickups();

    // A bad value is reported and left at its default; the rest of the file still counts.
    public static MissionPickupSettings Load(string? path, Action<string>? problem = null) =>
        SettingsFile.Load(path, FileName, json => Parse(json, problem), problem);

    public static MissionPickupSettings Parse(string json, Action<string>? problem = null) => SettingsFile.Parse(json, FileName,
        (top, custom) => new MissionPickupSettings { Custom = custom, Own = MissionPickupTable.Read(top, problem) }, problem);

    public string ToJson() => SettingsFile.ToJson(Custom, Own.Write);

    public void Save(string path) => SettingsFile.Save(path, IsDefault, ToJson());
}
