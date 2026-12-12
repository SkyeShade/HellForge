using System.Collections.Frozen;
using System.Text.Json;
using HellForge.Core;

namespace HellForge.LocalBackend;

static class MissionDefinitionTitleMap
{
    const string FileName = "mission-definition-titles.json";
    const int Build = 25480438, MaxRows = 512;

    public static IReadOnlyDictionary<(int Faction, uint Token), uint>? Load()
    {
        if (SupportedBuild.Current.BuildId != "25480438") return null;
        var assembly = typeof(MissionDefinitionTitleMap).Assembly;
        var name = assembly.GetManifestResourceNames().FirstOrDefault(name => name == FileName ||
            name.EndsWith("." + FileName, StringComparison.Ordinal));
        using var stream = name != null ? assembly.GetManifestResourceStream(name) : null;
        return stream != null ? Read(stream) : null;
    }

    internal static IReadOnlyDictionary<(int Faction, uint Token), uint>? Read(Stream stream)
    {
        try
        {
            using var document = JsonDocument.Parse(stream);
            var root = document.RootElement;
            if (root.ValueKind != JsonValueKind.Object || !root.TryGetProperty("build", out var build) ||
                build.ValueKind != JsonValueKind.Number || !build.TryGetInt32(out var id) || id != Build ||
                !root.TryGetProperty("rows", out var rows) || rows.ValueKind != JsonValueKind.Array ||
                rows.GetArrayLength() is < 1 or > MaxRows) return null;
            return ReadRows(rows);
        }
        catch (JsonException) { return null; }
    }

    static IReadOnlyDictionary<(int Faction, uint Token), uint>? ReadRows(JsonElement rows)
    {
        var result = new Dictionary<(int Faction, uint Token), uint>();
        foreach (var row in rows.EnumerateArray())
        {
            if (row.ValueKind != JsonValueKind.Array || row.GetArrayLength() != 3 ||
                !Number(row[0], out var faction) || faction is < 2 or > 4 ||
                !Number(row[1], out var token) || token == 0 || !Number(row[2], out var title) || title == 0 ||
                !result.TryAdd(((int)faction, token), title)) return null;
        }
        return result.ToFrozenDictionary();
    }

    static bool Number(JsonElement node, out uint number)
    {
        number = 0;
        return node.ValueKind == JsonValueKind.Number && node.TryGetUInt32(out number);
    }
}
