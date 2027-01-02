using System.Collections.Immutable;
using HellForge.Core;

namespace HellForge.LocalBackend;

// The report's rows with the prices, factors and medals a mission pays by (HellForge.Core RewardTable), and the fallback's
// amounts, which no setting changes.
internal sealed record EconomyRules
{
    // D is the difficulty an operation step's row is for, 0 for a row with a price.
    internal ImmutableDictionary<long, (int X, int R, int D, int M)> Rows { get; private init; } = ImmutableDictionary<long, (int X, int R, int D, int M)>.Empty;
    // The rows in the order the game is told them; a difficulty's steps are in the order its missions are won.
    internal ImmutableArray<long> Order { get; private init; } = [];
    internal int CivilianPenalty { get; private init; }
    // The share of its XP and requisition that a lost mission pays.
    internal decimal LostShare { get; private init; }
    internal ImmutableArray<decimal> Factors { get; private init; } = [];
    internal int ObjectiveXP => 50;
    internal int RequisitionPerLevel => 200;
    internal ImmutableArray<int> DifficultyExperience { get; } = [100, 150, 200, 300, 400, 500, 650, 800, 1000, 1200, 1500, 2250];
    internal ImmutableArray<int> DifficultyMedals { get; private init; } = FallbackMedals;

    static ImmutableArray<int> FallbackMedals => [0, 2, 2, 3, 4, 5, 6, 7, 8, 9, 10, 15];

    // An outpost has a row per enemy. Five kinds of objective have a row whose amount already is the difficulty times how much
    // of it was done.
    static readonly RewardPrice CollectSamples = new(20, 100);
    static readonly (long Id, RewardKind? Kind)[] Priced =
    [
        // Rescue is Retrieve Essential Personnel, and Repel Invasion is the Terminid Control System's missions too. The row without
        // a kind is Collect Samples, a mission not known to be offered: no setting has its price.
        (0xBDA0B0B3L, RewardKind.RepelInvasion), (0xB7177842L, RewardKind.Eradicate), (0x154BD1BCL, RewardKind.SearchAndDestroy),
        (0x2C079C4AL, RewardKind.Rescue), (0xF6CA6BFCL, null),
        (1449100876L, RewardKind.TimeLeft), (3973473708L, RewardKind.DiverExtracted), (889185878L, RewardKind.MainObjective), (1748229498L, RewardKind.SideObjective),
        // The game's mission_badge_kill_hive_lord, reported once.
        (0xADDD8C40L, RewardKind.HiveLord),
        (1595769879L, RewardKind.SmallOutpost), (2701252726L, RewardKind.MediumOutpost), (4283980414L, RewardKind.LargeOutpost), (185689788L, RewardKind.MegaOutpost),
        (1150782017L, RewardKind.SmallOutpost), (1497655096L, RewardKind.MediumOutpost), (3900407341L, RewardKind.LargeOutpost), (396353427L, RewardKind.MegaOutpost),
        (2984854125L, RewardKind.SmallOutpost), (106414693L, RewardKind.MediumOutpost), (3412826211L, RewardKind.LargeOutpost), (1265668144L, RewardKind.MegaOutpost)
    ];

    // The rows of an operation's steps, by difficulty from 1.
    static readonly long[][] Steps =
    [
        [792703122L], [201763195L], [3661601579L, 64984334L], [137631288L, 1382575844L], [1495751876L, 280848384L, 2320144617L],
        [4142807363L, 1028127799L, 1923384995L], [1376484766L, 283480591L, 1945945030L], [1265652808L, 658544424L, 2283307406L],
        [1039359204L, 3053361929L, 3532218295L], [2328168609L, 1544112617L, 3041491160L], [1685923544L, 2814129186L, 2995790519L]
    ];

    // The live game's values. Static fields are set in the order they are written, so this comes after the rows it reads.
    internal static EconomyRules Hmo5 { get; } = From(new RewardTable());

    internal static EconomyRules From(RewardTable table)
    {
        var rows = ImmutableDictionary.CreateBuilder<long, (int X, int R, int D, int M)>();
        foreach (var (id, kind) in Priced)
        {
            var price = kind is { } known ? table.Price(known) : CollectSamples;
            rows[id] = (price.Experience, price.Requisition, 0, 0);
        }
        var medals = FallbackMedals.ToBuilder();
        for (var level = 1; level <= Steps.Length; level++)
        {
            for (var step = 1; step <= Steps[level - 1].Length; step++) rows[Steps[level - 1][step - 1]] = (0, 0, level, table.Medals(level, step));
            // A win whose report names no step pays a changed difficulty's first one.
            if (table.ChangesMedals(level)) medals[level] = table.Medals(level, 1);
        }
        return new()
        {
            Rows = rows.ToImmutable(), Order = [.. Priced.Select(row => row.Id), .. Steps.SelectMany(ids => ids)],
            CivilianPenalty = table.KillPenalty, LostShare = table.LostPercent / 100m, DifficultyMedals = medals.ToImmutable(),
            Factors = [0m, .. Enumerable.Range(1, Steps.Length).Select(table.Multiplier)]
        };
    }
}
