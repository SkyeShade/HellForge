using System.Collections.Concurrent;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;
using Machine = PickupShareTests.Machine;

static class RewardRecoveryTests
{
    const ulong Host = 0x110000100000041, Guest = Host + 1;
    const uint Gun = 1350237306;
    static long XP(Machine m) => long.Parse(m.Store.Current()["progression"]!["experience"]!.ToString());
    static JsonObject? Queue(Machine m) => m.Store.Current()["progression"]!["coopRewardOutboxV1"]?.AsObject();

    static (long? XP,long? R,long? Medals)? CheckPrices(string rows,int difficulty)
    {
        var method=typeof(MissionService).GetMethod("PriceRows",System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Static)!;
        return ((long?,long?,long?)?)method.Invoke(null,new object[]{rows,difficulty});
    }

    static readonly (int XP, int R, int Medals)[] Expected = [(394, 2056, 4), (455, 2222, 6), (500, 2308, 8)];

    static int RunMode(string root, JsonObject[] reports, string mode)
    {
        try { return ReplayOperation(Path.Combine(root, mode), reports, mode == "duo"); }
        catch (Exception error)
        {
            Console.Error.WriteLine($"FAIL D5 {mode}: {error}");
            return 0;
        }
    }

    internal static int Replay(string root, string? directory = null)
    {
        var previous = LocalBackend.CatalogueDirectory;
        try
        {
            // Inventory caps are cached for the process. Use empty tables only when no other suite will run.
            if (previous == null)
            {
                Directory.CreateDirectory(root);
                File.WriteAllText(Path.Combine(root, "item-catalog.json"), """{"items":[]}""");
                File.WriteAllText(Path.Combine(root, "progression-data.json"), """
                    {"itemPackages":[],"progressionPackages":[],"levelSpec":[],"seasonPass":[],"storeFront":[]}
                    """);
                LocalBackend.CatalogueDirectory = root;
            }
            var assembly = typeof(RewardRecoveryTests).Assembly;
            var files = directory == null
                ? assembly.GetManifestResourceNames().Where(n => n.StartsWith("D5.", StringComparison.Ordinal)).Order(StringComparer.Ordinal).ToArray()
                : Directory.GetFiles(directory, "*.json").Order(StringComparer.Ordinal).ToArray();
            Require(files.Length == 3, $"expected three D5 reports, found {files.Length}");
            var reports = files.Select(file =>
            {
                using var stream = directory == null ? assembly.GetManifestResourceStream(file)! : File.OpenRead(file);
                return JsonNode.Parse(stream)!.AsObject();
            }).ToArray();
            for (int i = 0; i < reports.Length; i++)
            {
                var report = reports[i];
                var price = CheckPrices(report["badges"]!.ToJsonString(), 5);
                Require(report["difficultyType"]!.GetValue<int>() == 5 && report["missionSuccess"]!.GetValue<bool>() &&
                    price == Expected[i], $"D5 fixture {i + 1} expected {Expected[i]}, got {price}");
                Console.WriteLine($"D5 fixture {i + 1}: {price}");
            }
            CheckRestart(root, reports);
            CheckProfileSwitch(root, reports[0]);
            var solo = RunMode(root, reports, "solo");
            var duo = RunMode(root, reports, "duo");
            Require(solo == 3 && duo == 3, $"incomplete D5 replay {solo}/{duo}");
            Console.WriteLine("PASS D5 replay solo=3 duo=3 totals=1349/6586/18");
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine($"FAIL D5 replay: {error}");
            return 1;
        }
        finally { LocalBackend.CatalogueDirectory = previous; }
    }

    // Opening an existing synthetic profile avoids loading the private game catalogue to create one.
    static string ReplayProfile(string root, string name)
    {
        var path = Directory.CreateDirectory(Path.Combine(root, name)).FullName;
        File.WriteAllText(Path.Combine(path, ProfileStore.FileName), """
            {"schemaVersion":1,"progression":{"experience":0,"onboardingState":0,"onboardingFlags":0},
             "inventory":{"items":[]},"customization":{}}
            """);
        return path;
    }

