using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.Core;

// What a won mission pays per difficulty, D1 to D11 (Settings > Mission Rewards). HellForge's own rules, so they are the
// player's to change. mission-rewards.json holds only the changes, so a value left out follows the defaults. XP is the base
// of a won mission: half for a lost one, plus 50 per objective.
public sealed record DifficultyReward(int Medals, int Experience, int Requisition);

// What the player changed for one difficulty; null keeps the default.
public sealed record DifficultyOverride(int? Medals = null, int? Experience = null, int? Requisition = null)
{
    public bool IsEmpty => Medals == null && Experience == null && Requisition == null;
}

public sealed class MissionRewardTable
{
    public const string FileName = "mission-rewards.json";
    public const int FirstDifficulty = 1, LastDifficulty = 11;
    // What a profile can hold; more of a reward does nothing.
    public const int MaxMedals = 250, MaxRequisition = 50_000, MaxExperience = 11_080_000;
    public const int MaxFileBytes = 64 * 1024;

    // Index 1 to 11 is D1 to D11; a mission with no difficulty (0) pays D1's medals and requisition and 100 XP.
    static readonly int[] DefaultMedals = [0, 2, 2, 3, 4, 5, 6, 7, 8, 9, 10, 15];
    static readonly int[] DefaultExperience = [100, 150, 200, 300, 400, 500, 650, 800, 1000, 1200, 1500, 2250];

    readonly DifficultyOverride[] overrides = new DifficultyOverride[LastDifficulty + 1];

    public MissionRewardTable() { for (var i = 0; i < overrides.Length; i++) overrides[i] = new(); }

    public static string PathFor(string hostRoot) => Path.Combine(hostRoot, FileName);

    public static DifficultyReward Default(int difficulty)
    {
        var d = Math.Clamp(difficulty, 0, LastDifficulty);
        var level = Math.Max(d, FirstDifficulty);
        return new(DefaultMedals[level], DefaultExperience[d], 200 * level);
    }

    public DifficultyOverride Override(int difficulty) => overrides[Math.Clamp(difficulty, 0, LastDifficulty)];

    public DifficultyReward For(int difficulty)
    {
        var d = Math.Clamp(difficulty, 0, LastDifficulty);
        var normal = Default(d);
        var over = overrides[d];
        return new(over.Medals ?? normal.Medals, over.Experience ?? normal.Experience, over.Requisition ?? normal.Requisition);
    }

    // A value equal to the default is dropped, so the file holds only changes.
    public void Set(int difficulty, DifficultyOverride value)
    {
        if (difficulty is < FirstDifficulty or > LastDifficulty) throw new ArgumentOutOfRangeException(nameof(difficulty));
        var normal = Default(difficulty);
        static int? Changed(int? value, int normal, int max) => value is { } v && Math.Clamp(v, 0, max) != normal ? Math.Clamp(v, 0, max) : null;
        overrides[difficulty] = new(Changed(value.Medals, normal.Medals, MaxMedals), Changed(value.Experience, normal.Experience, MaxExperience), Changed(value.Requisition, normal.Requisition, MaxRequisition));
    }

    // Accelerated Progression: roughly double HellForge's medals and XP, and requisition at 400 per difficulty step.
    static readonly int[,] Accelerated =
    {
        { 2, 200, 400 }, { 4, 400, 800 }, { 6, 600, 1200 }, { 8, 800, 1600 }, { 10, 1000, 2000 }, { 15, 1500, 3000 },
        { 20, 2000, 4000 }, { 25, 2500, 5000 }, { 30, 3000, 6000 }, { 40, 4000, 8000 }, { 50, 5000, 10000 }
    };

    public static MissionRewardTable AcceleratedProgression()
    {
        var table = new MissionRewardTable();
        for (var d = FirstDifficulty; d <= LastDifficulty; d++)
            table.Set(d, new(Accelerated[d - 1, 0], Accelerated[d - 1, 1], Accelerated[d - 1, 2]));
        return table;
    }

    public bool IsDefault => overrides.All(o => o.IsEmpty);

    // A bad value is reported and left at its default; the rest of the file still counts.
    public static MissionRewardTable Load(string? path, Action<string>? problem = null)
    {
        var table = new MissionRewardTable();
        if (path == null || !File.Exists(path)) return table;
        try
        {
            if (new FileInfo(path).Length > MaxFileBytes) { problem?.Invoke($"{FileName} is over {MaxFileBytes / 1024} KB; the defaults are used."); return table; }
            return Parse(File.ReadAllText(path), problem);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { problem?.Invoke($"{FileName} not read ({error.Message}); the defaults are used."); return table; }
    }

    public static MissionRewardTable Parse(string json, Action<string>? problem = null)
    {
        var table = new MissionRewardTable();
        JsonNode? root;
        try { root = JsonNode.Parse(json); }
        catch (JsonException error) { problem?.Invoke($"{FileName} is not valid JSON ({error.Message}); the defaults are used."); return table; }
        if (root is not JsonObject top || top["difficulties"] is not JsonObject rows) { if (root != null) problem?.Invoke($"{FileName} has no \"difficulties\"; the defaults are used."); return table; }
        foreach (var (key, node) in rows)
        {
            if (!int.TryParse(key, out var level) || level is < FirstDifficulty or > LastDifficulty || node is not JsonObject row)
            {
                problem?.Invoke($"{FileName}: difficulty \"{key}\" is not D1 to D11 with values; skipped.");
                continue;
            }
            int? Read(string name, int max)
            {
                if (row[name] is not JsonValue value) return null;
                if (!value.TryGetValue<long>(out var number) || number < 0) { problem?.Invoke($"{FileName}: D{level} {name} is not a whole number from 0; the default is used."); return null; }
                if (number > max) problem?.Invoke($"{FileName}: D{level} {name} {number} is over {max}; {max} is used.");
                return (int)Math.Min(number, max);
            }
            table.Set(level, new(Read("medals", MaxMedals), Read("experience", MaxExperience), Read("requisition", MaxRequisition)));
        }
        return table;
    }

    public string ToJson()
    {
        var rows = new JsonObject();
        for (var d = FirstDifficulty; d <= LastDifficulty; d++)
        {
            var o = overrides[d];
            if (o.IsEmpty) continue;
            var row = new JsonObject();
            if (o.Medals is { } m) row["medals"] = m;
            if (o.Experience is { } x) row["experience"] = x;
            if (o.Requisition is { } r) row["requisition"] = r;
            rows[d.ToString(System.Globalization.CultureInfo.InvariantCulture)] = row;
        }
        return new JsonObject { ["difficulties"] = rows }.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n";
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
