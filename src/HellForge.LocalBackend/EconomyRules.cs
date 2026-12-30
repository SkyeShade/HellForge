using System.Collections.Immutable;

namespace HellForge.LocalBackend;

internal sealed record EconomyRules
{
    internal static EconomyRules Hmo5 { get; } = new();
    internal ImmutableDictionary<long, (int X, int R, int D, int M)> Rows { get; init; }
    internal ImmutableArray<long> Order { get; }
    internal int CivilianPenalty { get; init; } = 25;
    internal int ObjectiveXP { get; init; } = 50;
    internal int RequisitionPerLevel { get; init; } = 200;

    private EconomyRules()
    {
        var rows = Defaults();
        // Keep the fixture order and operation step order independent of the hash table.
        Order = [.. rows.Keys];
        Rows = rows.ToImmutableDictionary();
    }

    internal ImmutableArray<int> DifficultyExperience { get; init; } = [100, 150, 200, 300, 400, 500, 650, 800, 1000, 1200, 1500, 2250];
    internal ImmutableArray<int> DifficultyMedals { get; init; } = [0, 2, 2, 3, 4, 5, 6, 7, 8, 9, 10, 15];
    internal ImmutableArray<decimal> Factors { get; init; } = [0m,1m,1m,1.25m,1.5m,1.75m,2m,2.5m,3m,3.5m,4m,6m];
    static Dictionary<long, (int X, int R, int D, int M)> Defaults() => new()
    {
        // A special objective's amount is the difficulty times how much of it was done, so these are prices for a level.
        // From live missions: the Terminid Control System's (0xBDA0B0B3, also Repel Invasion Fleet's), Exterminate's (0xB7177842),
        // a blitz's (0x154BD1BC) and Retrieve Essential Personnel's (0x2C079C4A). The last one (Collect Samples) is provisional.
        [0xBDA0B0B3L] = (25,125,0,0),
        [0xB7177842L] = (20,100,0,0),
        [0x154BD1BCL] = (25,125,0,0),
        [0x2C079C4AL] = (25,125,0,0),
        [0xF6CA6BFCL] = (20,100,0,0),
        [1449100876L] = (1,4,0,0),
        [3973473708L] = (20,50,0,0),
        [889185878L] = (100,500,0,0),
        [1748229498L] = (50,200,0,0),
        // A killed Hive Lord: the game's mission_badge_kill_hive_lord. The live game gives XP for it and no requisition.
        [0xADDD8C40L] = (222,0,0,0),
        [1595769879L] = (5,50,0,0),
        [2701252726L] = (10,100,0,0),
        [4283980414L] = (20,150,0,0),
        [185689788L] = (40,200,0,0),
        [1150782017L] = (5,50,0,0),
        [1497655096L] = (10,100,0,0),
        [3900407341L] = (20,150,0,0),
        [396353427L] = (40,200,0,0),
        [2984854125L] = (5,50,0,0),
        [106414693L] = (10,100,0,0),
        [3412826211L] = (20,150,0,0),
        [1265668144L] = (40,200,0,0),
        [792703122L] = (0,0,1,1),
        [201763195L] = (0,0,2,2),
        [3661601579L] = (0,0,3,2),
        [64984334L] = (0,0,3,4),
        [137631288L] = (0,0,4,3),
        [1382575844L] = (0,0,4,5),
        [1495751876L] = (0,0,5,4),
        [280848384L] = (0,0,5,6),
        [2320144617L] = (0,0,5,8),
        [4142807363L] = (0,0,6,5),
        [1028127799L] = (0,0,6,7),
        [1923384995L] = (0,0,6,9),
        [1376484766L] = (0,0,7,6),
        [283480591L] = (0,0,7,8),
        [1945945030L] = (0,0,7,10),
        [1265652808L] = (0,0,8,7),
        [658544424L] = (0,0,8,10),
        [2283307406L] = (0,0,8,12),
        [1039359204L] = (0,0,9,8),
        [3053361929L] = (0,0,9,11),
        [3532218295L] = (0,0,9,14),
        [2328168609L] = (0,0,10,9),
        [1544112617L] = (0,0,10,12),
        [3041491160L] = (0,0,10,15),
        // Level 11 is a mod's, so its medals and factor are HellForge's own: its missions are longer than level 10's.
        [1685923544L] = (0,0,11,14),
        [2814129186L] = (0,0,11,17),
        [2995790519L] = (0,0,11,20),
    };
}
