using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace HellForge.LocalBackend;

// Only Create describes the roster, and only Start gives a mission its local receipt ID. An End from another
// operation, slot or difficulty cannot borrow that mission's settings.
sealed class MissionRewardOperations
{
    public sealed record Operation(long Id, string ReceiptKey, int Faction, int Difficulty, int[] Roster);
    public sealed record Mission(Operation Operation, int Index, string Id);
    public const string Receipts = "missionOperationReceipts";
    readonly Guid receiptSession = Guid.NewGuid();
    readonly Dictionary<long, Operation> known = [];
    readonly Dictionary<(long, int), Mission> started = [];

    static bool Read(JsonElement node, string name, out long value)
    {
        value = 0;
        return node.ValueKind == JsonValueKind.Object && node.TryGetProperty(name, out var field) &&
            field.ValueKind == JsonValueKind.Number && field.TryGetInt64(out value);
    }

    static int[] Roster(JsonElement node)
    {
        if (!node.TryGetProperty("missions", out var roster) || roster.ValueKind != JsonValueKind.Array) return [];
        var indices = new SortedSet<int>();
        foreach (var mission in roster.EnumerateArray())
            if (!Read(mission, "index", out var i) || i is < 0 or > int.MaxValue || !indices.Add((int)i)) return [];
        return [.. indices];
    }

    static string LegacyKey(long id) => id.ToString(CultureInfo.InvariantCulture);

    static long? Number(JsonElement node, string name) => Read(node, name, out var value) ? value : null;

    static bool HasIdentityFields(JsonElement node) =>
        node.TryGetProperty("seed", out _) || node.TryGetProperty("warId", out _) ||
        node.TryGetProperty("planetIndex", out _) || node.TryGetProperty("campaignId", out _) ||
        node.TryGetProperty("placementNodeIndex", out _);

    // Preserve legacy numeric receipts for fieldless clients. A partial Create preserves its supplied identity
    // and, without a valid seed, cannot carry its receipt into a new backend session.
    string ReceiptKey(JsonElement node, long id, long faction, long difficulty)
    {
        if (!HasIdentityFields(node)) return LegacyKey(id);
        var seed = Number(node, "seed");
        var war = Number(node, "warId");
        var planet = Number(node, "planetIndex");
        var campaign = Number(node, "campaignId");
        var placement = Number(node, "placementNodeIndex");
        if (seed != null && war != null && planet != null && campaign != null && placement != null)
            return string.Create(CultureInfo.InvariantCulture, $"v2:{war}:{planet}:{campaign}:{placement}:{seed}:{faction}:{difficulty}");

        var session = seed == null ? receiptSession.ToString("N") : "";
        return string.Create(CultureInfo.InvariantCulture, $"v3:{session}:{id}:{war}:{planet}:{campaign}:{placement}:{seed}:{faction}:{difficulty}");
    }

    public void Created(JsonElement node, long id)
    {
        if (id < 0 || !Read(node, "race", out var faction) || faction is < 1 or > int.MaxValue ||
            !Read(node, "difficulty", out var difficulty) || difficulty is < 1 or > int.MaxValue || Roster(node) is not { Length: > 0 } roster)
        {
            Forget(id);
            return;
        }
        var key = ReceiptKey(node, id, faction, difficulty);
        if (known.TryGetValue(id, out var old) && old.ReceiptKey == key && old.Faction == faction &&
            old.Difficulty == difficulty && old.Roster.SequenceEqual(roster)) return;
        Forget(id);
        known[id] = new(id, key, (int)faction, (int)difficulty, roster);
    }

    void Forget(long id)
    {
        known.Remove(id);
        foreach (var key in started.Keys.Where(key => key.Item1 == id).ToArray()) started.Remove(key);
    }

    (long Op, int Index)? Key(JsonElement body)
    {
        if (Read(body, "operationId", out var id) && Read(body, "missionIndex", out var i) && i is >= 0 and <= int.MaxValue &&
            known.TryGetValue(id, out var operation) && Array.BinarySearch(operation.Roster, (int)i) >= 0) return (id, (int)i);
        return null;
    }

