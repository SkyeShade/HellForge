using System.Text.Json.Nodes;

namespace HellForge.LocalBackend;

// A local profile's opaque co-op identity. It is not a secret, not proof of identity and never derived from a name or path.
internal static class CoopProfileIdentity
{
    internal const string Section = "coopProfileV1";
    internal const int SchemaVersion = 1;

    internal static bool ValidId(string? value)
    {
        if (value is not { Length: 32 } || value.All(c => c == '0')) return false;
        foreach (var c in value)
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        return true;
    }

    internal static string? Read(JsonObject profile)
    {
        if (profile["progression"] is not JsonObject progression || !progression.TryGetPropertyValue(Section, out var node)) return null;
        ValidateNode(node);
        return node!["profileId"]!.GetValue<string>();
    }

    internal static bool Ensure(JsonObject profile)
    {
        var progression = (JsonObject)profile["progression"]!;
        if (progression.ContainsKey(Section))
        {
            ValidateNode(progression[Section]);
            return false;
        }
        progression[Section] = new JsonObject
        {
            ["schemaVersion"] = SchemaVersion,
            ["profileId"] = Guid.NewGuid().ToString("N")
        };
        return true;
    }

    internal static void Validate(JsonObject profile)
    {
        if (profile["progression"] is JsonObject progression && progression.TryGetPropertyValue(Section, out var node))
            ValidateNode(node);
    }

    static void ValidateNode(JsonNode? node)
    {
        if (node is not JsonObject section || section.Count != 2 ||
            section["schemaVersion"] is not JsonValue version || !version.TryGetValue<int>(out var schema) || schema != SchemaVersion ||
            section["profileId"] is not JsonValue idValue || !idValue.TryGetValue<string>(out var id) || !ValidId(id))
            throw new InvalidDataException($"progression.{Section} is malformed.");
    }
}
