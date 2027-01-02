using System.Text.Json;

namespace HellForge.LocalBackend;

// Wire identities and operation difficulty stay independent of reward amounts.
internal static class MissionRows
{
    internal sealed record Parsed(Dictionary<long, decimal> Counts, long Casualties, long? Step);

    static int Level(long id) => id switch
    {
        0xBDA0B0B3L or 0xB7177842L or 0x154BD1BCL or 0x2C079C4AL => 0,
        0xF6CA6BFCL or 1449100876L or 3973473708L or 889185878L => 0,
        1748229498L or 1595769879L or 2701252726L or 4283980414L => 0,
        185689788L or 1150782017L or 1497655096L or 3900407341L => 0,
        396353427L or 2984854125L or 106414693L or 3412826211L => 0,
        1265668144L or HiveLordKilled => 0,
        792703122L => 1,
        201763195L => 2,
        3661601579L or 64984334L => 3,
        137631288L or 1382575844L => 4,
        1495751876L or 280848384L or 2320144617L => 5,
        4142807363L or 1028127799L or 1923384995L => 6,
        1376484766L or 283480591L or 1945945030L => 7,
        1265652808L or 658544424L or 2283307406L => 8,
        1039359204L or 3053361929L or 3532218295L => 9,
        2328168609L or 1544112617L or 3041491160L => 10,
        1685923544L or 2814129186L or 2995790519L => 11,
        _ => -1
    };

    internal static bool Known(long id) => id == CivilianKilled || Level(id) >= 0;

    internal const long CivilianKilled = 0x8229B00EL;
    // The game reports this row once, with an amount of 1.
    const long HiveLordKilled = 0xADDD8C40L;
    internal static bool Special(long id) => id is 0xBDA0B0B3L or 0xB7177842L or 0x154BD1BCL or 0x2C079C4AL or 0xF6CA6BFCL;

    // Accept a single unambiguous operation step independently of XP and requisition.
    // Unknown facts are not prices. Never take amounts of currency from the network.
    // A won mission always has rows that pay, so one without any is not usable; a lost one may have done nothing.
    internal static Parsed? Parse(string? rows, int difficulty, bool success = true)
    {
        if (rows == null || rows.Length > 8192 || difficulty is < 1 or > 11) return null;
        try
        {
            using var doc = JsonDocument.Parse(rows);
            var array = doc.RootElement;
            if (array.ValueKind != JsonValueKind.Array || array.GetArrayLength() > 64) return null;
            return Collect(array, difficulty) is var parsed && (!success || parsed.Counts.Count > 0 || parsed.Step != null) ? parsed : null;
        }
        catch (JsonException) { return null; }
    }

    static bool ReadBadge(JsonElement row, out long key, out decimal value)
    {
        key = 0;
        value = 0;
        return row.ValueKind == JsonValueKind.Object && row.TryGetProperty("id32", out var id) &&
            id.ValueKind == JsonValueKind.Number && id.TryGetInt64(out key) &&
            row.TryGetProperty("amount", out var amount) && amount.ValueKind == JsonValueKind.Number &&
            amount.TryGetDecimal(out value) && value > 0 &&
            (key == CivilianKilled ? decimal.Truncate(value) == value : value <= 100);
    }

    static bool ValidCount(long key, decimal value, int difficulty)
    {
        if (Special(key)) return value <= difficulty;
        if (key == 3973473708L && value > 4 || key is 889185878L or HiveLordKilled && value != 1) return false;
        return key is 1748229498L or 1449100876L || decimal.Truncate(value) == value;
    }

    static Parsed Collect(JsonElement array, int difficulty)
    {
        var seen = new Dictionary<long, decimal>();
        var steps = new HashSet<long>();
        long casualties = 0;
        foreach (var row in array.EnumerateArray())
        {
            if (!ReadBadge(row, out var key, out var value)) continue;
            if (key == CivilianKilled)
            {
                // Any count is charged: dropping a high one would cancel the penalty. The limit only keeps the sum in range.
                casualties = Math.Max(casualties, (long)Math.Min(value, int.MaxValue));
                continue;
            }
            AddBadge(key, value, difficulty, seen, steps);
        }
        return new(seen, casualties, steps.Count == 1 ? steps.Single() : null);
    }

    static void AddBadge(long key, decimal value, int difficulty, Dictionary<long, decimal> seen, HashSet<long> steps)
    {
        var level = Level(key);
        if (level < 0) return;
        if (level > 0)
        {
            if (value == 1 && difficulty == level) steps.Add(key);
            return;
        }
        // Each badge is cumulative. Conflicting counts pay the smallest valid claim.
        if (ValidCount(key, value, difficulty))
            seen[key] = Math.Min(value, seen.GetValueOrDefault(key, value));
    }
}
