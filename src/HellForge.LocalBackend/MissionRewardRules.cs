using System.Globalization;
using System.Text.Json;
using HellForge.Core;

namespace HellForge.LocalBackend;

// F8 stores reward edits with other mod values. A bad value falls back independently; zero is an edit, not a missing value.
sealed class MissionRewardRules(JsonElement values)
{
    public static MissionRewardRules Read(string? path, string? changes, string? host = null)
    {
        var text = host ?? SandboxStats.ReadModValuesOverlay(path, changes);
        if (!string.IsNullOrEmpty(text))
        {
            try
            {
                using var json = JsonDocument.Parse(text);
                return new(json.RootElement.Clone());
            }
            catch (JsonException) { }
        }
        return new(default);
    }

    JsonElement Row(string category, string target)
    {
        if (values.ValueKind == JsonValueKind.Object && values.TryGetProperty(category, out var group) && group.ValueKind == JsonValueKind.Object &&
            group.TryGetProperty(target, out var row) && row.ValueKind == JsonValueKind.Object) return row;
        return default;
    }

    public JsonElement Mission(int faction, uint title, int difficulty) =>
        Row("mod:mission-stats", string.Create(CultureInfo.InvariantCulture, $"{faction}:{title}:{difficulty}"));

    public JsonElement ObjectiveExperience(uint definition, int difficulty) =>
        Row("mod:mission-objective-xp", string.Create(CultureInfo.InvariantCulture, $"{definition}:{difficulty}"));

    public JsonElement Operation(int faction, int difficulty) =>
        Row("mod:operation-stats", string.Create(CultureInfo.InvariantCulture, $"{faction}:{difficulty}"));

    public static uint? Number(JsonElement row, string field) =>
        row.ValueKind == JsonValueKind.Object && row.TryGetProperty(field, out var n) && n.ValueKind == JsonValueKind.Number && n.TryGetUInt32(out var value) ? value : null;
}
