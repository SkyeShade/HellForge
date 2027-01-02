using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.Core;

namespace HellForge.LocalBackend;

// The client prices its tally from RewardEntries before it reads the final balances.
// Generate both from local rules. A reported badge supplies units, never a price or a wallet ID.
internal static class MissionBadges
{
    const uint Main = 0x34FFE656, Side = 0x6833DD7A, Time = 0x565F864C, Extracted = 0xECD665AC;
    const uint Civilian = 0x8229B00E, HiveLord = 0xADDD8C40;
    static readonly double[] Factors = [1, 1, 1.25, 1.5, 1.75, 2, 2.5, 3, 3.5, 4];
    static readonly Dictionary<uint, Price> Prices = BuildPrices();

    readonly record struct Price(string Key, int Xp, int Req, int Limit, bool Scaled = false);
    internal readonly record struct Total(long Xp, long Req, int Difficulty, int MedalPosition, int Civilians, int CivilianCost, double Factor);

    static Dictionary<uint, Price> BuildPrices()
    {
        var prices = new Dictionary<uint, Price>
        {
            [Main] = new("main", 100, 500, 1), [Side] = new("side", 50, 200, 20),
            [Time] = new("time", 1, 4, 100), [Extracted] = new("extracted", 20, 50, 4),
            [Civilian] = new("civilian", 0, -25, 10000), [HiveLord] = new("hive", 222, 0, 1),
            [0xB7177842] = new("eradicate", 20, 100, 10, true), [0xF6CA6BFC] = new("collect", 100, 500, 10, true),
        };
        prices.Add(0x154BD1BC, new("spawners", 25, 125, 10, true));
        prices.Add(0xBDA0B0B3, new("horde", 25, 125, 10, true));
        prices.Add(0x2C079C4A, new("rescue", 25, 125, 10, true));
        void Outpost(string key, int xp, int req, params uint[] ids)
        {
            foreach (var id in ids) prices.Add(id, new(key, xp, req, 32));
        }
        Outpost("light", 5, 50, 0x44978A41, 0x5F1D8417, 0xB1E9426D);
        Outpost("medium", 10, 100, 0x59446738, 0xA101D876, 0x0657C265);
        Outpost("heavy", 20, 150, 0xE87B7E2D, 0xFF585A7E, 0xCB6B9863);
        Outpost("stronghold", 40, 200, 0x179FDF93, 0x0B1166BC, 0x4B709030);
        return prices;
    }

    static uint Operation(int level, int position) =>
        EngineHash.Id32(FormattableString.Invariant($"mission_badge_operation_default_cr{level}_mission{position}"));

    internal static int Medals(int level, int position) => position switch
    {
        1 => level == 2 ? 2 : Math.Max(1, level - 1),
        2 when level >= 2 => level + (level >= 8 ? 2 : 1),
        3 when level >= 4 => level switch { 4 => 6, <= 7 => level + 3, 8 => 12, _ => level + 5 },
        _ => 0
    };

    internal static long WinMedals(int level, int position, JsonElement operation)
    {
        var stock = Medals(level, position);
        if (stock == 0) return 0;
        return MissionRewardRules.Number(operation, FormattableString.Invariant($"medals_{position}")) ?? (long)stock;
    }

    internal static long Card(int level, int missions, JsonElement operation)
    {
        if (level is >= 1 and <= 10 && missions is >= 1 and <= 3 && Medals(level, missions) > 0)
            return Math.Min(uint.MaxValue, Enumerable.Range(1, missions).Sum(position => WinMedals(level, position, operation)));
        return MissionService.Rewards.Medals(level) * Math.Max(1, missions);
    }

    static JsonObject Modifier(int level, double factor)
    {
        var id = EngineHash.Id32(FormattableString.Invariant($"mission_multiplier_difficulty_{level:00}"));
        return new() { ["id32"] = id, ["factor"] = factor, ["influenceFactor"] = factor };
    }

    static JsonObject Entry(uint id, int xp, int amount, uint mixId)
    {
        var items = new JsonArray();
        if (amount != 0) items.Add((JsonNode)new JsonObject { ["mixId"] = mixId, ["amount"] = amount });
        return new() { ["id32"] = id, ["amount"] = 0, ["influence"] = xp, ["itemRewards"] = items };
    }

    // Operation Status has three win slots. Record each actual credit inside the operation transaction.
    // Unplayed slots preview the base only. An older save may have wins without recorded amounts.
    internal static byte[]? Status(MissionRewardOperations.Mission mission, int position, JsonObject history,
        JsonElement settings, long credited)
    {
        var level = mission.Operation.Difficulty;
        if (level is < 1 or > 10 || position is < 1 or > 3 || !Guid.TryParseExact(mission.Id, "D", out _)) return null;
        history[$"creditedMedals{position}"] = credited;
        byte[] card = new byte[64];
        "HFM1"u8.CopyTo(card);
        System.Text.Encoding.ASCII.GetBytes(mission.Id, card.AsSpan(4, 36));
        for (int slot = 1; slot <= 3 && Medals(level, slot) > 0; ++slot)
        {
            long amount;
            if (slot > position) amount = WinMedals(level, slot, settings);
            else if (history[$"creditedMedals{slot}"] is not JsonValue saved || !saved.TryGetValue<long>(out amount)) continue;
            if (amount is < 0 or > uint.MaxValue) continue;
            var pair = card.AsSpan(40 + (slot - 1) * 8);
            System.Buffers.Binary.BinaryPrimitives.WriteUInt32LittleEndian(pair, Operation(level, slot));
            System.Buffers.Binary.BinaryPrimitives.WriteUInt32LittleEndian(pair[4..], (uint)amount);
        }
        return card;
    }

