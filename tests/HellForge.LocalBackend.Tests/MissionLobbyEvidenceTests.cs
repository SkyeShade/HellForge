using System.Net.Http.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;

static class MissionLobbyEvidenceTests
{
    const string OptIn = "HF_SANDBOX_MISSION_IDENTITY_EVIDENCE";
    const string FullSeed = "f3fb5deebd23f97b279d04011f43e0c8d5003621037ec6ffee016e079048010205359da6d95501d50301020800000300010000";
    const int OperationSeed = 4500017;

    public static async Task Run(string root, Action<bool, string> check)
    {
        var dir = Directory.CreateDirectory(Path.Combine(root, "mission-lobby-evidence")).FullName;
        var previous = Environment.GetEnvironmentVariable(OptIn);
        Environment.SetEnvironmentVariable(OptIn, "1");
        try
        {
            await Verify(dir, check, verbose: true);
            Environment.SetEnvironmentVariable(OptIn, null);
            await Verify(Directory.CreateDirectory(Path.Combine(dir, "normal")).FullName, check, verbose: false);
        }
        finally { Environment.SetEnvironmentVariable(OptIn, previous); }
        await VerifyNonSandbox(Directory.CreateDirectory(Path.Combine(dir, "non-sandbox")).FullName, check);
        await VerifyLocalPresets(Directory.CreateDirectory(Path.Combine(dir, "local-presets")).FullName, check);
    }

    static async Task VerifyLocalPresets(string dir, Action<bool, string> check)
    {
        var broadcast = FullSeed[..52] + "59a1b9fd" + FullSeed[60..];
        var values = Path.Combine(dir, "values.json");
        File.WriteAllText(values, """
            {"format":1,"mod:mission-objective-xp":{"1503771133:2":{"primary":123}},"mod:operation-stats":{"3:2":{"xp":11}}}
            """);
        var deployment = Path.Combine(dir, "mission-deployment");
        var authority = MissionRoleSnapshotFixture.Create(deployment);
        MissionRoleSnapshotFixture.Publish(authority);
        var receipt = Path.Combine(deployment, "mission-timer-deployment.txt");
        using var profile = ProfileStore.Open(null);
        await using var app = LocalBackend.Create(new BackendSettings(0, dir, LoginMode.LocalSession)
        {
            StartupFixtures = true, Profile = profile, MissionReceiptDirectory = deployment,
            MissionStatsPath = values, VerifiedGameBuild = "25480438", MissionRoleAuthority = authority,
            MissionDefinitionTitles = new Dictionary<(int Faction, uint Token), uint> { [(3, 1503771133)] = 1722699279 }
        });
        await app.StartAsync();
        using var client = new HttpClient(new HttpClientHandler { UseProxy = false }) { BaseAddress = new Uri(app.Urls.Single()) };

        async Task<JsonNode> Post(string path, object body)
        {
            using var reply = await client.PostAsJsonAsync(path, body);
            reply.EnsureSuccessStatusCode();
            return (await reply.Content.ReadFromJsonAsync<JsonNode>())!;
        }

        async Task Put(int state)
        {
            using var reply = await client.PutAsJsonAsync("/lobby",
                new { state, seed = broadcast, operationSeed = OperationSeed, race = 3, difficulty = 2 });
            reply.EnsureSuccessStatusCode();
        }

        check(File.ReadAllText(receipt) == "2:closed", "Ordinary HellForge did not prepare its private receipt.");
        await Post("/Operation/Create", new { operations = new[] { new { id = 4, seed = OperationSeed, race = 3,
            difficulty = 2, missions = new[] { new { index = 0 } } } } });
        await Put(1);
        var start = await Post("/Operation/Mission/Start", new { operationId = 4, missionIndex = 0 });
        var missionId = (string)start["missionId"]!;
        await Put(2);
        check(File.ReadAllText(receipt) == $"2:active:4:0:3:2:1722699279:{Guid.Parse(missionId):N}",
            "Ordinary HellForge did not arm the confirmed local deployment.");
        var report = new { operationId = 4, missionIndex = 0, missionId, missionSuccess = true, difficultyType = 2,
            objectives = new[] { new { id = 1895825409u, succeeded = true }, new { id = 1895825410u, succeeded = true } } };
        var end = await Post("/Operation/Mission/end", report);
        check((long)end["experience"]! == 384 && File.ReadAllText(receipt) == "2:closed",
            "Ordinary HellForge did not keep side XP or settle the distinct operation bonus.");
        check((long)(await Post("/Operation/Mission/end", report))["experience"]! == 0 &&
            !Directory.Exists(Path.Combine(dir, "sandbox-stats")), "Ordinary HellForge replayed payout or wrote a Sandbox journal.");
    }

    static async Task VerifyNonSandbox(string dir, Action<bool, string> check)
    {
        using var profile = ProfileStore.Open(null);
        await using var app = LocalBackend.Create(new BackendSettings(0, dir, LoginMode.LocalSession)
        {
            StartupFixtures = true, Profile = profile
        });
        await app.StartAsync();
        using var client = new HttpClient(new HttpClientHandler { UseProxy = false }) { BaseAddress = new Uri(app.Urls.Single()) };
        using var response = await client.PostAsJsonAsync("/Operation/Mission/end", new { missionSuccess = true,
            difficultyType = 2, objectives = new[] { new { id = 1895825409u, succeeded = true }, new { id = 1895825410u, succeeded = true } } });
        response.EnsureSuccessStatusCode();
        var lines = File.ReadAllLines(Path.Combine(dir, "mission-decisions.log"));
        check(lines.Length == 1 && lines[0].Contains("objective-report non-sandbox-local succeeded=2 scope=reported_entries_only distinctSucceeded=2",
                StringComparison.Ordinal) && lines[0].Contains("reportUnclassified=2", StringComparison.Ordinal) &&
            lines[0].Contains("roleScope=False", StringComparison.Ordinal) && !lines[0].Contains("stock=", StringComparison.Ordinal) &&
            !lines[0].Contains("reply=", StringComparison.Ordinal) && !lines[0].Contains("1895825409", StringComparison.Ordinal),
            "A non-Sandbox report was not observation-only or leaked raw objective identifiers.");
    }

