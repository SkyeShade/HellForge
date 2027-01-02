using System.Text.Json;

namespace HellForge.Core;

public static partial class StatsData
{
    // A section's edits ("raw", or a category's targets): how many of the stats it names were retired.
    static int SectionEdits(StatsSchema schema, EntityProfile profile, JsonProperty section, List<StatsEdit> edits)
    {
        if (section.Name == "raw")
        {
            RawEdits(section.Value, profile, edits);
            return 0;
        }
        if (section.Name == "extraction" && section.Value.ValueKind == JsonValueKind.Object &&
            section.Value.EnumerateObject().Count() == 1 && section.Value.TryGetProperty("Pelican Extraction", out var pelican) &&
            pelican.ValueKind == JsonValueKind.Object && pelican.EnumerateObject().Count() == 1 &&
            pelican.TryGetProperty("stratagem.call_in_time", out var legacy) && legacy.ValueKind == JsonValueKind.Number)
            return 1;
        if (!schema.Targets.TryGetValue(section.Name, out var targets)) throw new InvalidDataException($"Unknown stats category {section.Name}.");
        Object(section.Value);
        var retired = 0;
        foreach (var entry in section.Value.EnumerateObject()) retired += TargetEdits(schema, section.Name, targets, entry, edits);
        return retired;
    }
}