    internal static JsonElement Startup()
    {
        var badges = new JsonArray();
        var factors = new JsonArray();
        foreach (var (id, price) in Prices)
            badges.Add((JsonNode)Entry(id, price.Xp, price.Req, MissionService.RequisitionMixId));
        for (var level = 1; level <= Factors.Length; level++)
        {
            factors.Add((JsonNode)Modifier(level, Factors[level - 1]));
            for (var position = 1; position <= 3; position++)
                if (Medals(level, position) is > 0 and var medals)
                    badges.Add((JsonNode)Entry(Operation(level, position), 0, medals, MissionService.MedalRewardMixId));
        }
        JsonNode table = new JsonObject { ["badges"] = badges, ["multipliers"] = factors };
        return JsonSerializer.SerializeToElement(table, BackendJson.Default.JsonNode);
    }

    static bool Read(JsonElement row, out uint id, out decimal count)
    {
        id = 0;
        count = 0;
        return row.ValueKind == JsonValueKind.Object && row.TryGetProperty("id32", out var key) && key.ValueKind == JsonValueKind.Number &&
            key.TryGetUInt32(out id) && row.TryGetProperty("amount", out var value) && value.ValueKind == JsonValueKind.Number &&
            value.TryGetDecimal(out count) && count > 0;
    }

    static int Position(int level, uint id)
    {
        for (var n = 1; n <= 3; n++)
            if (id == Operation(level, n)) return n;
        return 0;
    }

    static void AddUnits(Dictionary<uint, decimal> units, int level, uint id, Price price, decimal count)
    {
        // Custom objectives already include difficulty in their progress. A main chain pays once.
        var limit = price.Scaled ? level : price.Limit;
        if (count > limit || (id != Main && id != Side && !price.Scaled && count != decimal.Truncate(count))) return;
        units[id] = Math.Min(limit, units.GetValueOrDefault(id) + count);
    }

    // An exact edit replaces only its verified units. Keep fractional progress and unrelated badges at their own rates.
    internal readonly record struct ObjectiveEdits(int? Primary, uint? Xp, uint? Req,
        MissionObjectiveReport.SideExperience SideXp, MissionObjectiveReport.SideExperience SideReq)
    {
        public decimal Value(uint id, decimal count, long rate, bool slips)
        {
            if (id == Main && Primary > 0 && count == 1 && (slips ? Req : Xp) is uint exact) return exact;
            var side = slips ? SideReq : SideXp;
            if (id == Side && side.Count <= count) return side.Amount + (count - side.Count) * rate;
            return count * rate;
        }
    }

    internal static Total? Calculate(JsonElement body, int level, bool success, JsonElement settings, ObjectiveEdits edits)
    {
        if (level < 1 || level > Factors.Length || body.ValueKind != JsonValueKind.Object ||
            !body.TryGetProperty("badges", out var rows) || rows.ValueKind != JsonValueKind.Array) return null;
        var units = new Dictionary<uint, decimal>();
        var position = 0;
        foreach (var row in rows.EnumerateArray())
        {
            if (!Read(row, out var id, out var count)) continue;
            if (Prices.TryGetValue(id, out var price))
                AddUnits(units, level, id, price, count);
            else if (success && count == 1 && Position(level, id) is > 0 and var n)
                position = n;
        }
        if (!success || !units.ContainsKey(Extracted)) units.Remove(Time);
        return Settle(units, level, position, settings, edits);
    }

    static Total Settle(Dictionary<uint, decimal> units, int level, int position, JsonElement settings, ObjectiveEdits edits)
    {
        var percent = MissionRewardRules.Number(settings, "reward_percent");
        var scale = percent is <= 10000 ? percent.Value / 100m : (decimal)Factors[level - 1];
        var cost = MissionRewardRules.Number(settings, "civilian_cost");
        var penalty = cost is <= int.MaxValue ? (int)cost.Value : -Prices[Civilian].Req;
        var civilians = (int)units.GetValueOrDefault(Civilian);
        decimal xp = 0, req = -(decimal)penalty * civilians;
        foreach (var (id, count) in units)
        {
            if (id == Civilian) continue;
            var price = Prices[id];
            var key = price.Key;
            xp += edits.Value(id, count, MissionRewardRules.Number(settings, key + "_xp") ?? (long)price.Xp, false);
            req += edits.Value(id, count, MissionRewardRules.Number(settings, key + "_req") ?? (long)price.Req, true);
        }
        return new((long)Math.Min(uint.MaxValue, xp * scale), (long)Math.Clamp(req * scale, 0, uint.MaxValue),
            level, position, civilians, penalty, (double)scale);
    }

    internal static void Present(JsonObject reply, Total total)
    {
        reply["multipliers"] = new JsonArray((JsonNode)Modifier(total.Difficulty, total.Factor));
        if (total.Civilians == 0 || total.CivilianCost == 0) return;
        var penalty = Entry(Civilian, 0, -total.CivilianCost, MissionService.RequisitionMixId);
        penalty["amount"] = total.Civilians;
        penalty["relatedId32s"] = new JsonArray();
        reply["badges"] = new JsonArray((JsonNode)penalty);
    }
}
