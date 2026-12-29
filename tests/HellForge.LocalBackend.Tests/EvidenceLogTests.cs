using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;

// A reward goes through when its log cannot be written (EvidenceLog), and the log says so once it can be again.
// A joiner's share of a mission is in OwnResultsTests, whose guest is told its own numbers with a log like this one.
static class EvidenceLogTests
{
    // A folder has the log's name, so no line can be written on any system.
    internal static EvidenceLog Unwritable(string root, string name) => new(Directory.CreateDirectory(Path.Combine(root, name)).FullName);

    public static void Run(string root, Action<bool, string> check)
    {
        Mission(root, check);
        Pickup(root, check);
    }

    // The host's own mission: its game gets the reply.
    static void Mission(string root, Action<bool, string> check)
    {
        const string name = "evidence-log-missions.log";
        using var store = ProfileStore.Open(null, "starter");
        var missions = new MissionService(store) { SessionRewards = new(new(), Unwritable(root, name).Write) };
        long End() => (long)missions.Handle("/Operation/Mission/end", JsonSerializer.SerializeToElement(new
        {
            missionId = Guid.NewGuid().ToString(), difficultyType = 1, missionSuccess = true,
            participants = new[] { new { platformAccountId = "11" } }, badges = new[] { new { id32 = 1748229498u, amount = 2 } }
        })).Reply["experience"]!;

        var paid = End();
        check(paid > 0, "A mission whose log line could not be written was not answered.");
        var path = Path.Combine(root, name);
        Directory.Delete(path);
        check(End() == paid, "A mission after the log could be written again was not paid.");
        var lines = File.ReadAllLines(path);
        check(lines.Length == 2 && lines[0].Contains(" 1 line(s) before this could not be written: ") && lines[1].Contains("D1 won"),
            "The log does not say what is missing from it: " + string.Join(" | ", lines));
        End();
        check(File.ReadAllLines(path).Length == 3, "The log names the same dropped line twice.");
    }

    // A pickup: its game gets the reply, and the other players' backends hear of it.
    static void Pickup(string root, Action<bool, string> check)
    {
        const string name = "evidence-log-pickups.log";
        using var store = ProfileStore.Open(null, "starter");
        var relay = new PickupRelay();
        var told = new List<PickupRelay.Pickup>();
        relay.Paid += told.Add;
        var missions = new MissionService(store, relay) { PickupSettings = new MissionPickupSource(null, Unwritable(root, name).Write) };
        int PickUp(long pile)
        {
            var body = JsonSerializer.SerializeToElement(new { missionId = "m1", activityId32 = MissionService.MedalsActivity, objectId = pile, participants = new[] { 11UL, 12UL } });
            return ((JsonArray)missions.Handle("/Operation/Mission/Activity", body).Reply["rewards"]!).Count;
        }

        check(PickUp(1) == 2 && told.Count == 1 && told[0].Pile == 1, "A pickup whose log line could not be written did not reach the other player.");
        var path = Path.Combine(root, name);
        Directory.Delete(path);
        check(PickUp(2) == 2 && told.Count == 2, "A pickup after the log could be written again was not paid.");
        var lines = File.ReadAllLines(path);
        // the first pickup's two: whose amounts count, and the pile
        check(lines.Length == 2 && lines[0].Contains(" 2 line(s) before this could not be written: ") && lines[1].Contains("Medals pile 2"),
            "The log does not say what is missing from it: " + string.Join(" | ", lines));
    }
}
