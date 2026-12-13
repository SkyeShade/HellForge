using System.Globalization;

namespace HellForge.LocalBackend;

// Candidate roles are authoritative only in an independently verified stock selection context.
sealed class MissionObjectiveRoles(bool loadedHeaders)
{
    readonly record struct Key(uint Definition, uint Title, int Faction, int Difficulty);
    readonly Dictionary<Key, Dictionary<uint, int>?> rows = [];
    readonly Dictionary<(uint Definition, int Faction, int Difficulty), uint>? loadedTitles = loadedHeaders ? [] : null;

    public static MissionObjectiveRoles? ParseStock(string? expectedBuild, string? runningBuild, bool stockContextVerified,
        IEnumerable<string> lines, bool loadedHeaders = false)
    {
        if (!stockContextVerified || string.IsNullOrWhiteSpace(expectedBuild) || runningBuild != expectedBuild) return null;
        var roles = new MissionObjectiveRoles(loadedHeaders);
        foreach (var line in lines)
            if (!roles.ReadRow(line)) return null;
        return roles.rows.Count != 0 || roles.loadedTitles is { Count: > 0 } ? roles : null;
    }

    bool ReadRow(string line)
    {
        var parts = line.Split(' ');
        if (!ReadHeader(parts, out var key, out var high, out var ambiguous)) return false;
        Dictionary<uint, int>? classes = null;
        if (loadedTitles == null || parts[6] != "-")
        {
            if (!ReadClasses(parts[6], out var parsed, ref ambiguous)) return false;
            classes = parsed;
        }
        for (var difficulty = key.Difficulty; difficulty <= Math.Min(high, 11); difficulty++)
            RecordLevel(key with { Difficulty = difficulty }, ambiguous ? null : classes);
        return true;
    }

    void RecordLevel(Key key, Dictionary<uint, int>? classes)
    {
        var identity = (key.Definition, key.Faction, key.Difficulty);
        if (loadedTitles is { } titles &&
            !titles.TryAdd(identity, key.Title) && titles[identity] != key.Title) titles[identity] = 0;
        if (key.Difficulty <= 10 && !rows.TryAdd(key, classes)) rows[key] = null;
    }

    // null means no loaded table is available. Zero means this scope is missing or ambiguous in a loaded table.
    internal uint? LoadedTitle(int faction, uint definition, int difficulty) =>
        loadedTitles?.GetValueOrDefault((definition, faction, difficulty));

    static bool ReadHeader(string[] parts, out Key key, out int high, out bool ambiguous)
    {
        key = default;
        high = 0;
        ambiguous = false;
        if (parts.Length != 7 || !uint.TryParse(parts[0], out var definition) || definition == 0 ||
            !uint.TryParse(parts[1], out var title) || title == 0 || !int.TryParse(parts[2], out var faction) ||
            !int.TryParse(parts[3], out var low) || !int.TryParse(parts[4], out high) ||
            !int.TryParse(parts[5], out var flag) || flag is not (0 or 1)) return false;
        if (!ValidRange(faction, low, high)) return false;
        key = new(definition, title, faction, low);
        ambiguous = flag == 1;
        return true;
    }

    static bool ValidRange(int faction, int low, int high) =>
        faction is >= 2 and <= 4 && low is >= 1 and <= 11 && high >= low && (high <= 11 || high == 100);

    static bool ReadClasses(string text, out Dictionary<uint, int> classes, ref bool ambiguous)
    {
        classes = [];
        foreach (var pair in text.Split(','))
        {
            var fields = pair.Split(':');
            if (fields.Length != 2 ||
                !uint.TryParse(fields[0], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var id) || id == 0 ||
                !int.TryParse(fields[1], NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out var role) ||
                role is < 0 or > 4) return false;
            if (!classes.TryAdd(id, role)) ambiguous = true;
        }
        return true;
    }

    internal int? Class(MissionObjectiveReport.Scope scope, uint objective) =>
        rows.TryGetValue(new(scope.Definition, scope.Title, scope.Faction, scope.Difficulty), out var row) &&
        row != null && row.TryGetValue(objective, out var role) ? role : null;

    public bool TryClassify(uint definition, uint title, int faction, int difficulty, uint objective, out bool isPrimary)
    {
        var role = Class(new(definition, title, faction, difficulty), objective);
        isPrimary = role == 0;
        return role is >= 0 and <= 3;
    }
}