    static void CheckProfileSwitch(string root, JsonObject report)
    {
        var hostPath = ReplayProfile(root, "retry-host");
        var profiles = Path.Combine(root, "profiles");
        var first = ReplayProfile(profiles, "A");
        var second = ReplayProfile(profiles, "B");
        void Connect(string path, Action<Machine, Machine> run)
        {
            var network = new InMemoryNetwork();
            var log = new ConcurrentQueue<string>();
            using var h = new Machine(network, Host, log, hostPath);
            using var g = new Machine(network, Guest, log, path);
            h.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(h.Inbox.TryTake(out var lobby, 5000), "create");
            g.Lobby.FromLocal(MultiplayerTests.Join("join", Guest, lobby!.Text(4)));
            Require(PickupShareTests.Eventually(() => h.Lobby.InHostedLobby(Guest) && g.Lobby.HostsJoinedLobby(Host)), "join");
            Require(PickupShareTests.Eventually(() => h.Settlements.PeerConfirmed(Guest) && g.Settlements.PeerConfirmed(Host)), "profile handshake");
            run(h, g);
        }
        Connect(first, (h, g) =>
        {
            int dropped = 0;
            h.Drop = f => f.Type == MissionRewardShare.AckType && Interlocked.Increment(ref dropped) > 0;
            var body = report.DeepClone().AsObject();
            body["missionId"] = h.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();
            body["participants"]!.AsArray().Add(new JsonObject { ["platformAccountId"] = Guest.ToString() });
            h.Missions.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(body));
            Require(PickupShareTests.Eventually(() => Volatile.Read(ref dropped) > 0), "lost ACK");
            Require(Queue(h) != null && XP(g) == Expected[0].XP, "first credit");
        });
        Connect(second, (h, g) =>
        {
            var before = g.Store.Current().ToJsonString();
            h.Settlements.Retry(DateTime.UtcNow);
            Require(PickupShareTests.Eventually(() => g.Store.Current().ToJsonString() == before && XP(g) == 0), "second profile credited");
            Thread.Sleep(200);
            Require(Queue(h) != null && Queue(h)!.Count == 1, "P2 must not ACK P1's bound delivery");
        });
        Connect(first, (h, g) =>
        {
            var before = XP(g);
            h.Settlements.Retry(DateTime.UtcNow);
            Require(PickupShareTests.Eventually(() => Queue(h) == null), "original profile bound ACK");
            Require(XP(g) == before && before == Expected[0].XP, "original credit lost or repeated");
        });
        Console.WriteLine("PASS retry across profiles: P2 0/no ACK/queue kept; P1 duplicate 0 + bound ACK");
    }

    static void CheckRestart(string root, JsonObject[] reports)
    {
        var path = ReplayProfile(root, "restart");
        using (var first = ProfileStore.Open(path))
        {
            var service = new MissionService(first);
            service.Handle("/Operation/Create", JsonSerializer.SerializeToElement(new { operations = new[]
                { new { id = 7005, difficulty = 5 }, new { id = 7003, difficulty = 3 } } }));
            foreach (var report in reports.Take(2))
            {
                var body = report.DeepClone().AsObject();
                body.Remove("difficultyType");
                body["operationId"] = 7005;
                service.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(body));
            }
            Require(ProfileStore.Held(first.Current()["inventory"]!["items"]!.AsArray(), MissionService.MedalsMixId) == 10, "M2 balance");
        }
        using var reopened = ProfileStore.Open(path);
        var resumed = new MissionService(reopened);
        CheckStep(resumed, 7005, null, 2320144617, (175, 875, 8));
        Require(ProfileStore.Held(reopened.Current()["inventory"]!["items"]!.AsArray(), MissionService.MedalsMixId) == 18, "M3 balance");
        CheckStep(resumed, 7003, null, 64984334, (125, 625, 4));
        CheckStep(resumed, 7005, 3, 64984334, (125, 625, 4));
        using var other = ProfileStore.Open(ReplayProfile(root, "other"));
        CheckStep(new MissionService(other), 7005, null, 2320144617, (100, 500, 2));
        Console.WriteLine("PASS restart and D5 slot 0 pays 8");
    }

    static void CheckStep(MissionService service, int operationId, int? difficulty, long stage, (long, long, long) expected)
    {
        var body = JsonSerializer.SerializeToNode(new
        {
            operationId, missionIndex = 0, missionId = Guid.NewGuid(), missionSuccess = true,
            participants = new[] { new { platformAccountId = Host.ToString() } },
            badges = new[] { new { id32 = 889185878L, amount = 1 }, new { id32 = stage, amount = 1 } }
        })!.AsObject();
        if (difficulty.HasValue) body["difficultyType"] = difficulty.Value;
        var reply = service.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(body)).Reply;
        long Amount(uint id) => reply["rewards"]!.AsArray().Single(row => row!["mixId"]!.GetValue<uint>() == id)!["amount"]!.GetValue<long>();
        var actual = (reply["experience"]!.GetValue<long>(), Amount(MissionService.RequisitionMixId), Amount(MissionService.MedalsMixId));
        Require(actual == expected, $"operation {operationId} stage {stage}: expected {expected}, got {actual}");
    }


    static int ReplayOperation(string root, JsonObject[] reports, bool duo)
    {
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        using var host = new Machine(network, Host, log, ReplayProfile(root, "h"));
        using var guest = new Machine(network, Guest, log, ReplayProfile(root, "g"));
        if (duo)
        {
            host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
            Require(host.Inbox.TryTake(out var lobby, TimeSpan.FromSeconds(5)), "create");
            guest.Lobby.FromLocal(MultiplayerTests.Join("join", Guest, lobby!.Text(4)));
            Require(PickupShareTests.Eventually(() => host.Lobby.InHostedLobby(Guest) && guest.Lobby.HostsJoinedLobby(Host)), "join");
            Require(PickupShareTests.Eventually(() => host.Settlements.PeerConfirmed(Guest) && guest.Settlements.PeerConfirmed(Host)), "profile handshake");
        }
        var users = duo ? new[] { host, guest } : [host];
        const uint req = MissionService.RequisitionMixId, medal = MissionService.MedalsMixId;
        var initial = users.Select(m => (X: XP(m), R: m.Held(req), M: m.Held(medal))).ToArray();
        int x = 0, r = 0, medals = 0, completed = 0;
        foreach (var report in reports)
        {
            var body = report.DeepClone().AsObject();
            var players = body["participants"]!.AsArray();
            Require(players.Count == 1 && players[0]!["platformAccountId"]!.ToString() == Host.ToString(), "host");
            if (duo)
            {
                players.Add(new JsonObject { ["platformAccountId"] = Guest.ToString() });
                body["missionId"] = host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();
            }
            using var doc = JsonDocument.Parse(body.ToJsonString());
            var result = host.Missions.Handle("/Operation/Mission/end", doc.RootElement).Reply;
            var (dx, dr, dm) = Expected[completed];
            long Reward(uint key) => result["rewards"]!.AsArray().Single(i => i!["mixId"]!.ToString() == key.ToString())!["amount"]!.GetValue<long>();
            Require(result["experience"]!.GetValue<long>() == dx && Reward(req) == dr && Reward(medal) == dm &&
                result["multipliers"]![0]!["factor"]!.GetValue<decimal>() == 1.75m, $"D5 reply {completed + 1} expected {Expected[completed]}, got {result["experience"]}/{Reward(req)}/{Reward(medal)}");
            var repeat = host.Missions.Handle("/Operation/Mission/end", doc.RootElement).Reply;
            Require(repeat["experience"]!.ToString() == "0" && repeat["rewards"]!.AsArray().Count == 0, "duplicate");
            x += dx; r += dr; medals += dm;
            Require(PickupShareTests.Eventually(() => Queue(host) == null && (!duo || XP(guest) == initial[1].X + x)), "delivery");
            for (int i = 0; i < users.Length; i++)
                Require(XP(users[i]) == initial[i].X + x && users[i].Held(req) == initial[i].R + r &&
                    users[i].Held(medal) == initial[i].M + medals, $"profile {i}");
            completed++;
            Console.WriteLine($"D5 duo={duo} #{completed} {dx}/{dr}/{dm} cumulative {x}/{r}/{medals}");
        }
        Require((x, r, medals) == (1349, 6586, 18), "D5 totals");
        return completed;
    }

    public static int Run(string root)
    {
        int failed = 0;
        foreach (var name in new[] { "identity", "prices", "combo", "left", "late", "late-left", "stale", "missing-local", "absent", "ack", "display", "cleanup", "unknown" })
        {
            try { Scenario(Path.Combine(root, name), name); Console.WriteLine($"PASS {name}"); }
            catch (Exception e) { failed++; Console.WriteLine($"FAIL {name} {e}"); }
        }
        try { CheckIncompleteReports(Path.Combine(root, "incomplete-reports")); Console.WriteLine("PASS incomplete-reports"); }
        catch (Exception e) { failed++; Console.WriteLine($"FAIL incomplete-reports {e}"); }
        return failed == 0 ? 0 : 1;
    }

    static void Require(bool ok, string why)
    {
        if (!ok) throw new InvalidDataException(why);
    }

    static void Scenario(string root, string name)
    {
        var network = new InMemoryNetwork();
        var log = new ConcurrentQueue<string>();
        var file = Path.Combine(Directory.CreateDirectory(root).FullName, "items.json");
        var fixtures = LocalBackend.LoadStartupFixtures();
        var items = new RegisteredItems(file) { Source = path => fixtures.TryGetValue(path, out var value) ? value : null };
        using var h = new Machine(network, Host, log, Path.Combine(root, "h"));
        using var g = new Machine(network, Guest, log, Path.Combine(root, "g"), items: items);
        h.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
        Require(h.Inbox.TryTake(out var lobby, TimeSpan.FromSeconds(5)), "create");
        void Join()
        {
            g.Lobby.FromLocal(MultiplayerTests.Join("join", Guest, lobby!.Text(4)));
            Require(PickupShareTests.Eventually(() => h.Lobby.InHostedLobby(Guest) && g.Lobby.HostsJoinedLobby(Host)), "join");
            Require(PickupShareTests.Eventually(() => h.Settlements.PeerConfirmed(Guest) && g.Settlements.PeerConfirmed(Host)), "profile handshake");
        }
        if (name is not ("late" or "late-left" or "absent")) Join();
        var id = h.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();
        if (name == "identity")
        {
            var startH = XP(h);
            var startG = XP(g);
            var report = new JsonObject { ["missionSuccess"] = true, ["difficultyType"] = 1,
                ["participants"] = JsonSerializer.SerializeToNode(new[] { Host, Guest }.Select(a => new { platformAccountId = a.ToString() })) };
            long End() => long.Parse(h.Missions.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(report)).Reply["experience"]!.ToString());
            var ok = true;
            foreach (var key in new string?[] { null, "", "bad", Guid.Empty.ToString(), id.ToUpperInvariant(), id })
            {
                if (key != null) report["missionId"] = key;
                var first = End();
                var second = End();
                Console.WriteLine($"identity [{key}] {first}/{second}");
                ok &= first == (key == id ? 150 : 0) && second == 0;
            }
            report["missionId"] = h.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();
            Require(End() == 150 && End() == 0, "second victory");
            Require(ok && XP(h) == startH + 300 && PickupShareTests.Eventually(() => XP(g) == startG + 300 && (Queue(h)?.Count ?? 0) == 0), "identity or ACK");
            return;
        }
        if (name.StartsWith("late")) Join();
        if (name is "left" or "late-left" or "stale")
        {
            g.Lobby.FromLocal(new Frame("lobby.leave").Add("leave").Add(lobby!.Text(3)).Add(LobbyService.EntityId(Guest)));
            Require(PickupShareTests.Eventually(() => !h.Lobby.InHostedLobby(Guest) && !g.Lobby.HostsJoinedLobby(Host)), "leave");
        }
        if (name == "stale")
            id = h.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();
        var xp = XP(g);
        var now = DateTime.UtcNow;
        if (name == "prices")
        {
            var outbox = typeof(MissionService).Assembly.GetType("HellForge.LocalBackend.MissionRewardOutbox")!;
            var read = outbox.GetMethod("Read", System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Static)!;
            var oldResult = new JsonObject { ["Mission"] = id, ["Difficulty"] = 1, ["Success"] = true,
                ["Objectives"] = 0, ["Common"] = 0, ["Rare"] = 0, ["Super"] = 0 };
            var queue = new JsonObject { [$"{Host:X}/{Guest:X}/{id}"] = new JsonObject {
                ["Host"] = Host, ["Guest"] = Guest, ["Until"] = DateTime.UtcNow.AddDays(1), ["Result"] = oldResult } };
            bool Accepted() => ((System.Collections.IEnumerable)read.Invoke(null, new object[] { queue, Host })!).Cast<object>().Any();
            Require(Accepted(), "legacy delivery");
            oldResult["Rows"] = """[{"id32":889185878,"amount":1}]""";
            Require(Accepted(), "legacy rows");
            oldResult["Rows"] = "broken";
            Require(!Accepted(), "broken rows");
            Console.WriteLine("PASS legacy outbox");
            foreach (var k in new uint[]{0xBDA0B0B3,0xB7177842,0x154BD1BC,0x2C079C4A,0xF6CA6BFC})
            {
                var rows = new JsonArray(new JsonObject { ["id32"]=k, ["amount"]=5 });
                var (listXp, listR) = k is 0xB7177842 or 0xF6CA6BFC ? (20, 100) : (25, 125);
                Require(CheckPrices(rows.ToJsonString(),5) == (listXp == 25 ? 219 : 175, listXp == 25 ? 1094 : 875, null),"special");
                Require(LocalBackend.LoadStartupFixtures()["/Mission/RewardEntries"].GetProperty("badges").EnumerateArray()
                    .Any(b=>b.GetProperty("id32").GetUInt32()==k && b.GetProperty("influence").GetInt32()==listXp &&
                    b.GetProperty("itemRewards")[0].GetProperty("amount").GetInt32()==listR),"price list");
            }
            foreach (var amounts in new[] { new[] {1,2,2}, new[] {2,2,1}, new[] {2,1,2} })
            {
                var facts = new JsonArray();
                foreach (var amount in amounts)
                    facts.Add((JsonNode)new JsonObject { ["id32"]=1748229498L, ["amount"]=amount });
                facts.Add((JsonNode)new JsonObject { ["id32"]=2320144617L, ["amount"]=1 });
                Require(CheckPrices(facts.ToJsonString(),5) is {XP:88,R:350,Medals:8},"duplicate order");
            }
            static string Civil(int count) => new JsonArray(
                new JsonObject { ["id32"]=889185878L, ["amount"]=1 },
                new JsonObject { ["id32"]=0x8229B00EL, ["amount"]=count },
                new JsonObject { ["id32"]=0x8229B00EL, ["amount"]=count }).ToJsonString();
            Require(CheckPrices(Civil(0),5) is {XP:175,R:875},"civil control");
            Require(CheckPrices(Civil(7),5) is {XP:175,R:569},"civil once before scaling");
            Require(CheckPrices(Civil(40),5) is {XP:175,R:0},"civil floor");
            foreach (var count in new[] { 100, 101, 5000, int.MaxValue })
                Require(CheckPrices(Civil(count),5) is {XP:175,R:0},"civil count " + count);
            Require(CheckPrices("[{\"id32\":889185878,\"amount\":1},{\"id32\":2183770126,\"amount\":79228162514264337593543950335}]",5)
                is {XP:175,R:0},"civil count over the limit");
            var mixed = "[{\"id32\":889185878,\"amount\":1},{\"id32\":889185878,\"amount\":1},{\"id32\":42,\"amount\":99},null]";
            Require(CheckPrices(mixed,5) is {XP:175,R:875,Medals:null},"mixed");
            Require(CheckPrices("[{\"id32\":2320144617,\"amount\":1}]",5) is {XP:null,R:null,Medals:8},"medals only");
            Require(CheckPrices("[{\"id32\":2320144617,\"amount\":1},{\"id32\":1495751876,\"amount\":1}]",5)==null,"conflict");
            Require(CheckPrices("[{\"id32\":357290428,\"amount\":6}]",5)==null,"invalid special");
            return;
        }
        if (name == "combo")
        {
            long Held(Machine m,uint key) => m.Store.Current()["inventory"]!["items"]!.AsArray().OfType<JsonObject>()
                .Where(x=>x["mixId"]!.ToString()==key.ToString()).Sum(x=>long.Parse(x["amount"]!.ToString()));
            var users = new[] { h,g };
            var initial = users.Select(m=>(X:XP(m),R:Held(m,MissionService.RequisitionMixId),M:Held(m,MissionService.MedalsMixId))).ToArray();
            int total = 0, count = 0;
            foreach (var (badge,medals) in new (long,int)[]{(1495751876,4),(280848384,6),(2320144617,8)})
            {
                if(count>0) id=h.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();
                var report=JsonSerializer.SerializeToElement(new {
                    missionId=id,difficultyType=5,missionSuccess=true,objectives=new[]{new{succeeded=true}},
                    participants=new[]{Host,Guest}.Select(a=>new{platformAccountId=a.ToString(),progressedPackages=new[]{new{id32=Gun}}}),
                    badges=new long[]{889185878,3973473708,1624799956,1748229498,1449100876,badge}
                        .Select(k=>new{id32=k,amount=k==3973473708?2:k==1449100876?10:1})
                });
                var result=h.Missions.Handle("/Operation/Mission/end",report).Reply;
                Require(result["experience"]!.ToString()=="350" && result["multipliers"]![0]!["factor"]!.GetValue<decimal>()==1.75m,"host summary");
                Require(h.Missions.Handle("/Operation/Mission/end",report).Reply["experience"]!.ToString()=="0","duplicate");
                count++; total+=medals;
                Require(PickupShareTests.Eventually(()=>Queue(h)==null && XP(g)==initial[1].X+350*count),"delivery");
                foreach(var m in users) Console.WriteLine($"Actual {XP(m)} {Held(m,MissionService.RequisitionMixId)} {Held(m,MissionService.MedalsMixId)}");
                for(int i=0;i<2;i++) Require(XP(users[i])==initial[i].X+350*count && Held(users[i],MissionService.RequisitionMixId)==initial[i].R+1470*count &&
                    Held(users[i],MissionService.MedalsMixId)==initial[i].M+total,"balance "+i);
                Console.WriteLine($"PASS both D5 {350*count} XP {1470*count} R {total} M");
            }
            // A lost mission's facts reach the guest too: (50, 200 - 2 * 25) * 6 and no medals.
            var before = users.Select(m=>(X:XP(m),R:Held(m,MissionService.RequisitionMixId),M:Held(m,MissionService.MedalsMixId))).ToArray();
            id=h.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString();
            h.Missions.Handle("/Operation/Mission/end",JsonSerializer.SerializeToElement(new {
                missionId=id,difficultyType=11,missionSuccess=false,
                participants=new[]{Host,Guest}.Select(a=>new{platformAccountId=a.ToString()}),
                badges=new[]{new{id32=1748229498L,amount=1},new{id32=0x8229B00EL,amount=2}}
            }));
            Require(PickupShareTests.Eventually(()=>Queue(h)==null && XP(g)==before[1].X+300),"lost delivery");
            for(int i=0;i<2;i++) Require(XP(users[i])==before[i].X+300 && Held(users[i],MissionService.RequisitionMixId)==before[i].R+900 &&
                Held(users[i],MissionService.MedalsMixId)==before[i].M,"lost balance "+i);
            return;
        }

        if (name == "missing-local")
        {
            var report = JsonSerializer.SerializeToElement(new
            {
                missionId = id, difficultyType = 1, missionSuccess = false,
                participants = new[] { Guest, Guest + 1 }.Select(account => new
                {
                    platformAccountId = account.ToString(),
                    progressedPackages = new[] { new { id32 = Gun } }
                })
            });
            var reply = h.Missions.Handle("/Operation/Mission/end", report).Reply;
            Require(reply["progressionPackageUpdates"]!.AsArray().Count == 0 && Queue(h) == null, "foreign mastery");
            return;
        }
        if (name is "ack" or "display" or "unknown")
        {
            Mastery(h, g, items, file, id, name, now);
            return;
        }
        if (name == "cleanup")
        {
            var dropped = 0;
            g.Drop = f =>
            {
                if (f.Type != MissionRewardShare.FrameType) return false;
                Interlocked.Increment(ref dropped);
                return true;
            };
            RewardDeliveryTests.End(h, id, false, Host, Guest);
            h.Store.TryChange((p, _) =>
            {
                var node = p["coopRewardOutboxV1"]!.AsObject().First().Value!.AsObject();
                node[node.First(x => x.Key.Equals("until", StringComparison.OrdinalIgnoreCase)).Key] = now.AddDays(-1);
                return true;
            });
            RewardDeliveryTests.End(h, h.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!.ToString(), false, Host, Guest);
            // Send queues callbacks. Drain both original frames before admitting retries.
            Require(PickupShareTests.Eventually(() => Volatile.Read(ref dropped) == 2), "initial deliveries not dropped");
            var blocker = h.Store.FilePath! + ".tmp";
            Directory.CreateDirectory(blocker);
            g.Drop = null;
            try
            {
                h.Settlements.Retry(now);
                Require(PickupShareTests.Eventually(() => XP(g) == xp + 75), "fresh delivery blocked");
            }
            finally { Directory.Delete(blocker); }
            h.Settlements.Retry(now.AddMinutes(1));
        }
        else
        {
            RewardDeliveryTests.End(h, id, false, Host, Guest);
            if (name is "absent" or "stale")
            {
                Require(Queue(h) == null, "unseen participant queued");
                return;
            }
            if (name.EndsWith("left"))
            {
                Require(Queue(h)?.Count == 1 && XP(g) == xp, "departed participant lost");
                Join();
                h.Settlements.Retry(now);
            }
        }
        Require(PickupShareTests.Eventually(() => Queue(h) == null && XP(g) == xp + 75), "expected one payout");
    }

    static void CheckIncompleteReports(string root)
    {
        static long Experience(ProfileStore store) => long.Parse(store.Current()["progression"]!["experience"]!.ToString());
        static long Held(ProfileStore store, uint mix) => ProfileStore.Held(store.Current()["inventory"]!["items"]!.AsArray(), mix);
        static long Reward(JsonNode reply, uint mix) => reply["rewards"]!.AsArray()
            .Where(row => row!["mixId"]!.GetValue<uint>() == mix).Sum(row => row!["amount"]!.GetValue<long>());
        static JsonArray Badges(params (long Id, decimal Amount)[] rows)
        {
            var badges = new JsonArray();
            foreach (var row in rows) badges.Add(new JsonObject { ["id32"] = row.Id, ["amount"] = row.Amount });
            return badges;
        }
        static JsonObject Body(string missionId, JsonArray? badges = null)
        {
            var body = new JsonObject
            {
                ["missionId"] = missionId, ["difficultyType"] = 5, ["missionSuccess"] = true,
                ["participants"] = new JsonArray(new JsonObject { ["platformAccountId"] = Host.ToString() })
            };
            if (badges != null) body["badges"] = badges;
            return body;
        }
        static bool HasPaid(ProfileStore store, string missionId) =>
            store.Current()["progression"]!["paidMissions"] is JsonArray paid && paid.Any(id => id!.GetValue<string>() == missionId);

        // /Mission/RewardEntries is the API table used to explain the same badge amounts; check it on its own.
        var entries = LocalBackend.LoadStartupFixtures()["/Mission/RewardEntries"].GetProperty("badges");
        Require(entries.GetArrayLength() == 50, "RewardEntries count");
        JsonElement Entry(long id) => entries.EnumerateArray().Single(row => row.GetProperty("id32").GetInt64() == id);
        var sideEntry = Entry(185689788);
        Require(sideEntry.GetProperty("influence").GetInt32() == 40 &&
            sideEntry.GetProperty("itemRewards")[0].GetProperty("mixId").GetUInt32() == MissionService.RequisitionMixId &&
            sideEntry.GetProperty("itemRewards")[0].GetProperty("amount").GetInt32() == 200, "RewardEntries side row");
        var stepEntry = Entry(2320144617);
        Require(stepEntry.GetProperty("influence").GetInt32() == 0 &&
            stepEntry.GetProperty("itemRewards")[0].GetProperty("mixId").GetUInt32() == MissionService.MedalsMixId &&
            stepEntry.GetProperty("itemRewards")[0].GetProperty("amount").GetInt32() == 8, "RewardEntries step row");
        var timeEntry = Entry(1449100876);
        Require(timeEntry.GetProperty("amount").GetInt32() == 2 && timeEntry.GetProperty("influence").GetInt32() == 1 &&
            timeEntry.GetProperty("itemRewards")[0].GetProperty("amount").GetInt32() == 4, "RewardEntries time row");
        // The game shows a kill's penalty, in the mission and on the results screen, only for a price below zero.
        var killEntry = Entry(0x8229B00E);
        Require(killEntry.GetProperty("influence").GetInt32() == 0 &&
            killEntry.GetProperty("itemRewards")[0].GetProperty("mixId").GetUInt32() == MissionService.RequisitionMixId &&
            killEntry.GetProperty("itemRewards")[0].GetProperty("amount").GetInt32() == -25, "RewardEntries kill row");

        using var store = ProfileStore.Open(ReplayProfile(root, "profile"));
        var service = new MissionService(store);
        var fullId = Guid.NewGuid().ToString("D");

        // Full D5 report: (100 + 3*20 + 40 + 86*1) * 1.75 = 500.5 -> 500;
        // (500 + 3*150 + 200 + 86*4 - 7*25) * 1.75 = 2308.25 -> 2308; step 2320144617 pays 8.
        long xp0 = Experience(store), r0 = Held(store, MissionService.RequisitionMixId), m0 = Held(store, MissionService.MedalsMixId);
        var fullBody = Body(fullId, Badges((889185878, 1), (4283980414, 3), (185689788, 1), (1449100876, 86), (2183770126, 7), (2320144617, 1)));
        var fullReply = service.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(fullBody)).Reply;
        Require(fullReply["experience"]!.GetValue<long>() == 500, "full XP");
        Require(Reward(fullReply, MissionService.RequisitionMixId) == 2308, "full R");
        Require(Reward(fullReply, MissionService.MedalsMixId) == 8, "full medals");
        Require(Experience(store) == xp0 + 500 && Held(store, MissionService.RequisitionMixId) == r0 + 2308 &&
            Held(store, MissionService.MedalsMixId) == m0 + 8, "full balance");
        Require(HasPaid(store, fullId), "full paid receipt");

        // No badges: standard schedule at D5: base 500 XP, 200*5 R, 5 medals, no multiplier.
        xp0 = Experience(store); r0 = Held(store, MissionService.RequisitionMixId); m0 = Held(store, MissionService.MedalsMixId);
        var noBadgeId = Guid.NewGuid().ToString("D");
        var noBadgeReply = service.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(Body(noBadgeId))).Reply;
        Require(noBadgeReply["experience"]!.GetValue<long>() == 500, "no-badge XP");
        Require(Reward(noBadgeReply, MissionService.RequisitionMixId) == 1000, "no-badge R");
        Require(Reward(noBadgeReply, MissionService.MedalsMixId) == 5, "no-badge medals");
        Require(noBadgeReply["multipliers"]!.AsArray().Count == 0, "no-badge multiplier");
        Require(Experience(store) == xp0 + 500 && Held(store, MissionService.RequisitionMixId) == r0 + 1000 &&
            Held(store, MissionService.MedalsMixId) == m0 + 5, "no-badge balance");
        Require(HasPaid(store, noBadgeId), "no-badge paid receipt");

        // Unknown badge rows among the known rows: ReadRows drops them, so the known rows keep the full payout.
        xp0 = Experience(store); r0 = Held(store, MissionService.RequisitionMixId); m0 = Held(store, MissionService.MedalsMixId);
        var unknownId = Guid.NewGuid().ToString("D");
        var unknownBody = Body(unknownId, Badges((42424242, 99), (889185878, 1), (4283980414, 3), (185689788, 1),
            (1449100876, 86), (2183770126, 7), (2320144617, 1), (987654321, 1)));
        var unknownReply = service.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(unknownBody)).Reply;
        Require(unknownReply["experience"]!.GetValue<long>() == 500, "unknown-row XP");
        Require(Reward(unknownReply, MissionService.RequisitionMixId) == 2308, "unknown-row R");
        Require(Reward(unknownReply, MissionService.MedalsMixId) == 8, "unknown-row medals");
        Require(Experience(store) == xp0 + 500 && Held(store, MissionService.RequisitionMixId) == r0 + 2308 &&
            Held(store, MissionService.MedalsMixId) == m0 + 8, "unknown-row balance");
        Require(HasPaid(store, unknownId), "unknown-row paid receipt");

        // Lost missions pay for what was done, without medals, whatever row the report has; difficulty 11 has rows of its own.
        // Expected pay: the rows' sum times the difficulty's factor.
        foreach (var (name, difficulty, won, badges, xp, req, medals) in new (string, int, bool, JsonArray?, long, long, long)[]
        {
            ("lost D7", 7, false, Badges((1748229498, 1), (1595769879, 2), (2701252726, 3), (2183770126, 2)), 225, 1375, 0),
            ("lost with a medal row", 5, false, Badges((1748229498, 2), (2320144617, 1)), 175, 700, 0),
            ("lost, more kills than pay", 7, false, Badges((1748229498, 1), (2183770126, 20)), 125, 0, 0),
            ("lost with nothing done", 7, false, Badges((42424242, 3)), 0, 0, 0),
            ("lost without a report", 7, false, null, 400, 0, 0),
            // Exterminate is 100 a level, so this mission has 832 before the kills: 34 of them (850) take it to 0, 33 leave 7.
            ("won D5, more kills than pay", 5, true, Badges((280848384, 1), (1449100876, 58), (2183770126, 34), (0xB7177842, 5), (3973473708, 2)), 346, 0, 6),
            ("won D5, fewer kills than pay", 5, true, Badges((280848384, 1), (1449100876, 58), (2183770126, 33), (0xB7177842, 5), (3973473708, 2)), 346, 12, 6),
            // A blitz pays 25 and 125 a level, as the message in the mission says.
            ("won D4, a blitz", 4, true, Badges((137631288, 1), (0x154BD1BC, 4), (1748229498, 1), (3973473708, 1), (1150782017, 1), (1449100876, 37)), 318, 1422, 3),
            ("won D5, a blitz", 5, true, Badges((1495751876, 1), (0x154BD1BC, 5), (3973473708, 1), (1150782017, 2), (3900407341, 1), (1449100876, 11)), 326, 1696, 4),
            ("lost D7, a special objective part done", 7, false, Badges((0xB7177842, 3.5m), (2183770126, 2)), 175, 750, 0),
            // A Hive Lord is 222 XP before the factor and no requisition, once: a report that names more pays nothing for it.
            ("won D7, a Hive Lord", 7, true, Badges((889185878, 1), (0xADDD8C40, 1), (1376484766, 1)), 805, 1250, 6),
            ("lost D10, a Hive Lord", 10, false, Badges((0xADDD8C40, 1)), 888, 0, 0),
            ("won D7, two Hive Lords", 7, true, Badges((889185878, 1), (0xADDD8C40, 2), (1376484766, 1)), 250, 1250, 6),
            ("won D11", 11, true, Badges((889185878, 1), (3973473708, 4), (2995790519, 1)), 1080, 4200, 20),
            ("lost D11", 11, false, Badges((1748229498, 1)), 300, 1200, 0)
        })
        {
            xp0 = Experience(store); r0 = Held(store, MissionService.RequisitionMixId); m0 = Held(store, MissionService.MedalsMixId);
            var body = Body(Guid.NewGuid().ToString("D"), badges);
            (body["difficultyType"], body["missionSuccess"]) = (difficulty, won);
            var reply = service.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(body)).Reply;
            Require(reply["experience"]!.GetValue<long>() == xp && Reward(reply, MissionService.RequisitionMixId) == req && Reward(reply, MissionService.MedalsMixId) == medals, name);
            Require(Experience(store) == xp0 + xp && Held(store, MissionService.RequisitionMixId) == r0 + req && Held(store, MissionService.MedalsMixId) == m0 + medals, name + " balance");
            var factor = reply["multipliers"]!.AsArray().SingleOrDefault()?["factor"]!.GetValue<decimal>();
            Require(factor == (badges == null ? null : difficulty switch { 4 => 1.5m, 5 => 1.75m, 7 => 2.5m, 10 => 4m, _ => 6m }), name + " multiplier");
        }
        var card = service.Handle("/Operation/Create", JsonSerializer.SerializeToElement(new { operations = new[] { new { id = 77, difficulty = 11, missions = new[] { 1, 2, 3 } } } })).Reply;
        Require(card["operations"]![0]!["rewards"]![0]!["amount"]!.GetValue<long>() == 14 + 17 + 20, "D11 operation medals");

        // Repeated End for the first mission id returns zero and changes neither the balance nor the receipt list.
        xp0 = Experience(store); r0 = Held(store, MissionService.RequisitionMixId); m0 = Held(store, MissionService.MedalsMixId);
        var repeatReply = service.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(fullBody)).Reply;
        Require(repeatReply["experience"]!.GetValue<long>() == 0, "repeat XP");
        Require(repeatReply["rewards"]!.AsArray().Count == 0 && repeatReply["lootedItemRewards"]!.AsArray().Count == 0, "repeat rewards");
        Require(Experience(store) == xp0 && Held(store, MissionService.RequisitionMixId) == r0 &&
            Held(store, MissionService.MedalsMixId) == m0, "repeat balance");
        Require(store.Current()["progression"]!["paidMissions"]!.AsArray().Count(id => id!.GetValue<string>() == fullId) == 1, "repeat receipt");
    }

    static void Mastery(Machine h, Machine g, RegisteredItems items, string file, string id, string name, DateTime now)
    {
        var xp = XP(g);
        var mod = RegisteredItems.PackageFor(3391943729, 0xAA035309, 0x32895C2A);
        int displays = 0, deliveries = 0;
        g.Drop = f => { if (f.Type == MissionRewardShare.WeaponFrameType) Interlocked.Increment(ref deliveries); return false; };
        h.Drop = f =>
        {
            if (f.Type == MissionRewardShare.DisplayType && f.Count == 4) return Interlocked.Increment(ref displays) == 1 && name == "display";
            return f.Type == MissionRewardShare.AckType && name == "ack" && displays < 2;
        };
        var body = JsonSerializer.SerializeToElement(new
        {
            missionId = id, difficultyType = 1, missionSuccess = false,
            participants = new[] { Host, Guest }.Select(account => new
            {
                platformAccountId = account.ToString(),
                progressedPackages = new[] { new { id32 = name == "unknown" ? mod : Gun } }
            })
        });
        var reply = h.Missions.Handle("/Operation/Mission/end", body).Reply;
        Require(XP(g) == xp + 75, "base payout");
        if (name == "unknown")
        {
            File.WriteAllText(file, JsonSerializer.Serialize(new { format = 1, items = new[] { new { mixId = 0x32895C2A, copyOf = 0xAA035309u, mod = "test" } } }));
            Require(items.Track(mod) != null, "registration");
            const string section = "coopDeferredMasteryV1";
            Require(g.Store.TryGetResponse("/Progression", out var served) && !served.TryGetProperty(section, out _), "debt leaked");
            var blocker = g.Store.FilePath! + ".tmp";
            Directory.CreateDirectory(blocker);
            try { g.Settlements.Retry(now); }
            finally { Directory.Delete(blocker); }
            Require(g.Store.Current()["progression"]![section] != null, "lost debt after failed save");
            g.Settlements.Retry(now.AddMinutes(1));
            g.Settlements.Retry(now.AddMinutes(2));
            Require(g.Store.Current()["progression"]![section] == null, "debt not cleared");
            var entry = items.Track(mod)!.Entry(g.Store.Current()["progression"]!.AsObject());
            Require(entry["progress"]?.ToString() == "75", "missing deferred weapon XP");
        }
        else
        {
            if (name == "display")
                Require(deliveries == 1 && reply["progressionPackageUpdates"]!.AsArray().Count == 2, "lost display not recovered independently");
            else h.Settlements.Retry(now);
            Require(PickupShareTests.Eventually(() => displays == 2 && Queue(h) == null), "missing saved display on retry");
            Require(WeaponMastery.Vanilla(Gun)!.Entry(g.Store.Current()["progression"]!.AsObject())["progress"]!.ToString() == "75", "duplicate XP");
        }
        Require(XP(g) == xp + 75, "duplicate payout");
    }
}
