using HellForge.Core;

namespace HellForge.LocalBackend.Multiplayer;

// The host's game sends its own mission result to every player's game. After a friend's mission this backend paid, it tells
// its own game what this player earned, over the live pipe, and the mod loader puts that in the result's place
// (native/mod-loader/mission_payout.c; docs/multiplayer-in-game.md, "Mission results in co-op").
static class OwnResults
{
    internal static async Task ShowAsync(LiveEditServer live, MissionRewardRelay.PaidMission paid, Action<string> log)
    {
        var (mission, difficulty, pay, weapons) = paid;
        var effect = MissionService.Effect(difficulty, pay);
        var shown = await live.PayoutAsync(mission, pay.XP, pay.Requisition, pay.Medals, effect, effect == 0 ? 1 : pay.Factor,
            [.. weapons.Select(weapon => (weapon.Package, weapon.Level, (long)weapon.Progress))]);
        // Received is not shown: the results screen waits 3 s for the line, and one that comes later is accepted too.
        log(shown.Ok ? $"Mission reward {mission}: the game received this player's own; modloader.log says which are shown." : $"Mission reward {mission}: the game shows the host's: {shown.Detail}.");
    }
}