    static async Task Verify(string dir, Action<bool, string> check, bool verbose)
    {
        const string privateField = "unrelated-fixture-identity";
        using var profile = ProfileStore.Open(null);
        await using var app = LocalBackend.Create(new BackendSettings(0, dir, LoginMode.LocalSession)
        {
            StartupFixtures = true, Profile = profile, SandboxStatsDirectory = Path.Combine(dir, "stats"),
            MissionDefinitionTitles = new Dictionary<(int Faction, uint Token), uint> { [(3, 0x6e079048)] = 390605646 }
        });
        await app.StartAsync();
        using var client = new HttpClient(new HttpClientHandler { UseProxy = false }) { BaseAddress = new Uri(app.Urls.Single()) };

        async Task Put(int state, string seed = FullSeed)
        {
            using var request = await client.PutAsJsonAsync("/lobby", new { state, seed, operationSeed = OperationSeed,
                race = 3, difficulty = 2, hostId = privateField, platformAccountId = privateField });
            request.EnsureSuccessStatusCode();
        }

        async Task<JsonNode> Post(string path, object body)
        {
            using var response = await client.PostAsJsonAsync(path, body);
            response.EnsureSuccessStatusCode();
            return (await response.Content.ReadFromJsonAsync<JsonNode>())!;
        }

        await Post("/Operation/Create", new
        {
            operations = new[] { new { id = 4, seed = OperationSeed, race = 3, difficulty = 2,
                missions = new[] { new { index = 0, type = 1 } } } }
        });
        await Put(1);
        var start = await Post("/Operation/Mission/Start", new { operationId = 4, missionIndex = 0 });
        var missionId = (string)start["missionId"]!;
        await Put(2);
        await Put(2);
        using (var incomplete = await client.PutAsJsonAsync("/lobby", new { state = 2, operationSeed = OperationSeed, race = 3, difficulty = 2 }))
            incomplete.EnsureSuccessStatusCode();
        await Put(2, FullSeed[..10] + "0" + FullSeed[11..]);
        using (var clear = await client.DeleteAsync("/lobby/clear")) clear.EnsureSuccessStatusCode();

        await Post("/Operation/Mission/end", new { operationId = 4, missionIndex = 0, missionId, missionSuccess = true,
            difficultyType = 2, objectives = new[] { new { succeeded = true }, new { succeeded = true } } });

        var trace = File.ReadAllLines(Path.Combine(dir, "mission-decisions.log"));
        check(trace.Count(line => line.Contains("selection start-validated", StringComparison.Ordinal)) == 1 &&
            trace.Count(line => line.Contains("timer arm written", StringComparison.Ordinal)) == 1 &&
            trace.Count(line => line.Contains("timer close written", StringComparison.Ordinal)) == 1 &&
            trace.Count(line => line.Contains("selection Missing before=Confirmed after=Invalidated", StringComparison.Ordinal)) == 1,
            "Sandbox did not record validated Start, one timer arm, and one invalidation/close.");
        check(trace.Count(line => line.Contains("reward no-verified-scope difficulty=2 succeeded=2", StringComparison.Ordinal) &&
            line.EndsWith("stock=300 operation=0 reply=300", StringComparison.Ordinal)) == 1,
            "Sandbox did not record why the two-objective report used stock XP.");
        check(!trace.Any(line => line.Contains(FullSeed, StringComparison.Ordinal) || line.Contains(privateField, StringComparison.Ordinal) ||
            line.Contains(missionId, StringComparison.Ordinal)), "Routine Sandbox reasons logged a raw request identity.");

        var identityPath = Path.Combine(dir, "mission-identity.jsonl");
        if (!verbose)
        {
            check(!File.Exists(identityPath), "Normal Sandbox emitted verbose identity evidence without opt-in.");
            return;
        }
        var lines = File.ReadAllLines(identityPath);
        var decisions = lines.Select(line => JsonNode.Parse(line)!).Where(row => row["selectionIdentity"] != null).ToArray();
        var actual = decisions.Select(row => ((string?)row["selectionIdentity"], (string?)row["selectionBefore"],
            (string?)row["selectionAfter"]));
        check(actual.SequenceEqual(new (string?, string?, string?)[]
            {
                ("First", "None", "Candidate"), ("Same", "Started", "Confirmed"), ("Same", "Confirmed", "Confirmed"),
                ("Missing", "Confirmed", "Invalidated"), ("Changed", "Invalidated", "Invalidated"),
                ("Clear", "Invalidated", "Invalidated")
            }), "Lobby evidence did not separate an identical full update from an incomplete upload, changed identity, and explicit clear.");
        check(!lines.Any(line => line.Contains(FullSeed, StringComparison.Ordinal) || line.Contains(privateField, StringComparison.Ordinal)),
            "Lobby evidence wrote raw mission seed or unrelated player identity.");
    }
}
