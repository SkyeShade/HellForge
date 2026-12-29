using System.Globalization;

namespace HellForge.Core;

// One amount of the pickups by its name, the path it has in a mod's rewards file (ModRewards): "pickups.forgeCredits.4".
// The player's mission-pickups.json has the same names and limits without "pickups".
public sealed record PickupValue(string Name, PickupKind Kind, int Tier)
{
    public string? Refuse(decimal value) => RewardValue.Refuse(Name, MissionPickupTable.Max(Kind), true, value);
}

public static class PickupValues
{
    public const string Group = "pickups";

    public static IReadOnlyDictionary<string, PickupValue> All { get; } =
        (from kind in Enum.GetValues<PickupKind>()
         from tier in Enumerable.Range(0, MissionPickupTable.Tiers(kind))
         select new PickupValue($"{Group}.{MissionPickupTable.Key(kind)}.{(tier + 1).ToString(CultureInfo.InvariantCulture)}", kind, tier)).ToDictionary(v => v.Name, StringComparer.Ordinal);

    public static bool Is(string name) => name.StartsWith(Group + ".", StringComparison.Ordinal);
}
