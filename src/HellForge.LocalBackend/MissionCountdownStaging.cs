using System.Globalization;
using System.Text.Json;
using HellForge.Core;
using HellForge.LocalBackend.Multiplayer;

namespace HellForge.LocalBackend;

// A local selection can stage a preference but cannot authorize a launch. The consumer must independently prove the
// same committed instance at the pre-director boundary before taking the preference.
internal sealed class MissionCountdownStaging(
    IReadOnlyDictionary<(int Faction, uint Token), uint> titles, string? valuesPath, string? changesPath)
{
    internal readonly record struct Operation(long Id, long Seed, long War, long Planet, long Campaign, long Placement, int Faction, int Difficulty);
    internal sealed record Selection(Operation Operation, string MissionSeed, uint Title);
    internal sealed record Ticket(Guid Version, Selection Selection);

    const int MaxOperations = 128;
    const string Category = "mod:mission-stats", Key = "mission_limit_seconds";
    readonly object gate = new();
    readonly Dictionary<long, Operation> operations = [];
    Selection? previous;
    Ticket? pending;

    static long? Number(JsonElement node, string name) =>
        node.ValueKind == JsonValueKind.Object && node.TryGetProperty(name, out var value) &&
        value.ValueKind == JsonValueKind.Number && value.TryGetInt64(out var number) ? number : null;

    static string? Text(JsonElement node, string name) =>
        node.ValueKind == JsonValueKind.Object && node.TryGetProperty(name, out var value) &&
        value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    static Operation? DecodeOperation(JsonElement node, long id)
    {
        if (Number(node, "seed") is not long seed || Number(node, "warId") is not long war ||
            Number(node, "planetIndex") is not long planet || Number(node, "campaignId") is not long campaign ||
            Number(node, "placementNodeIndex") is not long placement ||
            Number(node, "race") is not long faction || faction is < 2 or > 4 ||
            Number(node, "difficulty") is not long difficulty || !SupportsDifficulty(difficulty)) return null;
        return new(id, seed, war, planet, campaign, placement, (int)faction, (int)difficulty);
    }

    internal void Created(JsonElement body)
    {
        if (body.ValueKind != JsonValueKind.Object || !body.TryGetProperty("operations", out var list) ||
            list.ValueKind != JsonValueKind.Array || list.GetArrayLength() > MaxOperations) return;
        lock (gate)
            foreach (var node in list.EnumerateArray()) Track(node);
    }

    void Track(JsonElement node)
    {
        if (Number(node, "id") is not long id || id < 0) return;
        var next = DecodeOperation(node, id);
        if (operations.TryGetValue(id, out var old) && old == next) return;
        Remove(id);
        if (next is Operation operation && operations.Count < MaxOperations) operations.Add(id, operation);
    }

    void Remove(long id)
    {
        operations.Remove(id);
        if (previous?.Operation.Id == id) pending = null;
    }

    Operation? Match(long seed, long faction, long difficulty)
    {
        Operation? match = null;
        foreach (var operation in operations.Values)
        {
            if (operation.Seed != seed || operation.Faction != faction || operation.Difficulty != difficulty) continue;
            if (match != null) return null;
            match = operation;
        }
        return match;
    }

    Selection? DecodeSelection(JsonElement body)
    {
        var fullSeed = Text(body, "seed");
        if (Number(body, "state") != 1 || Number(body, "operationSeed") is not long seed ||
            Number(body, "race") is not long faction || Number(body, "difficulty") is not long difficulty ||
            MissionSeed.DefinitionToken(fullSeed) is not uint token || Match(seed, faction, difficulty) is not Operation operation ||
            !titles.TryGetValue((operation.Faction, token), out var title) || title == 0) return null;
        return new(operation, fullSeed!, title);
    }

    internal Ticket? ObserveSelection(JsonElement body)
    {
        lock (gate)
        {
            var selected = DecodeSelection(body);
            if (selected == null)
            {
                pending = null;
                if (Number(body, "state") is 0 or 2 or 3 or 5) previous = null;
                return null;
            }
            if (selected != previous)
            {
                previous = selected;
                pending = new(Guid.NewGuid(), selected);
            }
            return pending;
        }
    }

    internal void Cancel()
    {
        // Another copy of the same upload is not a new selection event.
        lock (gate) pending = null;
    }

    internal void CloseLobby()
    {
        lock (gate)
        {
            pending = null;
            operations.Clear();
        }
    }

    internal void Abandon(long operationId)
    {
        lock (gate) Remove(operationId);
    }

    internal float? Take(Guid version, Selection confirmed)
    {
        lock (gate)
        {
            var ticket = pending;
            if (ticket == null || ticket.Version != version || ticket.Selection != confirmed) return null;
            pending = null;
            var operation = confirmed.Operation;
            if (Match(operation.Seed, operation.Faction, operation.Difficulty) != operation) return null;
            return ReadLimit(valuesPath, changesPath, operation.Faction, confirmed.Title, operation.Difficulty);
        }
    }

    internal static bool SupportsDifficulty(long difficulty) => difficulty is >= 1 and <= 10;

    internal static float? ReadLimit(string? valuesPath, string? changesPath, int faction, uint title, int difficulty)
    {
        if (!SupportsDifficulty(difficulty)) return null;
        var text = SandboxStats.ReadModValuesOverlay(valuesPath, changesPath);
        if (text == null) return null;
        try
        {
            using var doc = JsonDocument.Parse(text);
            var target = string.Create(CultureInfo.InvariantCulture, $"{faction}:{title}:{difficulty}");
            return InRange(Child(Child(Child(doc.RootElement, Category), target), Key));
        }
        catch (JsonException) { return null; }
    }

    static JsonElement Child(JsonElement node, string key) =>
        node.ValueKind == JsonValueKind.Object && node.TryGetProperty(key, out var child) ? child : default;

    static float? InRange(JsonElement value) =>
        value.ValueKind == JsonValueKind.Number && value.TryGetDouble(out var seconds) &&
        seconds is >= 60 and <= 2500 ? (float)seconds : null;
}
