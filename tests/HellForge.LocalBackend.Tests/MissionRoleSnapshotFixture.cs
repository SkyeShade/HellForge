using HellForge.LocalBackend;

// All objective IDs and classifications here are invented to cover branch behavior, not obtained from game data.
static class MissionRoleSnapshotFixture
{
    const string Build = "25480438";
    internal const uint AlternateDefinition = 1666666001;
    static readonly string[] Rows =
    [
        "1845989448 390605646 3 3 10 0 71000003:00000000",
        "1093106790 1255258576 3 3 3 0 71000004:00000000,71000001:00000003",
        "1503771133 1722699279 3 1 2 0 71000001:00000000,71000002:00000003,71000005:00000003,71000007:00000003,71000008:00000003,71000009:00000003,7100000A:00000003,7100000B:00000003,7100000C:00000003,7100000D:00000003",
        "4231930002 1255258576 3 5 5 0 71000006:00000000,71000004:00000000,71000001:00000003",
        "29770413 3657147869 3 1 100 0 7100000E:00000000",
        "2301501270 158061641 3 3 3 0 7100000F:00000000,71000010:00000004",
        "1666666001 1722699279 3 2 2 0 71000001:00000003,71000002:00000003,71000003:00000000",
    ];

    internal static MissionObjectiveRoleSnapshot.Authority Create(string path)
    {
        Directory.CreateDirectory(path);
        return new(path, Guid.NewGuid(), scope => scope.Difficulty is >= 1 and <= 10);
    }

    internal static void Publish(MissionObjectiveRoleSnapshot.Authority authority, bool foreignSession = false, bool cityIcbm = false)
    {
        var session = foreignSession ? Guid.NewGuid() : authority.Session;
        string[] rows = cityIcbm ? [.. Rows, "2292328715 2840909738 3 11 11 0 -"] : Rows;
        string text = $"v{(cityIcbm ? 2 : 1)} {session:N} {Build} loaded_candidates\n" + string.Join('\n', rows) + $"\nend {rows.Length}\n";
        var path = Path.Combine(authority.Directory, MissionObjectiveRoleSnapshot.FileName);
        File.WriteAllText(path + ".tmp", text);
        File.Move(path + ".tmp", path, overwrite: true);
    }
}
