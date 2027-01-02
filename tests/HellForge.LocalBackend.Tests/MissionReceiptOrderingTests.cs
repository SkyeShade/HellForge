using System.Net.Http.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;

static class MissionReceiptOrderingTests
{
    const string Seed = "f3fb5deebd23f97b279d04011f43e0c8d5003621037ec6ffee0159a1b9fd010205359da6d95501d50301020800000300010000";
    const uint Definition = 1503771133, Title = 1722699279;

    public static async Task Run(string root, Action<bool, string> check)
    {
        var dir = Directory.CreateDirectory(Path.Combine(root, "mission-receipt-ordering")).FullName;
        var stats = Path.Combine(dir, "stats");
        var authority = MissionRoleSnapshotFixture.Create(stats);
        MissionRoleSnapshotFixture.Publish(authority);
        var receipt = Path.Combine(stats, "mission-timer-deployment.txt");
        var rules = Path.Combine(dir, "rules.json");
        File.WriteAllText(rules, """{"format":1,"mod:mission-stats":{"3:1722699279:2":{"extraction_seconds":20}},"mod:mission-objective-xp":{"1503771133:2":{"primary":123}}}""");
        using var profile = ProfileStore.Open(null);
        await using var app = LocalBackend.Create(new BackendSettings(0, dir, LoginMode.LocalSession)
        {
            StartupFixtures = true, Profile = profile, SandboxStatsDirectory = stats,
            MissionStatsPath = rules, VerifiedGameBuild = "25480438", MissionRoleAuthority = authority,
            MissionDefinitionTitles = new Dictionary<(int Faction, uint Token), uint> { [(3, Definition)] = Title }
        });
        await app.StartAsync();
        using var client = new HttpClient(new HttpClientHandler { UseProxy = false }) { BaseAddress = new Uri(app.Urls.Single()) };

        await Ordering(new Scenario(client, dir, receipt), check);
    }

    static async Task Ordering(Scenario test, Action<bool, string> check)
    {
        await test.Create(31);
        await test.Lobby(2, 31);
        var early = await test.Start(31);
        await test.Lobby(2, 31);
        await test.Lobby(2, 31);
        check(test.Closed() && await test.End(31, early) == 300, "Late state 2 backfilled a Start lacking state 1.");

        await test.Create(32);
        await test.Lobby(1, 32);
        var sparse = await test.Start(32);
        await test.Put(new { state = 3, operationSeed = 32, race = 3, difficulty = 2 });
        await test.Lobby(2, 32);
        check(test.Closed() && await test.End(32, sparse) == 300, "A complete state 2 recovered an invalidated sparse upload without a new Start.");

        await test.Create(33);
        await test.Lobby(1, 33);
        var cleared = await test.Start(33);
        await test.Clear();
        await test.Lobby(2, 33);
        check(test.Closed() && await test.End(33, cleared) == 300, "An explicit clear did not invalidate selection.");

        await test.Create(34);
        await test.Lobby(1, 34);
        var switched = await test.Start(34);
        await test.Lobby(2, 34, "f3fb0" + Seed[5..]);
        check(test.Closed() && await test.End(34, switched) == 300, "A different full seed confirmed the prior selection.");

        await test.Put(new { state = "1", operationSeed = "not-a-seed", race = 5, difficulty = 12, seed = 0 });
        await test.Lobby(1, 35, Seed[..52] + "00000000" + Seed[60..]);
        await test.Create(35);
        await test.Lobby(1, 35);
        var good = await test.Start(35);
        test.BlockReceiptWrite();
        await test.Lobby(2, 35);
        check(await test.End(35, good) == 373, "A timer write failure changed a confirmed primary XP settlement.");
        test.VerifyTrace(check);
    }

    sealed class Scenario(HttpClient client, string directory, string receipt)
    {
        public async Task Put(object body)
        {
            using var response = await client.PutAsJsonAsync("/lobby", body);
            response.EnsureSuccessStatusCode();
        }

        public Task Lobby(int state, int operation, string seed = Seed) =>
            Put(new { state, operationSeed = operation, race = 3, difficulty = 2, seed });

        public async Task Clear()
        {
            using var response = await client.DeleteAsync("/lobby/clear");
            response.EnsureSuccessStatusCode();
        }

        public async Task Create(int id) => await Post("Create", new
        {
            operations = new[] { new { id, seed = id, race = 3, difficulty = 2, missions = new[] { new { index = 0 } } } }
        });

        public async Task<string> Start(int operationId) =>
            (await Post("Mission/Start", new { operationId, missionIndex = 0 }))["missionId"]!.GetValue<string>();

        public async Task<long> End(int operationId, string missionId) =>
            (await Post("Mission/end", new { operationId, missionId, missionIndex = 0, missionSuccess = true, difficultyType = 2,
                objectives = new[] { new { id = 1895825409u, succeeded = true }, new { id = 1895825410u, succeeded = true } } }))["experience"]!.GetValue<long>();

        async Task<JsonNode> Post(string route, object body)
        {
            using var response = await client.PostAsJsonAsync("/Operation/" + route, body);
            response.EnsureSuccessStatusCode();
            return (await response.Content.ReadFromJsonAsync<JsonNode>())!;
        }

        public bool Closed() => File.ReadAllText(receipt) == "2:closed";

        public void BlockReceiptWrite()
        {
            File.Delete(receipt);
            Directory.CreateDirectory(receipt);
        }

        public void VerifyTrace(Action<bool, string> check)
        {
            var lines = File.ReadAllLines(Path.Combine(directory, "mission-decisions.log"));
            bool Found(string term) => lines.Any(line => line.Contains(term, StringComparison.Ordinal));
            check(Found("detail=binding:before-start") && Found("detail=start:no-candidate") &&
                lines.Count(line => line.Contains("detail=binding:start-had-no-selection", StringComparison.Ordinal)) == 1,
                "Early and repeated late state 2 decisions were not captured once in context.");
            check(Found("state=3 detail=seed:missing") && Found("selection clear before=Started after=Invalidated") &&
                Found("state=2 detail=seed:mismatch"), "Sparse, clear, and full switch reasons were not distinguished.");
            check(Found("state:wrong-type,operationSeed:wrong-type,race:out-of-range,difficulty:out-of-range,seed:wrong-type") &&
                Found("detail=seed:unrecognized-definition") && !Found(Seed) && !Found("not-a-seed"),
                "Field-level reasons were missing or leaked raw values.");
            check(Found("timer arm write-failed") && Found("reward primary-applied") &&
                lines.Any(line => line.EndsWith("stock=300 operation=0 reply=373", StringComparison.Ordinal)),
                "Log did not distinguish timer I/O failure from successful XP settlement.");
        }
    }
}
