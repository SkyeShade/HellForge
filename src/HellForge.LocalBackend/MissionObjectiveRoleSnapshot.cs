using System.Globalization;
using System.Text;

namespace HellForge.LocalBackend;

// Read only an atomically published snapshot in this launcher session, never exported diagnostics.
static class MissionObjectiveRoleSnapshot
{
    const int MaxBytes = 256 * 1024, MaxRows = 256;
    internal const string FileName = "mission-objective-roles.v1";
    internal const string PinnedBuild = "25480438";

    // The callback is independent of the file. Snapshot membership is used only for the exact scope confirmed by the backend.
    internal sealed record Authority(string Directory, Guid Session, Func<MissionObjectiveReport.Scope, bool> IsAttested)
    {
        internal MissionObjectiveRoles? ReadFor(MissionObjectiveReport.Scope scope, string? verifiedBuild) =>
            Read(Directory, Session, verifiedBuild, IsAttested(scope));

        // Headers describe enabled definitions, not which objectives the game selected or completed.
        // This may identify a D11 mission even when there is no attested D11 objective-role context.
        internal uint? LoadedTitle(int faction, uint definition, int difficulty, string? verifiedBuild) =>
            ReadSnapshot(Directory, Session, verifiedBuild)?.LoadedTitle(faction, definition, difficulty);
    }

    internal static Authority? LocalAuthority(string evidence, string? session, string? build, bool sandbox, bool locallyServing)
    {
        if (!locallyServing || build != PinnedBuild || !Guid.TryParseExact(session, "N", out var id) || id == Guid.Empty ||
            Path.GetDirectoryName(Path.GetFullPath(evidence)) is not { } run ||
            !string.Equals(Path.GetFileName(run), session, StringComparison.OrdinalIgnoreCase)) return null;
        var directory = sandbox ? Path.Combine(run, "game", "sandbox-stats") : Path.Combine(run, "mission-deployment");
        return new(directory, id, scope => scope.Definition != 0 && scope.Title != 0 &&
            scope.Faction is >= 2 and <= 4 && scope.Difficulty is >= 1 and <= 10);
    }

    public static MissionObjectiveRoles? Read(string directory, Guid session, string? build, bool stockContextVerified) =>
        stockContextVerified ? ReadSnapshot(directory, session, build) : null;

    static MissionObjectiveRoles? ReadSnapshot(string directory, Guid session, string? build)
    {
        if (session == Guid.Empty || build != PinnedBuild) return null;
        try
        {
            var path = Path.Combine(directory, FileName);
            if ((File.GetAttributes(directory) & FileAttributes.ReparsePoint) != 0 ||
                (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0) return null;
            using var source = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete);
            if (source.Length is <= 0 or > MaxBytes) return null;
            var bytes = new byte[(int)source.Length];
            source.ReadExactly(bytes);
            if (source.ReadByte() != -1) return null;
            return Parse(bytes, session, build);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return null; }
    }

    internal static MissionObjectiveRoles? Parse(byte[] bytes, Guid session, string build)
    {
        if (bytes.Length is <= 0 or > MaxBytes || session == Guid.Empty || build != PinnedBuild ||
            bytes.Any(value => value is not (10 or 13) && (value < 32 || value > 126))) return null;
        string[] lines = Encoding.ASCII.GetString(bytes).Replace("\r\n", "\n").Split('\n');
        if (lines.Length < 4 || lines[^1].Length != 0) return null;
        var loadedHeaders = lines[0] == $"v2 {session:N} {build} loaded_candidates";
        if (!loadedHeaders && lines[0] != $"v1 {session:N} {build} loaded_candidates") return null;
        int count = lines.Length - 3;
        if (count is <= 0 or > MaxRows || lines[^2] != $"end {count.ToString(CultureInfo.InvariantCulture)}") return null;
        return MissionObjectiveRoles.ParseStock(build, build, stockContextVerified: true, lines[1..^2], loadedHeaders: loadedHeaders);
    }
}
