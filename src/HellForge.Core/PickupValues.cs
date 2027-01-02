using System.Globalization;

namespace HellForge.Core;

// One amount of the pickups by its name, the path it has in a mod's rewards file (ModRewards): "pickups.forgeCredits.4",
// "pickups.highValue.rare". The player's mission-pickups.json has the same names and limits without "pickups".
public sealed record PickupValue(string Name, int Max, Action<MissionPickupTable, int> Set)
{
    public string? Refuse(decimal value) => RewardValue.Refuse(Name, Max, true, value);
}

public static class PickupValues
{
    public const string Group = "pickups";

    public static IReadOnlyDictionary<string, PickupValue> All { get; } = Every().ToDictionary(v => v.Name, StringComparer.Ordinal);

    static IEnumerable<PickupValue> Every()
    {
        foreach (var kind in Enum.GetValues<PickupKind>())
            foreach (var tier in Enumerable.Range(0, MissionPickupTable.Tiers(kind)))
                yield return new($"{Group}.{MissionPickupTable.Key(kind)}.{(tier + 1).ToString(CultureInfo.InvariantCulture)}", MissionPickupTable.Max(kind),
                    (table, amount) => table.Set(kind, tier, amount));
        foreach (var kind in Enum.GetValues<SampleKind>())
            yield return new($"{Group}.{MissionPickupTable.HighValue}.{MissionPickupTable.SampleKey(kind)}", MissionPickupTable.MaxSamples(kind),
                (table, amount) => table.SetSamples(kind, amount));
    }

    public static bool Is(string name) => name.StartsWith(Group + ".", StringComparison.Ordinal);

    // The names one step under a path ("pickups", "pickups.medals"), in order.
    public static IReadOnlyList<string> Under(string path) =>
        [.. All.Keys.Where(name => name.StartsWith(path + ".", StringComparison.Ordinal)).Select(name => name[(path.Length + 1)..].Split('.')[0]).Distinct()];
}
