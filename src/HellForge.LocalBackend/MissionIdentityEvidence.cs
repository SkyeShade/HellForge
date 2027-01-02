using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend.Multiplayer;

namespace HellForge.LocalBackend;

// Evidence only. Aliases preserve exact equality within this process without recording IDs or seeds.
sealed class MissionIdentityEvidence(string path)
{
    public static MissionIdentityEvidence? TryCreate(BackendSettings settings)
    {
        if (settings.SandboxStatsDirectory == null ||
            Environment.GetEnvironmentVariable("HF_SANDBOX_MISSION_IDENTITY_EVIDENCE") != "1") return null;
        return new MissionIdentityEvidence(Path.Combine(settings.EvidenceDirectory, "mission-identity.jsonl"));
    }

    readonly Dictionary<string, int> aliases = new(StringComparer.Ordinal);
    int remaining = 128;
    int observation;

    public void Observe(string kind, JsonElement body, string? issued = null, long? experience = null,
        MissionSelection.LobbyDecision? decision = null)
    {
        lock (aliases)
        {
            if (remaining <= 0) return;
            try
            {
                observation++;
                if (kind == "/Operation/Create") Created(body);
                else if (kind == "local-lobby") LocalSelection(body, decision);
                else Write(kind, body, "operationId", issued, evidence: (experience, decision));
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { remaining = 0; }
        }
    }

    void Created(JsonElement body)
    {
        foreach (var operation in Entries(body, "operations"))
        {
            Write("create", operation, "id", null);
            Slots("create-slot", operation, "missions", Alias("op", Text(operation, "id")));
        }
    }

    void LocalSelection(JsonElement body, MissionSelection.LobbyDecision? decision)
    {
        var seed = Text(body, "seed");
        if (decision == null && seed == null && !Entries(body, "operationMissionStates").Any()) return;
        Write("local-lobby", body, "operationId", null, evidence: (null, decision));
        Slots("local-lobby-slot", body, "operationMissionStates", Alias("op", Text(body, "operationId")));
    }

    void Slots(string kind, JsonElement body, string field, int? parent)
    {
        int index = 0;
        foreach (var slot in Entries(body, field))
            Write(kind, slot, "operationId", null, parent, index++);
    }

    void Write(string kind, JsonElement body, string opKey, string? issued, int? parent = null, int? position = null,
        (long? Experience, MissionSelection.LobbyDecision? Decision) evidence = default)
    {
        if (remaining-- <= 0) return;
        var seed = Text(body, "seed");
        var validSeed = MissionSeed.Valid(seed);
        var row = new JsonObject
        {
            ["kind"] = kind, ["observation"] = observation, ["operation"] = Alias("op", Text(body, opKey)),
            ["parent"] = parent, ["position"] = position, ["state"] = Number(body, "state"),
            ["slot"] = Number(body, "missionIndex", 31) ?? Number(body, "index", 31),
            ["mission"] = Alias("mission", issued ?? Text(body, "missionId")),
            ["operationSeed"] = Alias("operation-seed", Text(body, kind == "create" ? "seed" : "operationSeed")),
            ["seed"] = validSeed ? Alias("seed", seed) : null, ["seedTypeToken"] = validSeed ? seed![52..60] : null,
            ["experience"] = evidence.Experience,
            ["titleId"] = Number(body, "titleId"), ["nameId"] = Number(body, "nameId"),
            ["missionType"] = Number(body, "missionType"), ["type"] = Number(body, "type"),
            ["faction"] = Number(body, "race", 4), ["difficulty"] = Number(body, "difficulty", 11),
            ["difficultyType"] = Number(body, "difficultyType", 11)
        };
        if (evidence.Decision is { } lobby)
        {
            row["selectionIdentity"] = lobby.Identity.ToString();
            row["selectionBefore"] = lobby.Before.ToString();
            row["selectionAfter"] = lobby.After.ToString();
        }
        File.AppendAllText(path, row.ToJsonString() + "\n");
    }

    int? Alias(string kind, string? raw)
    {
        if (raw is not { Length: > 0 and <= MissionSeed.MaxLength }) return null;
        var key = kind + ":" + raw;
        if (!aliases.TryGetValue(key, out var alias)) aliases[key] = alias = aliases.Count + 1;
        return alias;
    }

    static IEnumerable<JsonElement> Entries(JsonElement body, string field) =>
        body.ValueKind == JsonValueKind.Object && body.TryGetProperty(field, out var value) &&
        value.ValueKind == JsonValueKind.Array ? value.EnumerateArray().Take(16) : [];

    static string? Text(JsonElement body, string field) =>
        body.ValueKind == JsonValueKind.Object && body.TryGetProperty(field, out var value)
            ? value.ValueKind switch
            {
                JsonValueKind.String => value.GetString(),
                JsonValueKind.Number => value.GetRawText(),
                _ => null
            }
            : null;

    static uint? Number(JsonElement body, string field, uint max = uint.MaxValue) =>
        uint.TryParse(Text(body, field), NumberStyles.None, CultureInfo.InvariantCulture, out var number) && number <= max
            ? number : null;
}
