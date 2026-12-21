using System.Text;

namespace HellForge.Core;

// GameGuard, the anti-cheat the supported build shipped with. HellForge's copy never runs it (a session is offline and
// freezes the game before it would start), and the live game has used Easy Anti-Cheat since, so its files are only
// weight that a failed start could still run, or another anti-cheat could object to. They turn up in three places:
// copies set up before HellForge left them out, Steam's download of the supported build (download_depot fetches the
// whole depot), and Steam's own HELLDIVERS 2 once it ran an older build, since Steam never removes files it doesn't
// list. Clean removes them from all three, before each session and when the launcher starts (so right after an update).
public static class GameGuardFiles
{
    // Relative to a game folder; a folder ends in '/'. The modules update themselves, so Steam's validation finds them
    // changed (2026-10-14), and the installers only put them back.
    public static readonly IReadOnlyList<string> Paths = ["bin/GameGuard/", "bin/GameGuard.des", "tools/GGSetup.exe", "tools/gguninst.exe"];

    public static bool IsGameGuard(string path) =>
        Paths.Any(p => p.EndsWith('/') ? path.StartsWith(p, StringComparison.Ordinal) : path == p);

    // Text only Easy Anti-Cheat's builds of the game have in their executable (the EOS SDK's anti-cheat interface). The
    // supported build's executable has none, and neither GameGuard nor its files are named in either build's.
    static readonly byte[] EasyAntiCheatMark = Encoding.ASCII.GetBytes("EOS_AntiCheat");

    // A live game that runs Easy Anti-Cheat, not GameGuard: its executable is not the supported build's and names EOS's
    // anti-cheat. Anything else (a game downpatched in place, an unknown build) keeps its GameGuard files.
    public static bool UsesEasyAntiCheat(string game)
    {
        var exe = Path.Combine(game, LocalInstall.Exe);
        if (!File.Exists(exe)) return false;
        var bytes = File.ReadAllBytes(exe);
        return !Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(bytes)).Equals(SupportedBuild.Current.ExeSha256, StringComparison.OrdinalIgnoreCase) &&
            bytes.AsSpan().IndexOf(EasyAntiCheatMark) >= 0;
    }

    public static bool AnyIn(string game) => Paths.Any(p => Exists(Path.Combine(game, p)));

    static bool Exists(string path) => path.EndsWith('/') ? Directory.Exists(path) : File.Exists(path);

    // Removes them from a game folder, never through a link; returns the paths removed. A path that cannot be removed is
    // reported to failed and the rest are still tried.
    public static IReadOnlyList<string> RemoveFrom(string game, Action<string, Exception> failed)
    {
        var removed = new List<string>();
        foreach (var relative in Paths)
        {
            var path = Path.Combine(game, relative.TrimEnd('/'));
            if (!Exists(Path.Combine(game, relative))) continue;
            try
            {
                path = LocalInstall.NoLinks(path, game);
                if (relative.EndsWith('/')) Directory.Delete(path, recursive: true);
                else
                {
                    File.SetAttributes(path, FileAttributes.Normal);
                    File.Delete(path);
                }
                removed.Add(path);
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException)
            {
                failed(path, error);
            }
        }
        return removed;
    }

    // A line for the log; Problem: something could not be removed or checked.
    public sealed record Line(string Text, bool Problem);

    // The installation's copy, Steam's download of the supported build, and Steam's own HELLDIVERS 2 when it runs Easy
    // Anti-Cheat. Returns what to log: each place cleaned, and each path that could not be removed.
    public static List<Line> Clean(InstallLayout install, string? steamRoot)
    {
        var lines = new List<Line>();
        void Failed(string path, Exception error) => lines.Add(new($"GameGuard: {path} could not be removed ({error.Message}).", true));
        void Removed(string where, IReadOnlyList<string> paths)
        {
            if (paths.Count > 0) lines.Add(new($"GameGuard: removed from {where} (unused): {string.Join(", ", paths)}", false));
        }
        Removed("the game copy", RemoveFrom(install.Game, Failed));
        if (steamRoot == null) return lines;
        try { CleanSteam(steamRoot, lines, Removed, Failed); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or ArgumentException or NotSupportedException)
        {
            lines.Add(new("GameGuard: Steam's folders were not checked: " + error.Message, true));
        }
        return lines;
    }

    // Steam's download of the supported build (every library's), and each library's HELLDIVERS 2 that runs Easy Anti-Cheat.
    static void CleanSteam(string steamRoot, List<Line> lines, Action<string, IReadOnlyList<string>> removed, Action<string, Exception> failed)
    {
        var build = SupportedBuild.Current;
        foreach (var app in SteamDepotDownload.ContentFolders(steamRoot, build))
            foreach (var depot in build.Depots)
                if (Path.Combine(app, "depot_" + depot.Id) is var folder && AnyIn(folder))
                    removed("Steam's download of the game", RemoveFrom(folder, failed));
        foreach (var manifest in LocalInstall.FindManifests(steamRoot))
            if (Path.Combine(Path.GetDirectoryName(manifest)!, "common", "Helldivers 2") is var live && AnyIn(live))
            {
                if (UsesEasyAntiCheat(live)) removed("Steam's HELLDIVERS 2, which uses Easy Anti-Cheat", RemoveFrom(live, failed));
                else lines.Add(new($"GameGuard: kept in {live}: its game is not an Easy Anti-Cheat build.", false));
            }
    }
}
