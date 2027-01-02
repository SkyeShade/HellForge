using System.Text.Json;
using HellForge.LocalBackend;

// The mods' attachments and patterns one weapon takes: as many as its customize screen has cards for.
static class RegisteredItemsCardsTests
{
    const uint Liberator = 0xAA035309, Gold = 0x32895C2A, Silver = 0x32895C2B, Magazine = 1168224318, Muzzle = 1351960918, Ammo = 1005705, ArcticCamo = 1561483157;

    public static void Run(string file, Dictionary<string, JsonElement> fixtures, Action<bool, string> check)
    {
        const uint Mods = 0x0CA20000;
        List<string> log = [];

        // The mods' entries in the catalogue, by weapon, as a new start serves them; log is that start's.
        ILookup<uint, uint> Served(string cards, IEnumerable<string> attachments, IEnumerable<string>? patterns = null)
        {
            File.WriteAllText(file, $$"""{"format":1,{{cards}}"items":[{"mixId":{{Gold}},"copyOf":{{Liberator}},"mod":"test","unit":"test/gold"},{"mixId":{{Silver}},"copyOf":{{Liberator}},"mod":"test","unit":"test/silver"}],"attachments":[{{string.Join(",", attachments)}}],"patterns":[{{string.Join(",", patterns ?? [])}}]}""");
            log = [];
            var items = new RegisteredItems(file) { Source = path => fixtures.TryGetValue(path, out var body) ? body : null, Log = log.Add };
            return items.Apply("/Progression/items", fixtures["/Progression/items"]).EnumerateArray()
                .Where(e => e.TryGetProperty("itemId", out var id) && id.TryGetUInt32(out var item) && item >> 16 == Mods >> 16)
                .ToLookup(e => e.GetProperty("parentId").GetUInt32(), e => e.GetProperty("itemId").GetUInt32() - Mods);
        }
        static string Copy(int id, uint copyOf, params uint[] weapons) =>
            $$"""{"mixId":{{Mods + id}},"copyOf":{{copyOf}},"mod":"test.cards","name":"test/card-{{id}}","kind":"weapon","weapons":[{{string.Join(",", weapons)}}]}""";
        static IEnumerable<string> Copies(int first, int count, uint copyOf) => Enumerable.Range(first, count).Select(i => Copy(i, copyOf, Gold));
        static bool Are(IEnumerable<uint> served, int count) => served.Order().SequenceEqual(Enumerable.Range(0, count).Select(i => (uint)i));
        bool Said(int id, string why) => log.Count == 1 && log[0].StartsWith($"test.cards's attachment test/card-{id} ({Mods + id}) is left out: ", StringComparison.Ordinal) && log[0].Contains(why);

        const string Longer = "\"customizeCards\":127,";
        const int Own = 38, OwnMagazines = 4; // the Liberator's own cards, and its magazines
        const int Room = RegisteredItems.CustomizeCards - Own, LongerRoom = RegisteredItems.LongerCustomizeCards - Own, Magazines = RegisteredItems.PanelCards - OwnMagazines;

        // the game's list: 64 cards, the same attachment left out on a second start
        check(Are(Served("", Copies(0, Room, Magazine))[Gold], Room) && log.Count == 0, $"A weapon did not take {Room} attachments beside its own {Own} cards: {string.Join(" | ", log.Take(2))}");
        for (var start = 0; start < 2; start++)
            check(Are(Served("", Copies(0, Room + 1, Magazine))[Gold], Room) && Said(Room, $"weapon {Gold}'s customize screen shows 64 cards"),
                "The attachment past the game's list was served, or not said by name: " + string.Join(" | ", log.Take(2)));

        // the longer list: 127 cards, 64 on one panel
        var full = Copies(0, Magazines, Magazine).Concat(Copies(Magazines, LongerRoom - Magazines, Muzzle)).ToList();
        check(Are(Served(Longer, full)[Gold], LongerRoom) && log.Count == 0, $"A weapon with the longer list did not take {LongerRoom} attachments.");
        check(Are(Served(Longer, full.Append(Copy(LongerRoom, Muzzle, Gold)))[Gold], LongerRoom) && Said(LongerRoom, "shows 127 cards"),
            "The attachment past the longer list was served, or not said by name.");
        check(Are(Served(Longer, Copies(0, Magazines + 1, Magazine).Append(Copy(Magazines + 1, Muzzle, Gold)))[Gold].Where(i => i != Magazines + 1), Magazines) &&
            Said(Magazines, "a panel of"), "The attachment past a panel's 64 cards was served, or not said by name.");

        // one without a card on one of its weapons goes on none, and the next that fits still goes on; a copy of an item the
        // screen has no panel for takes a card too
        var served = Served("", Copies(0, Room - 1, Magazine).Append(Copy(Room - 1, Ammo, Gold)).Append(Copy(900, Magazine, Silver, Gold)).Append(Copy(901, Magazine, Silver)));
        check(served[Silver].SequenceEqual([901u]) && Are(served[Gold], Room) && Said(900, $"weapon {Gold}"),
            "An attachment without a card on one of its weapons was added to another.");

        // patterns take the cards the attachments leave
        served = Served("", Copies(0, Room - 5, Magazine), Enumerable.Range(500, 6).Select(i => Copy(i, ArcticCamo, Gold)));
        check(served[Gold].Count(i => i >= 500) == 5 && log.Count == 1 && log[0].Contains("pattern test/card-505 "), "Patterns took more cards than the attachments left.");
    }
}
