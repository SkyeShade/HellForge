using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.Core;

// Whose values a finished mission pays by (docs/mission-rewards.md). Without Custom they are the live game's, with the
// changes of the session's mods (ModRewards). With it they are the player's own, which no mod changes. mission-rewards.json
// holds only the player's changes, so a value left out follows the live game's.
public sealed class MissionRewardSettings
{
    public const string FileName = "mission-rewards.json";
    public const int FirstDifficulty = 1, LastDifficulty = 11;
    // What a profile can hold; more of a reward does nothing.
    public const int MaxMedals = 250, MaxRequisition = 50_000, MaxExperience = 11_080_000;
    public const int MaxFileBytes = 64 * 1024;

    public bool Custom { get; set; }
    // The player's own values, kept while they are not in use.
    public RewardTable Own { get; set; } = new();

    public static string PathFor(string hostRoot) => Path.Combine(hostRoot, FileName);

    public bool IsDefault => !Custom && Own.IsDefault;

    public RewardTable InUse(ModRewards.Merged mods) => Custom ? Own : mods.Table();

    // A bad value is reported and left at its default; the rest of the file still counts.
    public static MissionRewardSettings Load(string? path, Action<string>? problem = null)
    {
        if (path == null || !File.Exists(path)) return new();
        try
        {
            if (new FileInfo(path).Length > MaxFileBytes) { problem?.Invoke($"{FileName} is over {MaxFileBytes / 1024} KB; the defaults are used."); return new(); }
            return Parse(File.ReadAllText(path), problem);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { problem?.Invoke($"{FileName} not read ({error.Message}); the defaults are used."); return new(); }
    }

    public static MissionRewardSettings Parse(string json, Action<string>? problem = null)
    {
        try { return Read(JsonNode.Parse(json), problem); }
        // A repeated key is an ArgumentException and half a character (an unpaired surrogate) an InvalidOperationException, and
        // they surface only when the object is read, so the reading is in the try too.
        catch (Exception error) when (error is JsonException or ArgumentException or InvalidOperationException)
        {
            problem?.Invoke($"{FileName} is not valid JSON ({error.Message}); the defaults are used.");
            return new();
        }
    }

    static MissionRewardSettings Read(JsonNode? root, Action<string>? problem)
    {
        var settings = new MissionRewardSettings();
        if (root is not JsonObject top) { problem?.Invoke($"{FileName} is not an object of settings; the defaults are used."); return settings; }
        var read = new RewardReader(FileName, problem);
        if (top["custom"] is { } custom)
        {
            if (custom is JsonValue value && value.TryGetValue<bool>(out var on)) settings.Custom = on;
            else read.Say("\"custom\" is not true or false; false is used.");
        }
        if (top["rewards"] is not (null or JsonObject)) read.Say("\"rewards\" is not an object of values; the defaults are used.");
        settings.Own = RewardTable.Read(top["rewards"] as JsonObject, read);
        return settings;
    }

    public string ToJson()
    {
        var top = new JsonObject();
        if (Custom) top["custom"] = true;
        if (Own.ToJson() is { } own) top["rewards"] = own;
        return top.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n";
    }

    // Through a temporary file, so a session that starts meanwhile never reads half of one.
    public void Save(string path)
    {
        if (IsDefault) { if (File.Exists(path)) File.Delete(path); return; }
        var temporary = path + ".tmp";
        File.WriteAllText(temporary, ToJson());
        File.Move(temporary, path, overwrite: true);
    }
}

// Reads the file's numbers: one that is not a number from 0 is named and left out, one over its limit is capped.
sealed class RewardReader(string file, Action<string>? problem)
{
    public int? Whole(JsonObject row, string name, string where, int max)
    {
        if (row[name] is not { } node) return null;
        if (node is not JsonValue value || !value.TryGetValue<long>(out var number) || number < 0) { problem?.Invoke($"{file}: {where} {name} is not a whole number from 0; the default is used."); return null; }
        if (number > max) problem?.Invoke($"{file}: {where} {name} {number} is over {max}; {max} is used.");
        return (int)Math.Min(number, max);
    }

    public decimal? Number(JsonNode? node, string where, decimal max)
    {
        if (node is not JsonValue value || !value.TryGetValue<decimal>(out var number) || number < 0) { problem?.Invoke($"{file}: {where} is not a number from 0; the default is used."); return null; }
        if (number > max) problem?.Invoke($"{file}: {where} {number.ToString(CultureInfo.InvariantCulture)} is over {max}; {max} is used.");
        return Math.Min(number, max);
    }

    // The rows of an object keyed by difficulty, those that are not D1 to D11 named and skipped.
    public IEnumerable<(int Difficulty, JsonNode? Value)> Difficulties(JsonNode? node, string what)
    {
        if (node == null) yield break;
        if (node is not JsonObject rows) { problem?.Invoke($"{file}: \"{what}\" is not an object keyed by difficulty; the defaults are used."); yield break; }
        foreach (var (key, value) in rows)
        {
            if (int.TryParse(key, NumberStyles.None, CultureInfo.InvariantCulture, out var level) && level is >= MissionRewardSettings.FirstDifficulty and <= MissionRewardSettings.LastDifficulty) yield return (level, value);
            else problem?.Invoke($"{file}: {what}: \"{key}\" is not a difficulty from 1 to 11; skipped.");
        }
    }

    public void Say(string message) => problem?.Invoke($"{file}: {message}");
}
