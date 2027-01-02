using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend;

// A weapon a code mod registers (the gold Liberator) gets its own children, mastery package, progress and inventory.
static class RegisteredItemsTests
{
    const uint Liberator = 0xAA035309, Gold = 0x32895C2A;

    public static void Run(string root, Action<bool, string> check)
    {
        // The client's child hash, pinned to real catalogue data: Liberator child 2309820280 is attachment 3441477456.
        check(RegisteredItems.WeaponChild(3441477456, Liberator) == 2309820280, "Weapon child hash differs from the client's.");
        check(RegisteredItems.Attachment(2309820280, Liberator) == 3441477456, "Weapon child hash does not invert.");
        // The mod loader names the same package in the weapon's customization record (registry.c Rehome): 2800332670.
        check(RegisteredItems.PackageFor(3391943729, Liberator, Gold) == 2800332670, "Mastery package id differs from the mod loader's.");
        // Read where the mod loader writes them: the run, or a sandboxed game's run/game (its only writable folder)
        var run = Path.Combine(root, "run");
        check(RegisteredItems.PathFor(Path.Combine(run, "backend"), sandboxed: false) == Path.Combine(Path.GetFullPath(run), "registered-items.json") &&
              RegisteredItems.PathFor(Path.Combine(run, "backend"), sandboxed: true) == Path.Combine(Path.GetFullPath(run), "game", "registered-items.json"),
            "Registered items are read from the run, or sandboxed from its game folder.");

        var fixtures = LocalBackend.LoadStartupFixtures();
        var folder = Path.Combine(root, "registered-items");
        Directory.CreateDirectory(folder);
        var file = Path.Combine(folder, "registered-items.json");
        File.WriteAllText(file, $$"""{"format":1,"items":[{"mixId":{{Gold}},"copyOf":{{Liberator}},"mod":"test","unit":"test/gold"}]}""");
        var items = new RegisteredItems(file) { Source = path => fixtures.TryGetValue(path, out var body) ? body : null };

        var catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        var baseChildren = catalogue.OfType<JsonObject>().Where(i => (uint?)i["parentId"] == Liberator).Select(i => (uint)i["mixId"]!).ToList();
        var at = catalogue.Select((item, index) => (item, index)).First(x => (uint)x.item!["mixId"]! == Gold).index;
        var goldChildren = catalogue.Skip(at + 1).TakeWhile(i => (uint?)i!["parentId"] == Gold).Select(i => (uint)i!["mixId"]!).ToList();
        check(baseChildren.Count > 0 && goldChildren.Count == baseChildren.Count, "The registered weapon's children were not copied after it.");
        check(goldChildren.SequenceEqual(baseChildren.Select(c => RegisteredItems.Rehome(c, Liberator, Gold))), "Children are not re-hashed under the weapon.");
        check(catalogue.Skip(at + 1).Take(goldChildren.Count).All(i => (uint)i!["itemId"]! == RegisteredItems.Attachment((uint)i["mixId"]!, Gold)),
            "A copied child's itemId is not its attachment (the client's attachment list matches on it).");

        var packages = (JsonArray)JsonNode.Parse(items.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!;
        var mastery = packages.OfType<JsonObject>().Where(p => (int)p["type"]! == 2 && ((JsonArray)p["requiredItems"]!).Any(r => (uint)r! == Gold)).ToList();
        check(mastery.Count == 1, "The registered weapon has no mastery package.");
        var unlocks = mastery[0]["levels"]!.AsArray().SelectMany(l => l!["unlockableItems"]!.AsArray()).Select(u => (uint)u!["mixId"]!).ToList();
        check(unlocks.Count > 0 && unlocks.All(goldChildren.Contains), "The mastery package does not unlock the weapon's own children.");

        var basePackage = packages.OfType<JsonObject>().First(p => (int)p["type"]! == 2 && ((JsonArray)p["requiredItems"]!).Any(r => (uint)r! == Liberator));
        var progression = JsonSerializer.SerializeToElement(new { experience = 1, packageProgress = new[] { new { id32 = (uint)basePackage["id32"]!, level = 7, progress = 3, sortOrder = 0, claimedLevels = Array.Empty<int>() } } });
        var progress = JsonNode.Parse(items.Apply("/Progression", progression).GetRawText())!["packageProgress"]!.AsArray();
        check(!progress.Any(e => (uint)e!["id32"]! == (uint)mastery[0]["id32"]!), "The registered weapon took its base's level: a whole copy starts at the lowest.");

        var held = JsonSerializer.SerializeToElement(new { items = new object[] { new { mixId = baseChildren[0], amount = 1, isDiscovered = true } } });
        var inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(Gold) && !inventory.Contains(goldChildren[0]), "The inventory lacks the weapon, or mirrors what its base holds.");

        // An attachment a mod adds (attachments.c), a copy of Liberator attachment 3441477456 offered on the gold one: its
        // child of the gold Liberator in that weapon's run, held with the weapon, a level 1 reward of its mastery package;
        // a weapon it is not offered on gets none.
        const uint Drum = 0x0D12A001;
        File.WriteAllText(file, $$"""{"format":1,"items":[{"mixId":{{Gold}},"copyOf":{{Liberator}},"mod":"test","unit":"test/gold"}],"attachments":[{"mixId":{{Drum}},"copyOf":3441477456,"weapons":[{{Gold}}]}]}""");
        catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        at = catalogue.Select((item, index) => (item, index)).First(x => (uint)x.item!["mixId"]! == Gold).index;
        var goldRun = catalogue.Skip(at + 1).TakeWhile(i => (uint?)i!["parentId"] == Gold).OfType<JsonObject>().ToList();
        var drumChild = goldRun.SingleOrDefault(i => (uint)i["itemId"]! == Drum);
        check(drumChild != null && (uint)drumChild["mixId"]! == RegisteredItems.WeaponChild(Drum, Gold) && goldRun.Count == baseChildren.Count + 1 &&
            !catalogue.OfType<JsonObject>().Any(i => (uint)i["itemId"]! == Drum && (uint?)i["parentId"] != Gold),
            "The attachment is not a child of the gold Liberator alone, in its run.");
        inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(RegisteredItems.WeaponChild(Drum, Gold)), "The attachment's child is not held with the weapon.");
        // and a level 1 reward in the gold Liberator's mastery package, once: the customize screen lists only those
        packages = (JsonArray)JsonNode.Parse(items.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!;
        var goldFirst = packages.OfType<JsonObject>().First(p => (int)p["type"]! == 2 && ((JsonArray)p["requiredItems"]!).Any(r => (uint)r! == Gold))["levels"]!
            .AsArray().OfType<JsonObject>().First(l => (int)l["level"]! == 1);
        check(goldFirst["rewards"]!.AsArray().Count(r => (int)r!["type"]! == 1 && (uint)r["id32"]! == RegisteredItems.WeaponChild(Drum, Gold)) == 1,
            "The gold Liberator's mastery package does not reward the attachment's child at level 1, once.");
        // A base no weapon offers in the catalogue (a fixed underbarrel) still gets its child, patterned on one of the
        // weapon's base's own children, and its reward
        const uint Fixed = 0x0D12A002, NoChildren = 0x0BAD0002;
        File.WriteAllText(file, $$"""{"format":1,"items":[{"mixId":{{Gold}},"copyOf":{{Liberator}},"mod":"test","unit":"test/gold"}],"attachments":[{"mixId":{{Fixed}},"copyOf":{{NoChildren}},"weapons":[{{Gold}}]}]}""");
        catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        var fixedChild = catalogue.OfType<JsonObject>().SingleOrDefault(i => (uint)i["itemId"]! == Fixed);
        check(fixedChild != null && (uint)fixedChild["mixId"]! == RegisteredItems.WeaponChild(Fixed, Gold) && (uint)fixedChild["parentId"]! == Gold,
            "An attachment whose base has no catalogue child has no child of its weapon.");
        packages = (JsonArray)JsonNode.Parse(items.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!;
        goldFirst = packages.OfType<JsonObject>().First(p => (int)p["type"]! == 2 && ((JsonArray)p["requiredItems"]!).Any(r => (uint)r! == Gold))["levels"]!
            .AsArray().OfType<JsonObject>().First(l => (int)l["level"]! == 1);
        check(goldFirst["rewards"]!.AsArray().Any(r => (int)r!["type"]! == 1 && (uint)r["id32"]! == RegisteredItems.WeaponChild(Fixed, Gold)),
            "An attachment whose base has no catalogue child is not a mastery reward.");

        // Mods may add 1,024 attachments, each a catalogue item on each of its weapons: those past the game's 4,096 items
        // stay out whole and are logged once each, so the catalogue never passes what the game keeps (it would drop the
        // tail unsaid), and only the kept ones are held.
        var (many, roomLeft, lastWeapon, crowd) = Crowd(fixtures);
        File.WriteAllText(file, $$"""{"format":1,{{crowd}}}""");
        var attachmentLog = new List<string>();
        var crowdedAttachments = new RegisteredItems(file) { Source = items.Source, Log = attachmentLog.Add };
        catalogue = (JsonArray)JsonNode.Parse(crowdedAttachments.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        var listed = many.Where(m => catalogue.Any(i => (uint)i!["itemId"]! == m)).ToList();
        check(roomLeft > 0 && catalogue.Count == RegisteredItems.CatalogueCap && listed.SequenceEqual(many.Take(roomLeft)),
            $"The first {roomLeft} attachments fill the catalogue ({listed.Count} listed, {catalogue.Count} items).");
        check(attachmentLog.Count == 10 && attachmentLog.All(l => l.StartsWith("test.many's attachment ", StringComparison.Ordinal) && l.Contains("4096 catalogue items")),
            "Each attachment left out is logged once: " + string.Join(" | ", attachmentLog.Take(2)));
        inventory = JsonNode.Parse(crowdedAttachments.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(RegisteredItems.WeaponChild(many[0], Gold)) && !inventory.Contains(RegisteredItems.WeaponChild(many[^1], lastWeapon)),
            "Only the attachments in the catalogue are held.");

        RegisteredItemsCardsTests.Run(file, fixtures, check);
        Patterns(file, fixtures, check);
        Paints(file, fixtures, check);
        SupportPaints(file, fixtures, check);
        CopiedSupportPaints(file, fixtures, check);

        // A stratagem a code mod adds (stratagems.c): a copy of the Orbital Airburst Strike's item (stable id 1560416221)
        // and its child, the child's itemId being the new stable id. An entry whose base is not known yet waits.
        const uint Strike = 1560416221, Item = 0x1234ABCD, Stable = 0x0BADF00D;
        File.WriteAllText(file, $$"""{"format":1,"items":[{"kind":"stratagem","mixId":{{Item}},"stable":{{Stable}},"copyOfType":83,"copyOf":{{Strike}},"mod":"test","name":"test/s"},{"kind":"stratagem","mixId":7,"stable":8,"copyOfType":83,"copyOf":0,"mod":"test","name":"test/later"}]}""");
        catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        var baseChild = catalogue.OfType<JsonObject>().First(i => (int)i["progressionCategory"]! == 10 && (uint)i["itemId"]! == Strike);
        var newItem = catalogue.OfType<JsonObject>().SingleOrDefault(i => (uint)i["mixId"]! == Item);
        var newChild = catalogue.OfType<JsonObject>().SingleOrDefault(i => (uint?)i["parentId"] == Item);
        check(newItem != null && (int)newItem["progressionCategory"]! == 11 && (uint)newItem["itemId"]! == Item, "The stratagem's item was not added.");
        check(newChild != null && (uint)newChild["itemId"]! == Stable && (uint)newChild["mixId"]! == RegisteredItems.WeaponChild(Stable, Item) &&
            newChild["tags"]!.ToJsonString() == baseChild["tags"]!.ToJsonString(), "The stratagem's child is not its base's under the new stable id.");
        check(!catalogue.OfType<JsonObject>().Any(i => (uint)i["mixId"]! == 7), "A stratagem whose base is not known yet was added.");
        inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(Item), "The inventory lacks the stratagem.");

        // A booster a code mod adds (boosters.c): a copy of Vitality Enhancement's item (BoosterSettings row 1's id) under the
        // new row's id, held; a base that is not a booster is refused.
        const uint Vitality = 0x4233BB28, Booster = 0x0B005700;
        File.WriteAllText(file, $$"""{"format":1,"items":[{"kind":"booster","mixId":{{Booster}},"copyOf":{{Vitality}},"mod":"test","name":"test/b"},{"kind":"booster","mixId":9,"copyOf":{{Strike}},"mod":"test","name":"test/not"}]}""");
        catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        var baseBooster = catalogue.OfType<JsonObject>().First(i => (uint)i["mixId"]! == Vitality);
        var newBooster = catalogue.OfType<JsonObject>().SingleOrDefault(i => (uint)i["mixId"]! == Booster);
        check(newBooster != null && (int)newBooster["progressionCategory"]! == RegisteredItems.BoosterCategory && (uint)newBooster["itemId"]! == Booster &&
            (bool)newBooster["isConsumable"]! == (bool)baseBooster["isConsumable"]!, "The booster's item is not its base's under the new id.");
        check(!catalogue.OfType<JsonObject>().Any(i => (uint)i["mixId"]! == 9), "A booster copying something other than a booster was added.");
        inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(Booster) && !inventory.Contains(9), "The inventory lacks the booster, or holds the refused one.");

        // Difficulty 11 (difficulty.c): its unlock item is a copy of Super Helldive's, held once Super Helldive is.
        const uint SuperHelldive = 2695783738;
        var Hell = HellForge.Core.EngineHash.Id32("test/hell#item");
        File.WriteAllText(file, $$"""{"format":1,"items":[{"kind":"difficulty","mixId":{{Hell}},"copyOf":{{SuperHelldive}},"level":11,"mod":"test","name":"test/hell"}]}""");
        catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        var unlock = catalogue.OfType<JsonObject>().SingleOrDefault(i => (uint)i["mixId"]! == Hell);
        var superUnlock = catalogue.OfType<JsonObject>().Single(i => (uint)i["mixId"]! == SuperHelldive);
        check(unlock != null && (uint)unlock["itemId"]! == Hell && (int)unlock["progressionCategory"]! == (int)superUnlock["progressionCategory"]!,
            "The difficulty's unlock item is not a copy of Super Helldive's.");
        check(!catalogue.OfType<JsonObject>().Any(i => (uint?)i["parentId"] == Hell), "The difficulty's unlock item got children.");
        inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(!inventory.Contains(Hell), "Difficulty 11 was unlocked before Super Helldive.");
        var veteran = JsonSerializer.SerializeToElement(new { items = new object[] { new { mixId = SuperHelldive, amount = 1, isDiscovered = true } } });
        inventory = JsonNode.Parse(items.Apply("/Progression/inventory", veteran).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(Hell), "Difficulty 11 is not unlocked with Super Helldive.");
        var client = JsonNode.Parse(items.Apply("/Configuration/GameClient", fixtures["/Configuration/GameClient"]).GetRawText())!;
        var cap = client["onlineOverrideConfiguration"]!.AsArray().OfType<JsonObject>().Single(o => (uint)o["mixId"]! == RegisteredItems.DifficultyCapOverride);
        check((string)cap["data"]! == "11", "The live game's difficulty cap of 10 still applies.");
        check(MissionService.Rewards.Requisition(11) > MissionService.Rewards.Requisition(10) &&
            MissionService.Rewards.Experience(11, true, 0) > MissionService.Rewards.Experience(10, true, 0), "Difficulty 11 pays no more than 10.");

        // The client drops catalogue items past its capacity, so a weapon registered first (as mods load) still goes in
        // after the difficulty and the stratagem: a large weapon pack loses its last weapons, not level 11 or a stratagem.
        const uint Second = 0x32895C2B;
        File.WriteAllText(file, $$"""
            {"format":1,"items":[
              {"mixId":{{Gold}},"copyOf":{{Liberator}},"mod":"test","unit":"test/gold"},
              {"kind":"stratagem","mixId":{{Item}},"stable":{{Stable}},"copyOfType":83,"copyOf":{{Strike}},"mod":"test","name":"test/s"},
              {"mixId":{{Second}},"copyOf":{{Liberator}},"mod":"test","unit":"test/second"},
              {"kind":"difficulty","mixId":{{Hell}},"copyOf":{{SuperHelldive}},"level":11,"mod":"test","name":"test/hell"}]}
            """);
        check(items.Load().Select(i => i.MixId).SequenceEqual([Gold, Item, Second, Hell]) &&
            RegisteredItems.Prioritized(items.Load()).Select(i => i.MixId).SequenceEqual([Hell, Item, Gold, Second]),
            "Difficulties, then stratagems, then weapons, each kind in the order it registered.");
        catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        int Index(uint mixId) => catalogue.Select((item, index) => (item, index)).Single(x => (uint)x.item!["mixId"]! == mixId).index;
        check(Index(Hell) < Index(Item) && Index(Item) < Index(Gold) && Index(Gold) < Index(Second) &&
            Index(RegisteredItems.WeaponChild(Stable, Item)) == Index(Item) + 1 && (uint?)catalogue[Index(Gold) + 1]!["parentId"] == Gold,
            "In the catalogue: level 11, the stratagem and its child, then each weapon with its children.");

        // The game keeps 4,096 catalogue items (research\catalogue-cap): 25 Liberator copies registered before a stratagem
        // fit only partly. The stratagem goes in, and as many copies as fit whole, each with every child; the rest are
        // logged, never cut through.
        var log = new List<string>();
        var full = new RegisteredItems(file) { Source = items.Source, Log = log.Add };
        var copies = Enumerable.Range(0, 25).Select(i => 0x40000000u + (uint)i).ToList();
        File.WriteAllText(file, "{\"format\":1,\"items\":[" + string.Join(",", copies.Select(c => $$"""{"mixId":{{c}},"copyOf":{{Liberator}},"mod":"test.pack","unit":"test/{{c}}"}""")) +
            $$""",{"kind":"stratagem","mixId":{{Item}},"stable":{{Stable}},"copyOfType":83,"copyOf":{{Strike}},"mod":"test","name":"test/s"}]}""");
        var vanillaCount = fixtures["/Progression/items"].GetArrayLength();
        var fitting = (RegisteredItems.CatalogueCap - vanillaCount - 2) / (baseChildren.Count + 1);
        catalogue = (JsonArray)JsonNode.Parse(full.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        var added = copies.Where(c => catalogue.Any(i => (uint)i!["mixId"]! == c)).ToList();
        check(fitting is > 0 and < 25 && catalogue.Count <= RegisteredItems.CatalogueCap && added.SequenceEqual(copies.Take(fitting)) &&
            catalogue.Any(i => (uint)i!["mixId"]! == Item), $"The stratagem and the first {fitting} copies fit ({added.Count} added, {catalogue.Count} items).");
        check(added.All(c => catalogue.Count(i => (uint?)i!["parentId"] == c) == baseChildren.Count), "Every copy that went in has all of its children.");
        check(log.Count == 25 - fitting && log.All(l => l.StartsWith("test.pack's weapon ", StringComparison.Ordinal) && l.Contains("4096 catalogue items")),
            "Each copy left out is logged once: " + string.Join(" | ", log.Take(2)));
        full.Apply("/Progression/items", fixtures["/Progression/items"]);
        check(log.Count == 25 - fitting, "Asked again, nothing is logged twice.");
        var heldAll = JsonSerializer.SerializeToElement(new { items = new object[] { new { mixId = baseChildren[0], amount = 1, isDiscovered = true } } });
        inventory = JsonNode.Parse(full.Apply("/Progression/inventory", heldAll).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(copies[0]) && !inventory.Contains(copies[^1]) && inventory.Contains(Item), "Only the copies in the catalogue are held.");

        // 4,096 inventory entries: a full inventory takes nothing more, and says so.
        var crowded = JsonSerializer.SerializeToElement(new { items = Enumerable.Range(1, RegisteredItems.InventoryCap).Select(i => new { mixId = (uint)i, amount = 1, isDiscovered = true }) });
        log.Clear();
        var fullHeld = JsonNode.Parse(full.Apply("/Progression/inventory", crowded).GetRawText())!["items"]!.AsArray();
        check(fullHeld.Count == RegisteredItems.InventoryCap && log.Any(l => l.Contains("4096 inventory entries")), "A full inventory takes nothing more: " + string.Join(" | ", log.Take(1)));

        // 256 progression packages: with none left, the weapons stay out (a copy needs its mastery package); the stratagem
        // needs none.
        var packed = (JsonArray)JsonNode.Parse(fixtures["/Progression/ProgressionPackages"].GetRawText())!;
        while (packed.Count < RegisteredItems.PackageCap) packed.Add((JsonNode?)new JsonObject { ["id32"] = 0x7000000u + (uint)packed.Count, ["type"] = 1 });
        var packedElement = JsonSerializer.SerializeToElement(packed);
        log.Clear();
        var noPackages = new RegisteredItems(file) { Source = path => path == "/Progression/ProgressionPackages" ? packedElement : items.Source!(path), Log = log.Add };
        catalogue = (JsonArray)JsonNode.Parse(noPackages.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        check(!copies.Any(c => catalogue.Any(i => (uint)i!["mixId"]! == c)) && catalogue.Any(i => (uint)i!["mixId"]! == Item) &&
            log.Count == 25 && log.All(l => l.Contains("256 progression packages")), "No package left: no weapon copy, the stratagem still: " + string.Join(" | ", log.Take(1)));

        // The loader moved the game's arrays (native/mod-loader/state_moves.c) and says so: every copy goes in, past 4,096
        // items; inventory and packages follow.
        string Pack(string capacity) => "{\"format\":1," + capacity + "\"items\":[" + string.Join(",", copies.Select(c => $$"""{"mixId":{{c}},"copyOf":{{Liberator}},"mod":"test.pack","unit":"test/{{c}}"}""")) + "]}";
        const string Moved = "\"capacity\":{\"items\":40960,\"packages\":1024},";
        var boundary = (RegisteredItems.PackageCap - fixtures["/Progression/ProgressionPackages"].GetArrayLength()) + 5;
        copies = [.. Enumerable.Range(0, Math.Max(boundary, 25)).Select(i => 0x40000000u + (uint)i)];
        JsonArray Served(RegisteredItems registered, string path) => (JsonArray)JsonNode.Parse(registered.Apply(path, fixtures[path]).GetRawText())!;
        File.WriteAllText(file, Pack(Moved));
        log.Clear();
        var moved = new RegisteredItems(file) { Source = items.Source, Log = log.Add };
        catalogue = Served(moved, "/Progression/items");
        var movedPackages = Served(moved, "/Progression/ProgressionPackages");
        check(catalogue.Count == vanillaCount + copies.Count * (baseChildren.Count + 1) && catalogue.Count > RegisteredItems.CatalogueCap && log.Count == 0 &&
            movedPackages.Count > RegisteredItems.PackageCap, $"Moved: every copy is served whole ({catalogue.Count} items, {movedPackages.Count} packages): " + string.Join(" | ", log.Take(1)));
        var crowdedOld = JsonSerializer.SerializeToElement(new { items = Enumerable.Range(1, RegisteredItems.InventoryCap).Select(i => new { mixId = (uint)i, amount = 1, isDiscovered = true }) });
        var heldMoved = JsonNode.Parse(moved.Apply("/Progression/inventory", crowdedOld).GetRawText())!["items"]!.AsArray();
        check(heldMoved.Count == RegisteredItems.InventoryCap + copies.Count && log.Count == 0, "Moved: the inventory holds past 4,096 entries.");
        // A move refused says nothing: the session stays at what the game compiled, and so does any word it cannot trust.
        foreach (var refused in new[] { "", "\"capacity\":{\"items\":100,\"packages\":1024},", "\"capacity\":{\"items\":40960},", "\"capacity\":7," })
        {
            File.WriteAllText(file, Pack(refused));
            var stayed = new RegisteredItems(file) { Source = items.Source, Log = _ => { } };
            check(Served(stayed, "/Progression/items").Count <= RegisteredItems.CatalogueCap && Served(stayed, "/Progression/ProgressionPackages").Count <= RegisteredItems.PackageCap,
                $"No move, no more than the game compiled: '{refused}'.");
        }
        // The word comes after weapons registered (the game has not asked yet): the file's change is what counts.
        File.WriteAllText(file, Pack(""));
        var late = new RegisteredItems(file) { Source = items.Source, Log = _ => { } };
        var before = late.Load().Count;
        File.WriteAllText(file, Pack(Moved));
        check(late.Load().Count == before && Served(late, "/Progression/items").Count > RegisteredItems.CatalogueCap, "A loader's word that comes later counts.");
    }
    // Ten attachments more than the game's own catalogue has room for, each named twice on one of many copies of the
    // Liberator (Gold the first): a weapon's customize screen, the longer list here, has cards for only some of them.
    static (List<uint> Attachments, int RoomLeft, uint LastWeapon, string Json) Crowd(Dictionary<string, JsonElement> fixtures)
    {
        var vanilla = fixtures["/Progression/items"];
        var size = 1 + vanilla.EnumerateArray().Count(i => i.TryGetProperty("parentId", out var parent) && parent.ValueKind == JsonValueKind.Number && parent.GetUInt32() == Liberator);
        var free = RegisteredItems.CatalogueCap - vanilla.GetArrayLength();
        var weapons = Enumerable.Range(0, free / (size + 40)).Select(i => Gold + (uint)i).ToList();
        var roomLeft = free - weapons.Count * size;
        var attachments = Enumerable.Range(0, roomLeft + 10).Select(i => (Id: 0x0D130000u + (uint)i, Weapon: weapons[i % weapons.Count])).ToList();
        return (attachments.Select(a => a.Id).ToList(), roomLeft, attachments[^1].Weapon, $$"""
            "customizeCards":127,
            "items":[{{string.Join(",", weapons.Select(w => $$"""{"mixId":{{w}},"copyOf":{{Liberator}},"mod":"test","unit":"test/gold"}"""))}}],
            "attachments":[{{string.Join(",", attachments.Select(a => $$"""{"mixId":{{a.Id}},"copyOf":3441477456,"mod":"test.many","weapons":[{{a.Weapon}},{{a.Weapon}}]}"""))}}]
            """);
    }

    // A vanilla secondary the loader gave a paint package (registry_paints.c PaintWeapons, "paintItems"), the P-11 Stim
    // Pistol, and a mod's copy of it: each gets the 12 game paints as children in its run, its paint package with them
    // as level 1 rewards and nothing else, that package at level 1, and the paints held with the weapon. A mod pattern
    // copying a game paint goes on them too. The loader moved the game's arrays ("capacity"), so every listed weapon is painted.
    static void Paints(string file, Dictionary<string, JsonElement> fixtures, Action<bool, string> check)
    {
        const uint Stim = 1084288106, Copy = 0x51A9C0DE, Tiger = 0x7163E501, ArcticCamo = 1561483157;
        File.WriteAllText(file, $$"""{"format":1,"capacity":{"items":40960,"packages":1024},"items":[{"mixId":{{Copy}},"copyOf":{{Stim}},"mod":"test","unit":"test/copy"}],"paintItems":[{{Stim}}],"patterns":[{"mixId":{{Tiger}},"copyOf":{{ArcticCamo}},"kind":"weapon","weapons":[{{Copy}}]}]}""");
        var items = new RegisteredItems(file) { Source = path => fixtures.TryGetValue(path, out var body) ? body : null, Log = _ => { } };
        var entries = ((JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!).OfType<JsonObject>().ToList();
        var packages = ((JsonArray)JsonNode.Parse(items.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!).OfType<JsonObject>().ToList();
        foreach (var weapon in new[] { Stim, Copy })
        {
            var at = entries.FindIndex(e => (uint?)e["mixId"] == weapon && e["parentId"] == null);
            var run = entries.Skip(at + 1).TakeWhile(e => (uint?)e["parentId"] == weapon).ToList();
            var paints = RegisteredItems.GamePaints.Select(p => RegisteredItems.WeaponChild(p, weapon)).ToList();
            check(at >= 0 && paints.All(m => run.Any(e => (uint?)e["mixId"] == m && (uint?)e["itemId"] == RegisteredItems.Attachment(m, weapon))),
                $"Weapon {weapon} lacks the game paints as children in its run.");
            var package = packages.SingleOrDefault(p => (uint?)p["id32"] == RegisteredItems.PaintPackage(weapon));
            var rewards = package?["levels"]!.AsArray().SelectMany(l => l!["rewards"]!.AsArray()).Select(r => (uint)r!["id32"]!).ToList() ?? [];
            var unlocks = package?["levels"]!.AsArray().SelectMany(l => l!["unlockableItems"]!.AsArray()).ToList() ?? [];
            var expected = (weapon == Copy ? paints.Append(RegisteredItems.WeaponChild(Tiger, Copy)) : paints).Skip(1);
            check(package != null && (uint)package["requiredItems"]![0]! == weapon && rewards.ToHashSet().SetEquals(expected),
                $"Weapon {weapon}'s paint package does not reward its paints but Default (and its mod pattern) alone.");
            check(unlocks.Count == 1 && (uint)unlocks[0]!["mixId"]! == paints[0] && unlocks[0]!["cost"]!.AsArray().Count == 0,
                $"Weapon {weapon}'s paint package lacks the Default paint as its one free unlockable (the armory's CUSTOMIZE needs one).");
        }
        check(RegisteredItems.PaintPackage(Copy) == RegisteredItems.Rehome(RegisteredItems.PaintPackage(Stim), Stim, Copy),
            "A copy's paint package is not the id the loader renames its base's to (OwnCustomization).");
        var progress = JsonNode.Parse(items.Apply("/Progression", JsonSerializer.SerializeToElement(new { experience = 1 })).GetRawText())!["packageProgress"]!.AsArray();
        check(progress.Any(e => (uint)e!["id32"]! == RegisteredItems.PaintPackage(Stim) && (int)e["level"]! == 1 && e["claimedLevels"] != null),
            "The paint package is not at level 1.");
        var held = JsonSerializer.SerializeToElement(new { items = new object[] { new { mixId = Stim, amount = 1, isDiscovered = true } } });
        var inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(RegisteredItems.GamePaints.All(p => inventory.Contains(RegisteredItems.WeaponChild(p, Stim)) && inventory.Contains(RegisteredItems.WeaponChild(p, Copy))) &&
            inventory.Contains(RegisteredItems.WeaponChild(Tiger, Copy)), "The paints are not held with their weapons.");

        // Within the game's own caps (no "capacity") only a weapon a mod's pattern names is painted, said once: the copy
        // here, not the Stim, and neither when the pattern names no weapon.
        var log = new List<string>();
        foreach (var (weapons, expected) in new[] { ($"{Copy}", new[] { Copy }), ("", Array.Empty<uint>()) })
        {
            File.WriteAllText(file, $$"""{"format":1,"items":[{"mixId":{{Copy}},"copyOf":{{Stim}},"mod":"test","unit":"test/copy"}],"paintItems":[{{Stim}}],"patterns":[{"mixId":{{Tiger}},"copyOf":{{ArcticCamo}},"kind":"weapon","weapons":[{{weapons}}]}]}""");
            var own = new RegisteredItems(file) { Source = items.Source, Log = log.Add };
            packages = ((JsonArray)JsonNode.Parse(own.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!).OfType<JsonObject>().ToList();
            var painted = new[] { Stim, Copy }.Where(w => packages.Any(p => (uint?)p["id32"] == RegisteredItems.PaintPackage(w))).ToList();
            check(painted.SequenceEqual(expected) && log.Count(l => l.StartsWith("only weapons a mod's pattern names get paints", StringComparison.Ordinal)) == 1,
                $"Within the game's own caps {painted.Count} weapons were painted, not {expected.Length}: " + string.Join(" | ", log.Take(2)));
            log.Clear();
        }

        // Mods' attachments are planned before the paints: with more attachments than the catalogue has room for, as many
        // fit as without a painted weapon, and the weapon a pattern names gets no paints (said).
        var (many, roomLeft, _, crowd) = Crowd(fixtures);
        File.WriteAllText(file, $$"""{"format":1,"paintItems":[{{Stim}}],"patterns":[{"mixId":{{Tiger}},"copyOf":{{ArcticCamo}},"mod":"test.tiger","kind":"weapon","weapons":[{{Stim}}]}],{{crowd}}}""");
        var crowded = new RegisteredItems(file) { Source = items.Source, Log = log.Add };
        entries = ((JsonArray)JsonNode.Parse(crowded.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!).OfType<JsonObject>().ToList();
        packages = ((JsonArray)JsonNode.Parse(crowded.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!).OfType<JsonObject>().ToList();
        check(roomLeft > 0 && entries.Count == RegisteredItems.CatalogueCap && many.Where(m => entries.Any(e => (uint?)e["itemId"] == m)).SequenceEqual(many.Take(roomLeft)),
            $"A painted weapon took room from mods' attachments ({entries.Count} items).");
        check(!packages.Any(p => (uint?)p["id32"] == RegisteredItems.PaintPackage(Stim)) && log.Count(l => l.Contains($"weapon {Stim} gets no paints")) == 1,
            "With the catalogue full of mods' attachments the weapon still got paints, or nothing said so.");
    }

    // A support weapon is its stratagem's child (the M-105 Stalwart under its stratagem): its paints come right after it,
    // children of it, then mods' patterns, all held with it when the stratagem is. The APW-1, which its stratagem lists more after, moves
    // behind those items, still under its stratagem, and its paints follow it.
    static void SupportPaints(string file, Dictionary<string, JsonElement> fixtures, Action<bool, string> check)
    {
        const uint Stalwart = 14345846, StalwartItem = 1978117092, StalwartStratagem = 3063635537, Amr = 2207713849;
        const uint Tiger = 0x7163E501, ArcticCamo = 1561483157;
        File.WriteAllText(file, $$"""{"format":1,"capacity":{"items":40960,"packages":1024},"items":[],"paintItems":[{{Stalwart}},{{Amr}}],"patterns":[{"mixId":{{Tiger}},"copyOf":{{ArcticCamo}},"kind":"weapon","weapons":[]}]}""");
        var log = new List<string>();
        var items = new RegisteredItems(file) { Source = path => fixtures.TryGetValue(path, out var body) ? body : null, Log = log.Add };
        var entries = ((JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!).OfType<JsonObject>().ToList();
        var at = entries.FindIndex(e => (uint?)e["mixId"] == StalwartItem);
        var paints = RegisteredItems.GamePaints.Select(p => RegisteredItems.WeaponChild(p, Stalwart)).ToList();
        var after = entries.Skip(at + 1).Take(paints.Count).ToList();
        check(at > 0 && after.Select(e => (uint)e["mixId"]!).ToHashSet().SetEquals(paints) && after.All(e => (uint?)e["parentId"] == StalwartItem) &&
            (at + 2 + paints.Count == entries.Count || entries[at + 2 + paints.Count]["parentId"] == null),
            "The Stalwart's paints and its pattern are not its children right after it, before the next stratagem.");
        var amr = entries.FindIndex(e => (uint?)e["itemId"] == Amr && (uint?)e["progressionCategory"] == 10);
        var amrParent = amr < 0 ? null : (uint?)entries[amr]["parentId"];
        var amrPaints = RegisteredItems.GamePaints.Select(p => RegisteredItems.WeaponChild(p, Amr)).ToList();
        var amrRun = amr < 0 ? [] : entries.Skip(amr + 1).Take(amrPaints.Count).ToList();
        check(amr > 0 && amrParent != null && entries.FindIndex(e => (uint?)e["mixId"] == amrParent) is var top && top >= 0 &&
            entries.Skip(top + 1).Take(amr - top - 1).All(e => (uint?)e["parentId"] == amrParent) &&
            amrRun.Select(e => (uint)e["mixId"]!).ToHashSet().SetEquals(amrPaints) && amrRun.All(e => (uint?)e["parentId"] == (uint?)entries[amr]["mixId"]) &&
            !log.Any(l => l.Contains($"weapon {Amr} gets no paints")),
            "The APW-1 is not last under its stratagem with its paints right after it.");
        var held = JsonSerializer.SerializeToElement(new { items = new object[] { new { mixId = StalwartStratagem, amount = 1, isDiscovered = true } } });
        var inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(StalwartItem) && paints.All(inventory.Contains), "The Stalwart and its paints are not held with its stratagem.");
        var none = JsonSerializer.SerializeToElement(new { items = Array.Empty<object>() });
        inventory = JsonNode.Parse(items.Apply("/Progression/inventory", none).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(!inventory.Contains(StalwartItem) && !inventory.Contains(paints[0]), "The Stalwart's paints are held without its stratagem.");
        // a mod's pattern of a game paint follows the support weapon's paints, under its entry, held with its stratagem,
        // and is a reward of its paint package; every reward of a paint package has its catalogue item
        var packages = (JsonArray)JsonNode.Parse(items.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!;
        var stalwartRewards = packages.OfType<JsonObject>().Where(p => (uint?)p["id32"] == RegisteredItems.PaintPackage(Stalwart))
            .SelectMany(p => p["levels"]!.AsArray()).SelectMany(l => l!["rewards"]!.AsArray()).Select(r => (uint)r!["id32"]!).ToList();
        var tiger = RegisteredItems.WeaponChild(Tiger, Stalwart);
        check(stalwartRewards.Count == RegisteredItems.GamePaints.Length && stalwartRewards.Contains(tiger) &&
            entries.FindIndex(e => (uint?)e["mixId"] == tiger) == at + 1 + paints.Count && entries[at + 1 + paints.Count]["parentId"] is { } tigerParent &&
            (uint)tigerParent == StalwartItem, "The Stalwart's pattern is not a reward of its paint package right after its paints.");
        var amrTiger = RegisteredItems.WeaponChild(Tiger, Amr);
        check(entries.FindIndex(e => (uint?)e["mixId"] == amrTiger) is var amrTigerAt && amrTigerAt == amr + 1 + amrPaints.Count &&
            (uint?)entries[amrTigerAt]["parentId"] == (uint?)entries[amr]["mixId"], "The APW-1's pattern does not follow its paints.");
        var catalogued = entries.Select(e => (uint?)e["mixId"]).ToHashSet();
        var orphans = packages.OfType<JsonObject>().Where(p => (uint?)p["id32"] == RegisteredItems.PaintPackage(Stalwart) || (uint?)p["id32"] == RegisteredItems.PaintPackage(Amr))
            .SelectMany(p => p["levels"]!.AsArray()).SelectMany(l => l!["rewards"]!.AsArray()).Count(r => !catalogued.Contains((uint?)r!["id32"]));
        check(orphans == 0, $"{orphans} rewards of a support weapon's paint package have no catalogue item, an empty customize card.");
        inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(tiger), "The Stalwart's pattern is not held with its stratagem.");
    }

    // A mod's entity copy of a support weapon (HfEntity.own_all), listed in "paintItems" with a paint package of its own,
    // has no catalogue item: it gets one, its paints and a mod's pattern after it, children of it, all held from the start.
    static void CopiedSupportPaints(string file, Dictionary<string, JsonElement> fixtures, Action<bool, string> check)
    {
        const uint Drumfire = 0xEDFE055A, Tiger = 0x7163E501, ArcticCamo = 1561483157;
        File.WriteAllText(file, $$"""{"format":1,"capacity":{"items":40960,"packages":1024},"items":[],"paintItems":[{{Drumfire}}],"patterns":[{"mixId":{{Tiger}},"copyOf":{{ArcticCamo}},"kind":"weapon","weapons":[]}]}""");
        var items = new RegisteredItems(file) { Source = path => fixtures.TryGetValue(path, out var body) ? body : null, Log = _ => { } };
        var entries = ((JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!).OfType<JsonObject>().ToList();
        var at = entries.FindIndex(e => (uint?)e["mixId"] == Drumfire);
        var paints = RegisteredItems.GamePaints.Select(p => RegisteredItems.WeaponChild(p, Drumfire)).Append(RegisteredItems.WeaponChild(Tiger, Drumfire)).ToList();
        var run = at < 0 ? [] : entries.Skip(at + 1).Take(paints.Count).ToList();
        check(at > 0 && entries[at]["parentId"] == null && (uint?)entries[at]["itemId"] == Drumfire &&
            run.Select(e => (uint)e["mixId"]!).ToHashSet().SetEquals(paints) && run.All(e => (uint?)e["parentId"] == Drumfire),
            "The copied support weapon has no item of its own with its paints and pattern right after it.");
        var packages = (JsonArray)JsonNode.Parse(items.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!;
        var rewards = packages.OfType<JsonObject>().Where(p => (uint?)p["id32"] == RegisteredItems.PaintPackage(Drumfire))
            .SelectMany(p => p["levels"]!.AsArray()).SelectMany(l => l!["rewards"]!.AsArray()).Select(r => (uint?)r!["id32"]).ToList();
        var catalogued = entries.Select(e => (uint?)e["mixId"]).ToHashSet();
        check(rewards.Count == 12 && rewards.All(catalogued.Contains), "The copied support weapon's paint package has a reward without a catalogue item.");
        var none = JsonSerializer.SerializeToElement(new { items = Array.Empty<object>() });
        var inventory = JsonNode.Parse(items.Apply("/Progression/inventory", none).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(Drumfire) && paints.All(inventory.Contains), "The copied support weapon, its paints or its pattern are not held.");
    }

    // Patterns a mod adds (patterns.c): a weapon pattern, a copy of Arctic Camo (1561483157) offered on every weapon
    // offering it, gets a child at the end of each weapon's run (the gold Liberator's too), a level 1 reward in each
    // mastery package and is held with its weapon; a unit pattern, a copy of the Pelican's Forest Camo (3520082317), is a
    // copy of its catalogue item right after it under the Pelican, always held. A base the catalogue does not have is said.
    static void Patterns(string file, Dictionary<string, JsonElement> fixtures, Action<bool, string> check)
    {
        const uint Tiger = 0x7163E501, PelicanTiger = 0x7163E502, ArcticCamo = 1561483157, PelicanCamo = 3520082317, Pelican = 2057541119, Unknown = 0x0BAD0001;
        File.WriteAllText(file, $$"""{"format":1,"items":[{"mixId":{{Gold}},"copyOf":{{Liberator}},"mod":"test","unit":"test/gold"}],"attachments":[],"patterns":[{"mixId":{{Tiger}},"copyOf":{{ArcticCamo}},"kind":"weapon","weapons":[]},{"mixId":{{PelicanTiger}},"copyOf":{{PelicanCamo}},"kind":"unit"},{"mixId":7,"copyOf":{{Unknown}},"kind":"unit"}]}""");
        var log = new List<string>();
        var items = new RegisteredItems(file) { Source = path => fixtures.TryGetValue(path, out var body) ? body : null, Log = log.Add };
        var catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        var entries = catalogue.OfType<JsonObject>().ToList();
        var offering = entries.Where(e => (uint?)e["itemId"] == ArcticCamo && e["parentId"] != null).Select(e => (uint)e["parentId"]!).Distinct().ToList();
        var tigers = entries.Where(e => (uint?)e["itemId"] == Tiger).ToList();
        check(offering.Contains(Liberator) && offering.Contains(Gold) && tigers.Count == offering.Count &&
            tigers.All(t => (uint)t["mixId"]! == RegisteredItems.WeaponChild(Tiger, (uint)t["parentId"]!)), $"The weapon pattern is not a child of each of the {offering.Count} weapons offering its base.");
        foreach (var weapon in new[] { Liberator, Gold })
        {
            var at = entries.FindIndex(e => (uint?)e["mixId"] == RegisteredItems.WeaponChild(Tiger, weapon));
            var run = entries.FindLastIndex(e => (uint?)e["parentId"] == weapon);
            check(at == run, $"Weapon {weapon}'s pattern child is not at the end of its run.");
        }
        var skinAt = entries.FindIndex(e => (uint?)e["itemId"] == PelicanCamo && (int?)e["progressionCategory"] == 4);
        var pelicanTiger = RegisteredItems.WeaponChild(PelicanTiger, Pelican);
        check(skinAt >= 0 && (uint?)entries[skinAt + 1]["itemId"] == PelicanTiger && (uint?)entries[skinAt + 1]["mixId"] == pelicanTiger &&
            (int?)entries[skinAt + 1]["progressionCategory"] == 4, "The unit pattern is not a copy of its base skin right after it.");
        check(!entries.Any(e => (uint?)e["itemId"] == 7) && log.Any(l => l.Contains($"the catalogue has no skin {Unknown}")), "A pattern of an unknown skin was served, or not said.");

        var packages = (JsonArray)JsonNode.Parse(items.Apply("/Progression/ProgressionPackages", fixtures["/Progression/ProgressionPackages"]).GetRawText())!;
        foreach (var weapon in new[] { Liberator, Gold })
        {
            var mastery = packages.OfType<JsonObject>().First(p => (int)p["type"]! == 2 && ((JsonArray)p["requiredItems"]!).Any(r => (uint)r! == weapon));
            var first = mastery["levels"]!.AsArray().OfType<JsonObject>().First(l => (int)l["level"]! == 1);
            check(first["rewards"]!.AsArray().Count(r => (int)r!["type"]! == 1 && (uint)r["id32"]! == RegisteredItems.WeaponChild(Tiger, weapon)) == 1,
                $"Weapon {weapon}'s mastery package does not reward its pattern child at level 1, once.");
        }

        var held = JsonSerializer.SerializeToElement(new { items = new object[] { new { mixId = Liberator, amount = 1, isDiscovered = true } } });
        var inventory = JsonNode.Parse(items.Apply("/Progression/inventory", held).GetRawText())!["items"]!.AsArray().Select(i => (uint)i!["mixId"]!).ToList();
        check(inventory.Contains(RegisteredItems.WeaponChild(Tiger, Liberator)) && inventory.Contains(RegisteredItems.WeaponChild(Tiger, Gold)) &&
            inventory.Contains(pelicanTiger), "The patterns are not held with their weapons, or the unit pattern is not held.");
        check(offering.Where(w => w != Liberator && w != Gold).All(w => !inventory.Contains(RegisteredItems.WeaponChild(Tiger, w))), "A pattern is held on a weapon the player does not hold.");

        // named weapons: only those, and one that does not offer the base is said
        File.WriteAllText(file, $$"""{"format":1,"items":[],"patterns":[{"mixId":{{Tiger}},"copyOf":{{ArcticCamo}},"kind":"weapon","weapons":[{{Liberator}},{{Unknown}}]}]}""");
        log.Clear();
        catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
        check(catalogue.OfType<JsonObject>().Where(e => (uint?)e["itemId"] == Tiger).Select(e => (uint)e["parentId"]!).SequenceEqual([Liberator]) &&
            log.Any(l => l.Contains($"weapon {Unknown} does not offer")), "A pattern named on weapons is not on those alone.");

        // a weapon takes 16 mods' patterns, 48 once the loader says its customize screens hold the longer list
        foreach (var (cards, expected) in new[] { ("", RegisteredItems.PatternsPerWeapon), ("\"customizeCards\":127,", RegisteredItems.PatternsPerWeaponLonger) })
        {
            var many = string.Join(",", Enumerable.Range(1, 60).Select(i => $$"""{"mixId":{{0x7163E600 + i}},"copyOf":{{ArcticCamo}},"kind":"weapon","weapons":[{{Liberator}}]}"""));
            File.WriteAllText(file, $$"""{"format":1,{{cards}}"items":[],"patterns":[{{many}}]}""");
            catalogue = (JsonArray)JsonNode.Parse(items.Apply("/Progression/items", fixtures["/Progression/items"]).GetRawText())!;
            var on = catalogue.OfType<JsonObject>().Count(e => (uint?)e["parentId"] == Liberator && (uint?)e["itemId"] is > 0x7163E600u and <= 0x7163E63Cu);
            check(on == expected, $"A weapon took {on} mods' patterns, not {expected} ({(cards.Length > 0 ? "longer list" : "the game's list")}).");
        }
    }
}