    public string Started(JsonElement body, string missionId)
    {
        if (Key(body) is not { } key) return missionId;
        // An outstanding Start for this operation and slot is a retry, not a second launch.
        if (started.TryGetValue(key, out var prior)) return prior.Id;
        started.Add(key, new(known[key.Op], key.Index, missionId));
        return missionId;
    }

    public Mission? Finished(JsonElement body)
    {
        if (Key(body) is not { } key || !started.TryGetValue(key, out var mission) ||
            !body.TryGetProperty("missionSuccess", out var won) || won.ValueKind is not (JsonValueKind.True or JsonValueKind.False) ||
            !body.TryGetProperty("missionId", out var id) || id.ValueKind != JsonValueKind.String || id.GetString() != mission.Id) return null;
        if (body.TryGetProperty("difficultyType", out _) && (!Read(body, "difficultyType", out var level) || level != mission.Operation.Difficulty)) return null;
        return mission;
    }

    public bool HasStarted(string? id) => id != null && started.Values.Any(mission => mission.Id == id);

    public void Forget(Mission mission) => started.Remove((mission.Operation.Id, mission.Index));

    public void Abandon(JsonElement body, ProfileStore profile)
    {
        var ids = HellForgeWar.AbandonedOperations(body);
        var all = ids.Count == 0;
        if (all) ids.UnionWith(known.Keys);
        var playing = started.Values.Where(m => ids.Contains(m.Operation.Id)).Select(m => m.Operation.ReceiptKey).ToHashSet(StringComparer.Ordinal);
        var keys = ids.Select(id => known.TryGetValue(id, out var op) ? op.ReceiptKey : LegacyKey(id)).ToHashSet(StringComparer.Ordinal);
        foreach (var id in ids) Forget(id);
        profile.TryChange((progress, _) => Cancel(progress, keys, playing, all));
    }

    static bool Cancel(JsonObject progress, HashSet<string> keys, HashSet<string> playing, bool all)
    {
        if (progress[Receipts] is not JsonObject && playing.Count == 0) return false;
        var ledger = Ledger(progress);
        if (ledger == null) return false;
        if (all) keys.UnionWith(ledger.Where(pair => pair.Value is JsonObject).Select(pair => pair.Key));
        var changed = false;
        foreach (var key in keys)
        {
            if (ledger[key] is not JsonObject && !(ledger[key] == null && playing.Contains(key))) continue;
            ledger[key] = false;
            changed = true;
        }
        return changed;
    }

    static JsonObject? Ledger(JsonObject progress)
    {
        if (!progress.ContainsKey(Receipts)) progress[Receipts] = new JsonObject();
        return progress[Receipts] as JsonObject;
    }

    // This runs inside the same profile transaction as XP and samples. Save the first roster with progress; do not
    // combine mismatched rosters, duplicate slots, or wins from either side of an abandoned/lost operation.
    public static bool Complete(JsonObject progress, Mission mission, bool win, out int position, out JsonObject? history)
    {
        position = 0;
        history = null;
        var operation = mission.Operation;
        var key = operation.ReceiptKey;
        var ledger = Ledger(progress);
        if (ledger == null || ledger[key] is JsonValue) return false;
        if (!win) { ledger[key] = false; return false; }
        var signature = string.Create(CultureInfo.InvariantCulture, $"{operation.Faction}:{operation.Difficulty}:") + string.Join(',', operation.Roster);
        var entry = ledger[key] as JsonObject;
        if (entry == null) ledger[key] = entry = new JsonObject { ["roster"] = signature, ["won"] = new JsonArray() };
        if (entry["roster"] is not JsonValue saved || !saved.TryGetValue<string>(out var savedRoster) || savedRoster != signature ||
            entry["won"] is not JsonArray won || !ValidWins(won, operation.Roster)) { ledger[key] = false; return false; }
        if (won.Any(index => (int)index! == mission.Index)) return false;
        won.Add((JsonNode)mission.Index);
        position = won.Count;
        history = entry;
        if (won.Count != operation.Roster.Length) return false;
        ledger[key] = true;
        return true;
    }

    static bool ValidWins(JsonArray wins, int[] roster)
    {
        var indices = new HashSet<int>();
        return wins.All(n => n is JsonValue value && value.TryGetValue<int>(out var i) && Array.BinarySearch(roster, i) >= 0 && indices.Add(i));
    }
}
