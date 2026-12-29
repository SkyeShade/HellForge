using System.Text.Json;
using HellForge.Core;

namespace HellForge.LocalBackend;

internal static class MissionEconomy
{
    internal readonly record struct Facts(string? Rows, int Difficulty, bool Success, int Objectives);
    internal readonly record struct Payout(long XP, long Requisition, long Medals, bool HasPrices, bool HasStep, decimal Factor);

    internal static Payout Calculate(Facts facts) =>
        Calculate(facts, EconomyRules.Hmo5);

    internal static Payout Calculate(Facts facts, EconomyRules rules)
    {
        var (rows, difficulty, success, objectives) = facts;
        if (!success) return Lost(rows, difficulty, objectives, rules);
        var prices = PriceRows(rows, difficulty, rules);
        return new Payout(
            prices?.XP ?? Experience(difficulty, success, objectives, rules),
            prices?.R ?? Requisition(difficulty, rules),
            prices?.Medals ?? Medals(difficulty, rules),
            prices?.XP != null, prices?.Medals != null,
            prices?.XP != null ? rules.Factors[difficulty] : 1m);
    }

    // A lost mission pays its share for what the squad did and no medals: a report that lists nothing done pays nothing.
    // Without a usable report it pays the fallback's share.
    static Payout Lost(string? rows, int difficulty, int objectives, EconomyRules rules)
    {
        if (MissionRows.Parse(rows, difficulty, success: false) is not { } done)
            return new(Experience(difficulty, false, objectives, rules), 0, 0, false, false, 1m);
        // The share is part of the factor the results screen is told, so its sum is what was paid.
        var factor = rules.Factors[difficulty] * rules.LostShare;
        return new(Experience(done, factor, rules), Requisition(done, factor, rules), 0, true, false, factor);
    }

    // Each row's price; Step marks an operation step's, whose medals can be 0.
    internal static IEnumerable<(long Id, int XP, int R, int Medals, bool Step)> Entries(EconomyRules rules)
    {
        foreach (var id in rules.Order)
        {
            var rule = rules.Rows[id];
            yield return (id, rule.X, rule.R, rule.M, rule.D > 0);
        }
        // The game shows the penalty, in the mission and on the results screen, only for a price below zero.
        if (rules.CivilianPenalty > 0) yield return (CivilianKilled, 0, -rules.CivilianPenalty, 0, false);
    }

    // Steps are one-based. Missing or unsupported steps use the same fallback as a win without badges.
    internal static long ForecastStep(int difficulty, int step, EconomyRules rules)
    {
        if (step > 0)
            foreach (var id in rules.Order)
            {
                var row = rules.Rows[id];
                if (row.D == difficulty && --step == 0) return row.M;
            }
        return Medals(difficulty, rules);
    }

    internal static long Forecast(int difficulty, int missions, EconomyRules rules)
    {
        var count = Math.Max(1, missions);
        var total = Medals(difficulty, rules) * count;
        for (int step = 1; step <= Math.Min(count, 3); step++)
            total += ForecastStep(difficulty, step, rules) - Medals(difficulty, rules);
        return total;
    }

    internal static bool Known(long id) => id == CivilianKilled || EconomyRules.Hmo5.Rows.ContainsKey(id);

    internal const long CivilianKilled = 0x8229B00EL;

    // Accept a single unambiguous operation step independently of XP and requisition.
    // Unknown facts are not prices. Never take amounts of currency from the network.
    internal static (long? XP, long? R, long? Medals)? PriceRows(string? rows, int difficulty) =>
        PriceRows(rows, difficulty, EconomyRules.Hmo5);

    internal static (long? XP, long? R, long? Medals)? PriceRows(string? rows, int difficulty, EconomyRules rules)
    {
        if (MissionRows.Parse(rows, difficulty) is not { } done) return null;
        var (priced, factor) = (done.Counts.Count > 0, rules.Factors[difficulty]);
        return (priced ? Experience(done, factor, rules) : null, priced ? Requisition(done, factor, rules) : null, done.Step is long key ? rules.Rows[key].M : null);
    }

    static long Experience(MissionRows.Parsed done, decimal factor, EconomyRules rules) =>
        Whole(done.Counts.Sum(row => rules.Rows[row.Key].X * row.Value) * factor, MissionRewardSettings.MaxExperience);

    // Casualties are deducted before difficulty scaling, never against pickups or saved balance. The results screen's sum is
    // the same one (native/mod-loader/results_scale.c).
    static long Requisition(MissionRows.Parsed done, decimal factor, EconomyRules rules) =>
        Whole(Math.Max(0m, done.Counts.Sum(row => rules.Rows[row.Key].R * row.Value) - (decimal)rules.CivilianPenalty * done.Casualties) * factor, MissionRewardSettings.MaxRequisition);

    // The live game rounds a half to the even number: 150.5 pays 150, and 205.5 pays 206.
    static long Whole(decimal amount, long most) => (long)Math.Min(decimal.Round(amount, 0, MidpointRounding.ToEven), most);

    internal static long Experience(int difficulty, bool success, int objectives) =>
        Experience(difficulty, success, objectives, EconomyRules.Hmo5);

    internal static long Experience(int difficulty, bool success, int objectives, EconomyRules rules)
    {
        var base_ = rules.DifficultyExperience[Math.Clamp(difficulty, 0, rules.DifficultyExperience.Length - 1)];
        return (success ? base_ : base_ / 2) + (long)rules.ObjectiveXP * Math.Clamp(objectives, 0, 20);
    }

    // Level 11 is a mod's (native/mod-loader/difficulty.c, HfDifficulty).
    internal static long Requisition(int difficulty) =>
        Requisition(difficulty, EconomyRules.Hmo5);

    internal static long Requisition(int difficulty, EconomyRules rules) => (long)rules.RequisitionPerLevel * Math.Clamp(difficulty, 1, 11);

    // A won mission's medals.
    internal static long Medals(int difficulty) =>
        Medals(difficulty, EconomyRules.Hmo5);

    internal static long Medals(int difficulty, EconomyRules rules) => rules.DifficultyMedals[Math.Clamp(difficulty, 1, rules.DifficultyMedals.Length - 1)];
}
