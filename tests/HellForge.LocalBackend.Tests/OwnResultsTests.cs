using System.Collections.Concurrent;
using System.IO.Pipes;
using System.Text;
using System.Text.Json;
using HellForge.Core;
using HellForge.LocalBackend;
using HellForge.LocalBackend.Multiplayer;

// A joiner's game is told what its own player earned in the host's mission (OwnResults, live pipe line "payout"): this
// player's numbers and weapons, once a mission, and before the host's backend hears that the joiner was paid.
static class OwnResultsTests
{
    const ulong Host = 76561190000000021, Guest = 76561190000000022;
    const uint Side = 1748229498, FirstOfD7 = 1376484766, Weapon = 1350237306;

    public static void Run(string root, Action<bool, string> check)
    {
        var log = new ConcurrentQueue<string>();
        var network = new InMemoryNetwork();
        var table = new RewardTable();
        table.SetPrice(RewardKind.SideObjective, 500, 1000);
        table.SetMedals(7, 1, 20);
        var run = "own" + Guid.NewGuid().ToString("N")[..12];
        var server = new LiveEditServer(run);
        server.Start();
        using var game = new NamedPipeClientStream(".", LiveEditServer.PipeName(run), PipeDirection.InOut);
        game.Connect(5000);
        var writer = new StreamWriter(game, new UTF8Encoding(false)) { NewLine = "\n", AutoFlush = true };
        var reader = new StreamReader(game, new UTF8Encoding(false));
        writer.WriteLine($"hello\t{LiveEditServer.Protocol}\t{StatsSchema.Current.Build}\t{StatsSchema.Fingerprint}");
        check(PickupShareTests.Eventually(() => server.Connected), "The game did not connect.");
        using var host = new PickupShareTests.Machine(network, Host, log, Path.Combine(root, "own-results-host"));
        using var guest = new PickupShareTests.Machine(network, Guest, log, Path.Combine(root, "own-results-guest"), rewards: new(table, EvidenceLogTests.Unwritable(root, "own-results.log").Write), live: server);
        host.Lobby.FromLocal(MultiplayerTests.Create("create", Host));
        check(host.Inbox.TryTake(out var created, TimeSpan.FromSeconds(5)), "No lobby.");
        guest.Lobby.FromLocal(MultiplayerTests.Join("join", Guest, created!.Text(4)));
        check(PickupShareTests.Eventually(() => host.Settlements.PeerConfirmed(Guest) && guest.Settlements.PeerConfirmed(Host)), "The guest did not join.");

        string End(int difficulty, bool won)
        {
            var mission = (string)host.Missions.Handle("/Operation/Mission/Start", JsonSerializer.SerializeToElement(new { })).Reply["missionId"]!;
            host.Missions.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(new
            {
                missionId = mission, difficultyType = difficulty, missionSuccess = won,
                participants = new[] { Host, Guest }.Select(id => new { platformAccountId = id.ToString(), progressedPackages = new[] { new { id32 = Weapon } } }),
                badges = won ? new[] { new { id32 = Side, amount = 2 }, new { id32 = FirstOfD7, amount = 1 } } : [new { id32 = Side, amount = 2 }]
            }));
            return mission;
        }
        string[] Told()
        {
            var line = reader.ReadLineAsync();
            check(line.Wait(TimeSpan.FromSeconds(5)), "The guest's game was told nothing.");
            var fields = line.Result!.Split('\t');
            writer.WriteLine($"{fields[1]}\tok\tnow");
            return fields;
        }
        // D7, two side objectives: the guest's 1000 XP and 2000 requisition x 2.5 and 20 medals, where the host's are 250, 1000 and 6
        var first = End(7, true);
        var told = Told();
        check(told[0] == "payout" && string.Join(' ', told[2..8]) == $"{first} 2500 5000 20 1155577500 2.5" && told[8].StartsWith(Weapon + ":", StringComparison.Ordinal),
            "The guest's game was told " + string.Join('|', told));
        // D1 has no multiplier, and a lost mission no medals
        var second = End(1, false);
        told = Told();
        check(string.Join(' ', told[2..8]) == $"{second} 1000 2000 0 0 1", "The guest's game was told " + string.Join('|', told));
        check(PickupShareTests.Eventually(() => log.Count(line => line.EndsWith("the game received this player's own; modloader.log says which are shown.", StringComparison.Ordinal)) == 2), "The log does not say that the game has the numbers.");
        // the host tells nothing of its own: only the guest has a line, and a delivery sent again pays and tells nothing
        guest.Settlements.Retry(DateTime.UtcNow.AddMinutes(1));
        host.Settlements.Retry(DateTime.UtcNow.AddMinutes(1));
        var more = reader.ReadLineAsync();
        check(!more.Wait(TimeSpan.FromMilliseconds(400)), "The guest's game was told of a mission twice.");
        game.Dispose();
        server.DisposeAsync().AsTask().Wait(TimeSpan.FromSeconds(5));
    }
}
