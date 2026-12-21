using HellForge.Core;

// GameGuard's files removed from an installation's copy, Steam's download of the supported build, and Steam's own game
// when that runs Easy Anti-Cheat; a live game of any other build keeps them. Every file here is synthetic.
static class GameGuardFilesTests
{
    // GameGuard's folder, its updater and its installers in a game folder.
    static void Plant(string game)
    {
        Directory.CreateDirectory(Path.Combine(game, "bin", "GameGuard"));
        Directory.CreateDirectory(Path.Combine(game, "tools"));
        File.WriteAllText(Path.Combine(game, "bin", "GameGuard", "GameMon.des"), "a module");
        File.WriteAllText(Path.Combine(game, "bin", "GameGuard", "npgl.erl"), "a log");
        File.WriteAllText(Path.Combine(game, "bin", "GameGuard.des"), "the updater");
        File.SetAttributes(Path.Combine(game, "bin", "GameGuard.des"), FileAttributes.ReadOnly);
        File.WriteAllText(Path.Combine(game, "tools", "GGSetup.exe"), "an installer");
        File.WriteAllText(Path.Combine(game, "tools", "gguninst.exe"), "an uninstaller");
        File.WriteAllText(Path.Combine(game, "tools", "other.exe"), "not GameGuard's");
    }

    public static void Register(Action<string, Action> test, Action<bool, string> check, Action<Action> reject, string root)
    {
        test("GameGuard's unused files leave the copy, Steam's download and an Easy Anti-Cheat live game, and stay in any other build", () =>
        {
            var home = Path.Combine(root, "gameguard-files");
            var install = new InstallLayout(Path.Combine(home, "HellForge"));
            var steam = Path.Combine(home, "Steam");
            var steamApps = Path.Combine(steam, "steamapps");
            var live = Path.Combine(steamApps, "common", "Helldivers 2");
            var build = SupportedBuild.Current;
            var depot = Path.Combine(steamApps, "content", "app_" + build.AppId, "depot_" + build.Depots[0].Id);
            foreach (var game in new[] { install.Game, live, depot }) Plant(game);
            Directory.CreateDirectory(Path.Combine(steamApps));
            File.WriteAllText(Path.Combine(steamApps, $"appmanifest_{LocalInstall.AppId}.acf"),
                "\"AppState\" { \"appid\" \"553850\" \"installdir\" \"Helldivers 2\" }");

            // a live game of another build that doesn't name EOS's anti-cheat (one downpatched in place) keeps GameGuard
            File.WriteAllText(Path.Combine(live, LocalInstall.Exe), "an older build");
            check(!GameGuardFiles.UsesEasyAntiCheat(live), "A build without Easy Anti-Cheat counted as one.");
            var lines = GameGuardFiles.Clean(install, steam);
            check(lines.All(l => !l.Problem), "A clean-up problem: " + string.Join(" | ", lines.Select(l => l.Text)));
            foreach (var game in new[] { install.Game, depot })
            {
                check(!GameGuardFiles.AnyIn(game), "GameGuard was left in " + game);
                check(File.Exists(Path.Combine(game, "tools", "other.exe")), "A file that isn't GameGuard's was removed from " + game);
            }
            check(GameGuardFiles.AnyIn(live) && lines.Any(l => l.Text.Contains("kept in", StringComparison.Ordinal)),
                "A live game that isn't Easy Anti-Cheat's lost GameGuard, or the log does not say it was kept.");

            // the live game as Steam has it now: Easy Anti-Cheat's build
            File.WriteAllText(Path.Combine(live, LocalInstall.Exe), "a newer build with EOS_AntiCheat_Interface in it");
            check(GameGuardFiles.UsesEasyAntiCheat(live), "The Easy Anti-Cheat build was not recognised.");
            lines = GameGuardFiles.Clean(install, steam);
            check(!GameGuardFiles.AnyIn(live) && File.Exists(Path.Combine(live, "tools", "other.exe")), "The live game's GameGuard files were not the only ones removed.");
            check(lines.Count == 1 && lines[0].Text.Contains("Easy Anti-Cheat", StringComparison.Ordinal), "The live clean-up was not logged once.");
            check(GameGuardFiles.Clean(install, steam).Count == 0, "A second clean-up found something to say.");

            // without Steam the copy is still cleaned
            Plant(install.Game);
            check(GameGuardFiles.Clean(install, null).Count == 1 && !GameGuardFiles.AnyIn(install.Game), "The copy was not cleaned without Steam.");
            check(SupportedBuild.IsUnused("bin/GameGuard/npsc.des") && SupportedBuild.IsUnused("tools/GGSetup.exe") &&
                !SupportedBuild.IsUnused("bin/GameGuardian.dll") && !SupportedBuild.IsUnused("tools/other.exe"), "The build list's unused paths changed.");
        });
    }
}
