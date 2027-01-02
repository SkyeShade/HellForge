using System.Globalization;

namespace HellForge.Core;

// One value of the mission rewards by its name, the path it has in a file: "prices.timeLeft.experience", "multipliers.11",
// "medals.11.3", "killPenalty". A mod's rewards file (ModRewards) and the player's mission-rewards.json use the same names
// and limits in their "rewards".
public sealed record RewardValue(string Name, decimal Max, bool Whole, Action<RewardTable, decimal> Set)
{
    // Why a number cannot be this value, or null when it can.
    public string? Refuse(decimal value) => Refuse(Name, Max, Whole, value);

    internal static string? Refuse(string name, decimal max, bool whole, decimal value) =>
        value < 0 || value > max || whole && value != decimal.Truncate(value)
            ? $"\"{name}\" is a {(whole ? "whole number" : "number")} from 0 to {max.ToString(CultureInfo.InvariantCulture)}" : null;
}

public static class RewardValues
{
    public static IReadOnlyDictionary<string, RewardValue> All { get; } = Every().ToDictionary(v => v.Name, StringComparer.Ordinal);

    static IEnumerable<RewardValue> Every()
    {
        foreach (var kind in Enum.GetValues<RewardKind>())
        {
            var price = "prices." + RewardTable.PriceName(kind);
            yield return new(price + ".experience", RewardTable.MaxPrice, true, (table, v) => table.SetPrice(kind, (int)v, table.Price(kind).Requisition));
            yield return new(price + ".requisition", RewardTable.MaxPrice, true, (table, v) => table.SetPrice(kind, table.Price(kind).Experience, (int)v));
        }
        yield return new("killPenalty", RewardTable.MaxKillPenalty, true, (table, v) => table.KillPenalty = (int)v);
        yield return new("lostMissionPercent", RewardTable.MaxLostPercent, true, (table, v) => table.LostPercent = (int)v);
        for (var d = MissionRewardSettings.FirstDifficulty; d <= MissionRewardSettings.LastDifficulty; d++)
        {
            var level = d;
            yield return new("multipliers." + Text(level), RewardTable.MaxMultiplier, false, (table, v) => table.SetMultiplier(level, v));
            for (var m = 1; m <= RewardTable.Missions(level); m++)
            {
                var mission = m;
                yield return new($"medals.{Text(level)}.{Text(mission)}", MissionRewardSettings.MaxMedals, true, (table, v) => table.SetMedals(level, mission, (int)v));
            }
        }
    }

    static string Text(int number) => number.ToString(CultureInfo.InvariantCulture);

    // The names one step under a path ("" for the top), in order; none when the path is not one, or is a value's.
    public static IReadOnlyList<string> Under(string path)
    {
        var start = path.Length == 0 ? "" : path + ".";
        return [.. All.Keys.Where(name => name.StartsWith(start, StringComparison.Ordinal)).Select(name => name[start.Length..].Split('.')[0]).Distinct()];
    }
}
