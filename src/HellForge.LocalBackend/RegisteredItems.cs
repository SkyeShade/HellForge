using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.Core;

namespace HellForge.LocalBackend;

// Weapons code mods register with the HellForge weapon registry (native/mod-loader/registry.c) for this session: the mod
// loader writes <session>/registered-items.json ({"items":[{"mixId","copyOf"}]}) as mods register them, and the
// game's progression data then carries each one as a copy of its base weapon:
//   /Progression/items        the base's catalogue entry under the new id, then copies of its children (attachments etc.);
//   /Progression/ProgressionPackages  a copy of the base's weapon mastery package (type 2) for the new weapon;
//   /Progression              progress in that package, the copy's own (progression.modPackageProgress, ModPackages);
//   /Progression/inventory    the weapon and the children its own progress holds (WeaponMastery.Owned); a base without a
//                             mastery package has nothing to earn them by, so its copy mirrors what the player holds.
// A weapon's children are its own items: a child's itemId is the attachment and its mixId WeaponChild(attachment,
// weapon), the hash the armory's customization screen recomputes from the attachment and the weapon (game.dll
// 0x1493770); the attachment list (0x1370420) matches a child's itemId to the attachment and its parent's itemId to
// the weapon. So the base's children are copied with the same itemId and the mixId re-hashed under the new weapon. A weapon without its own children and mastery package crashed that screen.
// Stratagems code mods add (native/mod-loader/stratagems.c) are entries {"kind":"stratagem","mixId","stable","copyOf"}:
// a stratagem is a catalogue item (progressionCategory 11) with one child (10) whose itemId is the stratagem's stable id
// (StratagemInfo +4, what the loadout checks and saves) and whose mixId is WeaponChild(stable id, item). The base's two
// items (found by its stable id, copyOf) are copied under the new ids, so the new one has the base's level, price and
// traits; the inventory holds the item. copyOf is 0 until the game has loaded its stratagems, and such entries wait.
// A difficulty a mod adds (native/mod-loader/difficulty.c) is {"kind":"difficulty","mixId","copyOf"}: its unlock item,
// a copy of level 10's (copyOf); the inventory holds it only when it holds level 10's, so it unlocks with Super Helldive.
// /Configuration/GameClient carries the live game's cap on the difficulty level (online override 48726272, an int, "10";
// game.dll 0x11EBB40 returns min(its own maximum, the cap)): it is raised to the level the mod added.
// A copy's mastery is all that is saved of a registered item, apart from vanilla data, so a removed mod leaves nothing.
// Premium content (docs/modding/concepts.md "Premium content"): a copy of content the player does not own (OwnsBase), or
// an item of a mod whose declared premium list they do not own (LockedMods), stays out of /Progression/inventory. An
// entry naming a paid or a game id is refused (RegisteredItems.Checks.cs).
public sealed partial class RegisteredItems(string path)
{
    // Name: the name its mod registered it by (a weapon's "unit", a stratagem's "name"), which a mod's warbond names it by.
    public sealed record Item(uint MixId, uint CopyOf, uint Stable = 0, bool IsDifficulty = false, uint Level = 0, string Mod = "", string Name = "",
        bool IsBooster = false)
    {
        public bool IsStratagem => Stable != 0;
        // Weapons: the items with children, mastery packages and progress of their own.
        public bool IsWeapon => !IsStratagem && !IsDifficulty && !IsBooster;
        public string Kind => IsDifficulty ? "difficulty" : IsStratagem ? "stratagem" : IsBooster ? "booster" : "weapon";
    }

    // An attachment a mod added (native/mod-loader/attachments.c): a copy of a vanilla customization item (CopyOf) offered
    // on weapons mods registered. Each weapon gets a child for it, a copy of a vanilla child of the base item, under
    // WeaponChild(attachment, weapon), held whenever the weapon is and a level 1 reward in its mastery package.
    public sealed record ModAttachment(uint MixId, uint CopyOf, IReadOnlyList<uint> Weapons, string Mod = "", string Name = "");

    // The file's "attachments" (none in an older file).
    public static List<ModAttachment> Attachments(byte[] file)
    {
        if (file.Length == 0) return [];
        try
        {
            using var document = JsonDocument.Parse(file);
            if (!document.RootElement.TryGetProperty("attachments", out var list) || list.ValueKind != JsonValueKind.Array) return [];
            var attachments = new List<ModAttachment>();
            foreach (var a in list.EnumerateArray())
                if (a.TryGetProperty("mixId", out var id) && id.TryGetUInt32(out var mixId) && mixId != 0 && a.TryGetProperty("copyOf", out var copy) &&
                    copy.TryGetUInt32(out var copyOf) && a.TryGetProperty("weapons", out var weapons) && weapons.ValueKind == JsonValueKind.Array)
                    attachments.Add(new(mixId, copyOf, [.. weapons.EnumerateArray().Where(w => w.TryGetUInt32(out _)).Select(w => w.GetUInt32())], ModOf(a), NameOf(a, "name")));
            return attachments;
        }
        catch (JsonException) { return []; }
    }

    // The children a weapon holds for the attachments offered on it.
    static IEnumerable<uint> AttachmentChildren(IReadOnlyList<ModAttachment> attachments, uint weapon) =>
        attachments.Where(a => a.Weapons.Contains(weapon)).Select(a => WeaponChild(a.MixId, weapon));

    // A pattern a mod added (native/mod-loader/patterns.c), a copy of a vanilla one (CopyOf). A weapon pattern copies a
    // paint and is offered on Weapons (none: every weapon offering that paint, mods' copies of them included): each gets a
    // child for it, a copy of a vanilla child of the paint under WeaponChild(pattern, weapon), in the weapon's run, a level
    // 1 reward in its mastery package (the customize screen makes cards only from rewards and unlockables, game.dll
    // 0x1493770) and held whenever the weapon is. A unit pattern copies a vehicle, hellpod or Pelican skin: a copy of the
    // skin's catalogue item (progressionCategory 4) under WeaponChild(pattern, the skin's parent) right after it, always
    // held. The game's boot check takes a pick the table knows and the player does not hold back to the default
    // (0x1750870), so a skin needs its held item.
    public sealed record ModPattern(uint MixId, uint CopyOf, bool IsWeapon, IReadOnlyList<uint> Weapons, string Mod = "", string Name = "");

    // A pattern as this session serves it: the weapons its children go on, or a unit pattern's catalogue item.
    public sealed record PatternPlan(ModPattern Pattern, IReadOnlyList<uint> Weapons, uint UnitMixId = 0);

    // Mods' patterns a weapon takes at most, while its customize screen has a card for each (RegisteredItems.Cards.cs): the
    // fullest vanilla weapon has 38 of the 64. With the mod loader's longer list (customize_list.c) the limit is the paint
    // panel's 64 cards, about 12 of them the game's paints.
    public const int PatternsPerWeapon = 16, PatternsPerWeaponLonger = 48;

    // The file's "patterns" (none in an older file).
    public static List<ModPattern> Patterns(byte[] file)
    {
        if (file.Length == 0) return [];
        try
        {
            using var document = JsonDocument.Parse(file);
            if (!document.RootElement.TryGetProperty("patterns", out var list) || list.ValueKind != JsonValueKind.Array) return [];
            var patterns = new List<ModPattern>();
            foreach (var p in list.EnumerateArray())
                if (p.TryGetProperty("mixId", out var id) && id.TryGetUInt32(out var mixId) && mixId != 0 && p.TryGetProperty("copyOf", out var copy) &&
                    copy.TryGetUInt32(out var copyOf) && copyOf != 0 && NameOf(p, "kind") is "weapon" or "unit")
                    patterns.Add(new(mixId, copyOf, NameOf(p, "kind") == "weapon", p.TryGetProperty("weapons", out var weapons) && weapons.ValueKind == JsonValueKind.Array
                        ? [.. weapons.EnumerateArray().Where(w => w.TryGetUInt32(out _)).Select(w => w.GetUInt32())] : [], ModOf(p), NameOf(p, "name")));
            return patterns;
        }
        catch (JsonException) { return []; }
    }

    // The online override capping the difficulty level (its mixId: the client's hash of keys AF218CAC, FAABBEA9).
    public const uint DifficultyCapOverride = 48726272;

    // Responses the copies are made from (the backend's startup bodies), set by LocalBackend.
    public Func<string, JsonElement?>? Source
    {
        get => source;
        set
        {
            lock (gate) (source, vanilla, session) = (value, null, null);
        }
    }

    // The saved progress of mod weapons (ProfileStore.ModProgress), set by LocalBackend.
    public Func<JsonArray?>? ModProgress { get; set; }

    Func<string, JsonElement?>? source;
    readonly object gate = new();
    Vanilla? vanilla;
    Session? session;
    readonly Dictionary<string, (Session Session, string Body, JsonElement Served)> served = [];

    // What the vanilla catalogue and packages say, read once: the game's data does not change in a session, and a large
    // weapon set asked it for every item of every request (research\unlimited-weapons\walls, section 3).
    sealed class Vanilla
    {
        public int Items, Packages;
        public readonly Dictionary<uint, int> Children = [];          // parent -> how many children it has
        public readonly Dictionary<uint, uint> Parents = [];          // child -> parent
        public readonly Dictionary<uint, uint> StratagemItems = [];   // a stratagem's stable id -> its catalogue item
        public readonly Dictionary<uint, uint> Mastery = [];          // weapon -> its mastery package
        public readonly Dictionary<uint, List<uint>> Offering = [];   // a child's itemId (an attachment, a paint) -> the items it is a child of
        public readonly Dictionary<uint, (uint MixId, uint? Parent)> Skins = []; // a unit skin (progressionCategory 4) by its id
        public readonly HashSet<uint> SkinParents = [];
        public readonly HashSet<uint> Ids = [];                       // every item's mixId
        public readonly HashSet<uint> Boosters = [];                  // every booster's item (BoosterCategory)
        public readonly Dictionary<uint, List<uint>> ChildIds = [];   // parent -> its children's mixIds
        public readonly Dictionary<uint, List<uint>> ItemChildren = [];  // a child's itemId -> the children with it
        public readonly Dictionary<uint, List<uint>> ChildItems = []; // parent -> its children's itemIds

        public Vanilla(JsonElement catalogue, JsonElement? packages)
        {
            Items = catalogue.GetArrayLength();
            foreach (var entry in catalogue.EnumerateArray()) AddChild(entry);
            if (packages is not { ValueKind: JsonValueKind.Array } list) return;
            Packages = list.GetArrayLength();
            foreach (var package in list.EnumerateArray()) AddMastery(package);
        }

        static uint? Field(JsonElement entry, string name) => entry.TryGetProperty(name, out var value) && value.TryGetUInt32(out var id) ? id : null;

        void AddChild(JsonElement entry)
        {
            if (Field(entry, "progressionCategory") == 4 && Field(entry, "itemId") is { } skin && Field(entry, "mixId") is { } skinMix)
            {
                Skins.TryAdd(skin, (skinMix, Field(entry, "parentId")));
                if (Field(entry, "parentId") is { } skinParent) SkinParents.Add(skinParent);
            }
            if (Field(entry, "mixId") is { } id) Ids.Add(id);
            if (Field(entry, "progressionCategory") == BoosterCategory && Field(entry, "mixId") is { } booster) Boosters.Add(booster);
            if (Field(entry, "parentId") is not { } parent) return;
            if (Field(entry, "itemId") is { } item) AddOffer(item, parent);
            Children[parent] = Children.GetValueOrDefault(parent) + 1;
            if (Field(entry, "mixId") is { } mixId) AddChildId(mixId, parent, Field(entry, "itemId"));
            if (Field(entry, "progressionCategory") == 10 && Field(entry, "itemId") is { } stable) StratagemItems.TryAdd(stable, parent);
        }

        void AddOffer(uint item, uint parent)
        {
            (Offering.TryGetValue(item, out var on) ? on : Offering[item] = []).Add(parent);
            (ChildItems.TryGetValue(parent, out var has) ? has : ChildItems[parent] = []).Add(item);
        }

        void AddChildId(uint mixId, uint parent, uint? itemId)
        {
            Parents[mixId] = parent;
            (ChildIds.TryGetValue(parent, out var kids) ? kids : ChildIds[parent] = []).Add(mixId);
            if (itemId is { } item) (ItemChildren.TryGetValue(item, out var with) ? with : ItemChildren[item] = []).Add(mixId);
        }

        void AddMastery(JsonElement package)
        {
            if (Field(package, "type") != 2 || Field(package, "id32") is not { } id32 ||
                !package.TryGetProperty("requiredItems", out var required) || required.ValueKind != JsonValueKind.Array) return;
            foreach (var weapon in required.EnumerateArray())
                if (weapon.TryGetUInt32(out var id)) Mastery.TryAdd(id, id32);
        }
    }

    // A registered-items.json as read, and what follows from it. The mod loader adds to the file during a session (and it
    // may hold it open, so its timestamp can lag): the bytes say whether it changed.
    sealed record Session(byte[] File, List<Item> Loaded, IReadOnlyList<Item> Admitted, Dictionary<uint, MasteryTrack> Tracks, Dictionary<uint, MasteryTrack> ByWeapon, Capacity Keeps,
        IReadOnlyList<PatternPlan> Patterns, IReadOnlyList<ModAttachment> Attachments, IReadOnlyList<uint> Painted);

    // Where the mod loader writes them: the game's log folder, which is the session's run (the backend evidence folder's
    // parent) or, sandboxed, the run's game folder, the one the game may write (PlaySession's gameOut). Read from the run,
    // a sandboxed session lost them all: mods' weapons and stratagems, level 11 and the raised difficulty cap.
    public static string PathFor(string evidence, bool sandboxed)
    {
        var run = Path.GetDirectoryName(Path.GetFullPath(evidence))!;
        return Path.Combine(sandboxed ? Path.Combine(run, "game") : run, "registered-items.json");
    }

    // Whether the player may hold a base item; null: every base (no premium rules, as in tests and the development backend).
    public Func<uint, bool>? OwnsBase { get; set; }

    // Mods whose items stay out of the player's inventory (mods-stage's --premium-locked).
    public IReadOnlySet<string> LockedMods { get; set; } = new HashSet<string>();

    // Mods' weapons and stratagems a warbond sells that the player has not bought (ModWarbondService.Withheld): left out of
    // the inventory like a locked item.
    public Func<IReadOnlySet<uint>>? Withheld { get; set; }

    // Catalogue items others add besides these (mods' warbonds' spent counters), which the room counts.
    public int ReservedCatalogue { get; set; }
    // Inventory entries kept for others too (mods' warbonds: a spent counter and a token each).
    public int ReservedInventory { get; set; }

    public IReadOnlyList<Item> Load() => Current().Loaded;
    // The items this session serves (Admitted within what the game keeps now), and the inventory entries the game keeps.
    public IReadOnlyList<Item> Served() => Current().Admitted;
    public int InventoryKept => Current().Keeps.Inventory;
    // The attachments and weapon patterns the game holds for its mods, served or not: what counts toward their shared limit.
    public int ModAttachments()
    {
        var bytes = ReadFile();
        return Attachments(bytes).Count + Patterns(bytes).Count(p => p.IsWeapon);
    }

    Vanilla? Game()
    {
        if (vanilla != null) return vanilla;
        if (source?.Invoke("/Progression/items") is not { ValueKind: JsonValueKind.Array } catalogue) return null;
        return vanilla = new Vanilla(catalogue, source("/Progression/ProgressionPackages"));
    }

    Session Current()
    {
        var bytes = ReadFile();
        lock (gate)
        {
            if (session != null && bytes.AsSpan().SequenceEqual(session.File)) return session;
            var loaded = Parse(bytes);
            var keeps = Keeps(bytes);
            var admitted = Admitted(Prioritized(Checked(loaded)), keeps);
            Dictionary<uint, MasteryTrack> tracks = [], byWeapon = [];
            if (Game() is { } game)
                foreach (var item in admitted.Where(i => i.IsWeapon))
                    if (game.Mastery.TryGetValue(item.CopyOf, out var basePackage) && WeaponMastery.Definition(basePackage) is { } definition)
                    {
                        var track = new MasteryTrack(WeaponIds.PackageFor(basePackage, item.CopyOf, item.MixId), definition,
                            id => game.Parents.TryGetValue(id, out var parent) && parent == item.CopyOf ? Rehome(id, item.CopyOf, item.MixId) : id, item);
                        tracks[track.Package] = track;
                        byWeapon[item.MixId] = track;
                    }
            // Attachments before the paints: a mod asked for them, and the paints go on every listed weapon unasked.
            var paintable = PaintItems(bytes);
            var cards = CustomizeCardsIn(bytes);
            var cardRoom = new CardRoom(Game(), admitted, paintable, cards);
            var attachments = PlanAttachments(Checked(Attachments(bytes), admitted), admitted, keeps, cardRoom, out var attachmentItems);
            var patterns = Checked(Patterns(bytes), admitted);
            var painted = PlanPaints(paintable, admitted, keeps, attachmentItems, patterns, out var paintItems);
            var perWeapon = new PatternRoom(cards == LongerCustomizeCards ? PatternsPerWeaponLonger : PatternsPerWeapon, cardRoom);
            return session = new Session(bytes, loaded, admitted, tracks, byWeapon, keeps,
                PlanPatterns(patterns, admitted, keeps, paintItems + attachmentItems, perWeapon, painted), attachments, painted);
        }
    }

    // The catalogue items left after the game's own, the admitted items and those reserved for others; no limit without
    // the vanilla catalogue (Source).
    int CatalogueRoom(Vanilla? game, IReadOnlyList<Item> admitted, Capacity keeps) =>
        game == null ? int.MaxValue : keeps.Items - game.Items - ReservedCatalogue - admitted.Sum(i => Cost(game, i));

    // The attachments that fit, in the order mods added them: each with its child on every admitted weapon it is offered
    // on (AddAttachmentChildren), whole within the catalogue's room after the items and each weapon's cards, or left out
    // (said). An attachment past the game's catalogue was cut with the weapons after it (mods may add 4,096, on 16 weapons
    // each). used: the catalogue items the kept ones take.
    List<ModAttachment> PlanAttachments(IReadOnlyList<ModAttachment> attachments, IReadOnlyList<Item> admitted, Capacity keeps, CardRoom cards, out int used)
    {
        used = 0;
        if (attachments.Count == 0) return [];
        var game = Game();
        var room = CatalogueRoom(game, admitted, keeps);
        var weapons = admitted.Where(i => i.IsWeapon).Select(i => i.MixId).ToHashSet();
        List<ModAttachment> kept = [];
        foreach (var a in attachments)
        {
            var on = a.Weapons.Distinct().Where(weapons.Contains).ToList();
            var cost = game == null ? 0 : on.Count;
            if ((cost > room - used ? $"the game keeps {keeps.Items} catalogue items, and it needs {cost} more where {room - used} are left"
                : on.Select(w => cards.Full(w, a.CopyOf)).FirstOrDefault(full => full != null)) is { } why)
            {
                ReportEntry(a.Mod, "attachment", a.MixId, why, a.Name);
                continue;
            }
            used += cost;
            foreach (var w in on) cards.Take(w, a.CopyOf);
            kept.Add(a);
        }
        return kept;
    }

    // Mods' patterns on each weapon: at most cap, each with a card left on its customize screen.
    sealed class PatternRoom(int cap, CardRoom cards)
    {
        readonly Dictionary<uint, int> perWeapon = [];

        public string? Full(uint weapon, uint paint) =>
            perWeapon.GetValueOrDefault(weapon) >= cap ? $"weapon {weapon} has {cap} mods' patterns already" : cards.Full(weapon, paint);

        public void Take(uint weapon, uint paint)
        {
            perWeapon[weapon] = perWeapon.GetValueOrDefault(weapon) + 1;
            cards.Take(weapon, paint);
        }
    }

    // The patterns that fit, in the order mods added them: a weapon pattern on each weapon it goes on that takes another
    // (PatternRoom), a unit pattern whose base skin the catalogue has; each whole within the catalogue's room after
    // the items and the attachments. Without the vanilla catalogue (Source) only weapons named outright.
    List<PatternPlan> PlanPatterns(IReadOnlyList<ModPattern> patterns, IReadOnlyList<Item> admitted, Capacity keeps, int attachmentItems, PatternRoom perWeapon,
        IReadOnlyList<uint> painted)
    {
        if (patterns.Count == 0) return [];
        var game = Game();
        var room = game == null ? int.MaxValue : CatalogueRoom(game, admitted, keeps) - attachmentItems;
        List<PatternPlan> plans = [];
        foreach (var p in patterns)
        {
            if (Plan(p, game, admitted, perWeapon, painted) is not { } plan) continue;
            var cost = p.IsWeapon ? plan.Weapons.Count : 1;
            if (cost > room) { ReportPattern(p, $"the game keeps {keeps.Items} catalogue items, and it needs {cost} more where {room} are left"); continue; }
            room -= cost;
            foreach (var w in plan.Weapons) perWeapon.Take(w, p.CopyOf);
            plans.Add(plan);
        }
        return plans;
    }

    // One pattern's plan, or null when it goes nowhere (said).
    PatternPlan? Plan(ModPattern p, Vanilla? game, IReadOnlyList<Item> admitted, PatternRoom perWeapon, IReadOnlyList<uint> painted)
    {
        if (!p.IsWeapon) return UnitItem(p, game) is not 0 and var unit ? new(p, [], unit) : null;
        var on = WeaponsFor(p, game, admitted, perWeapon, painted);
        return on.Count > 0 ? new(p, on) : null;
    }

    // The weapons a weapon pattern goes on: those it names that offer its base (all that do when it names none), each
    // while it takes another mod's pattern.
    List<uint> WeaponsFor(ModPattern p, Vanilla? game, IReadOnlyList<Item> admitted, PatternRoom perWeapon, IReadOnlyList<uint> painted)
    {
        // A support weapon only with its paints: its pattern children follow them (AddPatterns), and without that run a
        // reward would have no item, an empty customize card.
        var offering = Offering(game, p.CopyOf, admitted).Concat(PaintedOffering(p.CopyOf, painted))
            .Where(w => game?.StratagemItems.ContainsKey(w) != true || painted.Contains(w)).Distinct().ToList();
        var candidates = p.Weapons.Count == 0 ? offering : game == null ? p.Weapons : [.. p.Weapons.Where(offering.Contains)];
        foreach (var w in p.Weapons.Where(w => game != null && !offering.Contains(w)))
            ReportPattern(p, $"weapon {w} does not offer its base paint {p.CopyOf}");
        List<uint> on = [];
        foreach (var w in candidates.Distinct())
            if (perWeapon.Full(w, p.CopyOf) is { } full) ReportPattern(p, full);
            else on.Add(w);
        return on;
    }

    // A unit pattern's catalogue item: WeaponChild(pattern, its base skin's parent), or 0 (said) for a skin the catalogue lacks.
    uint UnitItem(ModPattern p, Vanilla? game)
    {
        if (game?.Skins.GetValueOrDefault(p.CopyOf) is { MixId: not 0 } skin && SkinParent(game, p.CopyOf, skin) is { } parent) return WeaponChild(p.MixId, parent);
        ReportPattern(p, $"the catalogue has no skin {p.CopyOf}");
        return 0;
    }

    // The weapons offering a paint: vanilla ones with a child of it, and mods' copies of them.
    static List<uint> Offering(Vanilla? game, uint paint, IReadOnlyList<Item> admitted)
    {
        if (game == null || !game.Offering.TryGetValue(paint, out var parents)) return [];
        return [.. parents.Concat(admitted.Where(i => i.IsWeapon && parents.Contains(i.CopyOf)).Select(i => i.MixId)).Distinct()];
    }

    // A skin's parent item: its parentId, or (for the skins the client stores with none) the skin parent its mixId is the
    // child hash of.
    static uint? SkinParent(Vanilla game, uint skin, (uint MixId, uint? Parent) entry) =>
        entry.Parent ?? game.SkinParents.Cast<uint?>().FirstOrDefault(p => WeaponChild(skin, p!.Value) == entry.MixId);

    void ReportPattern(ModPattern pattern, string why)
    {
        lock (reported)
            if (!reported.Add(pattern.MixId ^ 0x9A77E2u)) return;
        Log($"{(pattern.Mod.Length > 0 ? pattern.Mod + "'s " : "")}pattern {Named(pattern.Name, pattern.MixId)} (a copy of {pattern.CopyOf}): {why}.");
    }

    byte[] ReadFile()
    {
        try
        {
            if (!File.Exists(path)) return [];
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            using var copy = new MemoryStream();
            stream.CopyTo(copy);
            return copy.ToArray();
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return []; }
    }

    static List<Item> Parse(byte[] file)
    {
        if (file.Length == 0) return [];
        try
        {
            using var document = JsonDocument.Parse(file);
            List<Item> items = [];
            foreach (var item in document.RootElement.GetProperty("items").EnumerateArray())
                if (Read(item) is { } registered) items.Add(registered);
            return items;
        }
        catch (Exception error) when (error is JsonException or KeyNotFoundException or InvalidOperationException) { return []; }
    }

    // What the file says the game keeps this session: state_moves.c writes "capacity" once it has moved the arrays, before
    // the game can ask for anything. No word of it (the move refused, an older loader, a file cut short) is the game's own.
    static Capacity Keeps(byte[] file)
    {
        if (file.Length == 0) return Capacity.Game;
        try
        {
            using var document = JsonDocument.Parse(file);
            if (!document.RootElement.TryGetProperty("capacity", out var capacity) || !capacity.TryGetProperty("items", out var items) ||
                !capacity.TryGetProperty("packages", out var packages) || !items.TryGetInt32(out var kept) || !packages.TryGetInt32(out var progression))
                return Capacity.Game;
            return kept >= CatalogueCap && progression >= PackageCap ? new Capacity(kept, kept, progression) : Capacity.Game;
        }
        catch (Exception error) when (error is JsonException or InvalidOperationException) { return Capacity.Game; }
    }

    // A mod weapon's mastery package, among the weapons this session's game knows; null for any other package.
    public MasteryTrack? Track(uint package) => Current().Tracks.GetValueOrDefault(package);

    // Whether the player may not have an item (a premium rule or a locked mod; mods' warbonds sell only what passes this).
    public bool IsLocked(Item item) => Locked(item, Current());

    // Whether the inventory leaves an item out: locked, or sold on a mod's warbond the player has not bought it from.
    // Purchases and earning refuse what it leaves out.
    public bool IsLeftOut(Item item) => Locked(item, Current()) || Withheld?.Invoke().Contains(item.MixId) == true;

    // One entry of the file: a weapon, a stratagem, a booster or a difficulty, or null for one that is malformed or waits (copyOf 0).
    static Item? Read(JsonElement item)
    {
        if (!item.TryGetProperty("mixId", out var id) || !id.TryGetUInt32(out var mixId) || mixId == 0 ||
            !item.TryGetProperty("copyOf", out var copy) || !copy.TryGetUInt32(out var copyOf))
            return null;
        return NameOf(item, "kind") switch
        {
            "stratagem" => copyOf != 0 && item.TryGetProperty("stable", out var stable) && stable.TryGetUInt32(out var stableId) && stableId != 0
                ? new Item(mixId, copyOf, stableId, Mod: ModOf(item), Name: NameOf(item, "name")) : null,
            "booster" => copyOf != 0 ? new Item(mixId, copyOf, IsBooster: true, Mod: ModOf(item), Name: NameOf(item, "name")) : null,
            "difficulty" => copyOf != 0 && item.TryGetProperty("level", out var level) && level.TryGetUInt32(out var levelValue) && levelValue is > 10 and <= 15
                ? new Item(mixId, copyOf, IsDifficulty: true, Level: levelValue, Mod: ModOf(item), Name: NameOf(item, "name")) : null,
            _ => new Item(mixId, copyOf, Mod: ModOf(item), Name: NameOf(item, "unit")),
        };
    }

    // The client's ids (HellForge.Core WeaponIds).
    public static uint WeaponChild(uint attachment, uint weapon) => WeaponIds.WeaponChild(attachment, weapon);
    public static uint Attachment(uint child, uint weapon) => WeaponIds.Attachment(child, weapon);
    public static uint Rehome(uint child, uint from, uint to) => WeaponIds.Rehome(child, from, to);
    public static uint PackageFor(uint basePackage, uint from, uint to) => WeaponIds.PackageFor(basePackage, from, to);

    // What the game keeps (build 25480438; research\catalogue-cap): the first 4,096 /Progression/items (game.dll+0x107EA50
    // `mov eax,0x1000; cmp; cmovb` caps the parse, into a buffer of 4,096 records, +0x12CA837), the first 4,096 inventory
    // entries (+0x103927B) and the first 256 progression packages (+0x1080093). The rest is dropped, unsaid: with 64
    // Liberator copies (6,573 items) the cut fell inside the 21st copy, and every mod stratagem after it was lost.
    // HellForge can move those arrays and raise those caps at start-up (native/mod-loader/state_moves.c): then the loader
    // says what the game keeps now (Keeps), and only then is more served.
    public const int CatalogueCap = 4096, InventoryCap = 4096, PackageCap = 256;

    public sealed record Capacity(int Items, int Inventory, int Packages)
    {
        public static readonly Capacity Game = new(CatalogueCap, InventoryCap, PackageCap);
    }

    // The order the items are added in: difficulties, stratagems and boosters (one or two catalogue items each) before weapons (the
    // base's item and every one of its children: 57 for the AR-23 Liberator), each kind in the order mods registered it.
    // Weapons register as mods load and stratagems only once the game has loaded its own, so in registration order a large
    // weapon pack pushed out every stratagem and level 11; in this order, only its last weapons.
    public static IReadOnlyList<Item> Prioritized(IReadOnlyList<Item> items) =>
        [.. items.OrderBy(i => i.IsDifficulty ? 0 : i.IsStratagem || i.IsBooster ? 1 : 2)];

    // Where a line goes when a registered item does not fit (the backend's log); each item is reported once.
    public Action<string> Log { get; set; } = line => Console.Error.WriteLine("[registered items] " + line);
    readonly HashSet<uint> reported = [];

    // The items that fit the game's catalogue and packages whole, in priority order (Prioritized): a weapon with every one of
    // its base's children and its mastery package, or not at all, never cut through. Without the vanilla catalogue to count
    // (Source), every item.
    public IReadOnlyList<Item> Admitted(IReadOnlyList<Item> items) => Admitted(items, Capacity.Game);

    public IReadOnlyList<Item> Admitted(IReadOnlyList<Item> items, Capacity keeps)
    {
        if (Game() is not { } game) return items;
        int room = keeps.Items - game.Items - ReservedCatalogue, packageRoom = keeps.Packages - game.Packages;
        var admitted = new List<Item>();
        foreach (var item in items)
        {
            var cost = Cost(game, item);
            var package = item.IsWeapon && game.Mastery.ContainsKey(item.CopyOf) ? 1 : 0;
            if (cost <= room && package <= packageRoom)
            {
                (room, packageRoom) = (room - cost, packageRoom - package);
                admitted.Add(item);
            }
            else Report(item, cost > room ? $"the game keeps {keeps.Items} catalogue items, and it needs {cost} more where {room} are left"
                : $"the game keeps {keeps.Packages} progression packages, and none is left for its mastery package");
        }
        return admitted;
    }

    // The catalogue items an item adds: a stratagem's two, a booster's one, a weapon and its base's children.
    static int Cost(Vanilla game, Item item) => item.IsStratagem ? 2 : item.IsBooster ? 1 : 1 + game.Children.GetValueOrDefault(item.CopyOf);

    void Report(Item item, string why)
    {
        lock (reported)
            if (!reported.Add(item.MixId ^ (item.IsDifficulty ? 0xD1F0u : item.IsStratagem ? 0x57A7u : item.IsBooster ? 0xB005u : 0))) return;
        Log($"{(item.Mod.Length > 0 ? item.Mod + "'s " : "")}{item.Kind} {item.MixId} is left out: {why}.");
    }

    // The response body for a startup path, with the registered items added where they belong.
    public JsonElement Apply(string path, JsonElement body)
    {
        if (path is not ("/Progression/items" or "/Progression/inventory" or "/Progression/ProgressionPackages" or "/Progression" or
            "/Configuration/GameClient"))
            return body;
        var current = Current();
        var items = current.Admitted;
        if (items.Count == 0 && current.Patterns.Count == 0 && current.Painted.Count == 0) return body;
        // The catalogue and the packages change only with the file, and each is a long body: the same answer is kept.
        var cached = path is "/Progression/items" or "/Progression/ProgressionPackages";
        var raw = body.GetRawText();
        if (cached)
            lock (gate)
                if (served.TryGetValue(path, out var kept) && ReferenceEquals(kept.Session, current) && kept.Body == raw) return kept.Served;
        var node = JsonNode.Parse(raw);
        switch (path)
        {
            case "/Progression/items" when node is JsonArray catalogue:
                AddCatalogue(catalogue, items, current.Attachments);
                AddPaints(catalogue, current.Painted, items);
                AddPatterns(catalogue, current.Patterns);
                break;
            case "/Progression/ProgressionPackages" when node is JsonArray packages:
                AddPackages(packages, items);
                AddPaintPackages(packages, current.Painted);
                AddPatternRewards(packages, current.Patterns);
                AddAttachmentRewards(packages, current.Attachments);
                break;
            case "/Progression" when node is JsonObject progression:
                AddProgress(progression, current);
                AddPaintProgress(progression, current.Painted);
                break;
            case "/Progression/inventory" when node is JsonObject inventory && inventory["items"] is JsonArray held:
                AddInventory(held, current);
                break;
            case "/Configuration/GameClient" when node is JsonObject client && items.Any(i => i.IsDifficulty):
                RaiseDifficultyCap(client, items.Where(i => i.IsDifficulty).Max(i => i.Level));
                break;
            default:
                return body;
        }
        using var document = JsonDocument.Parse(node!.ToJsonString());
        var result = document.RootElement.Clone();
        if (cached)
            lock (gate) served[path] = (current, raw, result);
        return result;
    }

    // A uint field, however its node was made (a JsonValue made from a uint does not convert to long).
    static uint? Id(JsonNode? node, string name) =>
        node is JsonObject o && o[name] is JsonValue v && v.GetValueKind() == JsonValueKind.Number &&
        uint.TryParse(v.ToJsonString(), out var id) ? id : null;

    static void AddCatalogue(JsonArray catalogue, IReadOnlyList<Item> items, IReadOnlyList<ModAttachment> attachments)
    {
        var known = catalogue.Select(i => Id(i, "mixId")).ToHashSet();
        var index = new CatalogueIndex(catalogue);
        foreach (var item in items.Where(i => !known.Contains(i.MixId)))
            if (item.IsStratagem) AddStratagem(catalogue, item, known, index.Stratagems, index.Parents);
            else if (item.IsBooster) AddBooster(catalogue, item, known, index.Parents);
            else
            {
                AddWeapon(catalogue, item, known, index);
                if (item.IsWeapon) AddAttachmentChildren(catalogue, item, known, index, attachments);
            }
    }

    // After the weapon's own children (the client links a child to the run of its parent): a copy of a vanilla child of
    // each attachment's base, as the attachment's child of this weapon. A base no weapon offers in the catalogue (a
    // fixed underbarrel such as the Arbitrator's shotgun or the Stoker's flamethrower) takes one of the weapon's base's
    // own children as its pattern, so its child is still there, as its mastery reward and its holding name it.
    static void AddAttachmentChildren(JsonArray catalogue, Item item, HashSet<uint?> known, CatalogueIndex index, IReadOnlyList<ModAttachment> attachments)
    {
        foreach (var a in attachments.Where(a => a.Weapons.Contains(item.MixId)))
        {
            var mixId = WeaponChild(a.MixId, item.MixId);
            var template = index.ChildOfItem.GetValueOrDefault(a.CopyOf) ??
                index.ChildrenOf.GetValueOrDefault(item.CopyOf)?.FirstOrDefault(c => Id(c, "progressionCategory") == 2);
            if (template == null || !known.Add(mixId)) continue;
            var child = template.DeepClone().AsObject();
            child["itemId"] = a.MixId;
            child["mixId"] = mixId;
            child["parentId"] = item.MixId;
            catalogue.Add((JsonNode?)child);
        }
    }

    // The catalogue by id: a copy of each of 500 weapons searched all of it for its base and its children.
    sealed class CatalogueIndex
    {
        public readonly Dictionary<uint, JsonObject> Parents = [], Stratagems = [];
        public readonly Dictionary<uint, List<JsonObject>> ChildrenOf = [];
        public readonly Dictionary<uint, JsonObject> ChildOfItem = [];  // an attachment -> one of its children

        public CatalogueIndex(JsonArray catalogue)
        {
            foreach (var entry in catalogue.OfType<JsonObject>())
            {
                if (Id(entry, "parentId") is { } parent)
                {
                    (ChildrenOf.TryGetValue(parent, out var list) ? list : ChildrenOf[parent] = []).Add(entry);
                    if (Id(entry, "itemId") is { } attachment) ChildOfItem.TryAdd(attachment, entry);
                }
                else if (Id(entry, "mixId") is { } mixId) Parents.TryAdd(mixId, entry);
                if (Id(entry, "progressionCategory") == 10 && Id(entry, "itemId") is { } stable) Stratagems.TryAdd(stable, entry);
            }
        }
    }

    // A weapon's item, and its children right after it: the client links a child to the preceding parent run.
    static void AddWeapon(JsonArray catalogue, Item item, HashSet<uint?> known, CatalogueIndex index)
    {
        if (!index.Parents.TryGetValue(item.CopyOf, out var source)) return;
        var copy = source.DeepClone().AsObject();
        copy["itemId"] = item.MixId;
        copy["mixId"] = item.MixId;
        catalogue.Add((JsonNode?)copy);
        index.Parents.TryAdd(item.MixId, copy);
        foreach (var child in index.ChildrenOf.GetValueOrDefault(item.CopyOf) ?? [])
        {
            var mixId = Rehome(Id(child, "mixId")!.Value, item.CopyOf, item.MixId);
            if (!known.Add(mixId)) continue;
            var childCopy = child.DeepClone().AsObject(); // itemId: the same attachment
            childCopy["mixId"] = mixId;
            childCopy["parentId"] = item.MixId;
            catalogue.Add((JsonNode?)childCopy);
        }
        known.Add(item.MixId);
    }

    // A stratagem's item and its child, copied from its base's.
    static void AddStratagem(JsonArray catalogue, Item item, HashSet<uint?> known, Dictionary<uint, JsonObject> stratagems, Dictionary<uint, JsonObject> parents)
    {
        if (!stratagems.TryGetValue(item.CopyOf, out var baseChild) || Id(baseChild, "parentId") is not { } parent ||
            !parents.TryGetValue(parent, out var baseItem)) return;
        var copy = baseItem.DeepClone().AsObject();
        copy["itemId"] = item.MixId;
        copy["mixId"] = item.MixId;
        catalogue.Add((JsonNode?)copy);
        var child = baseChild.DeepClone().AsObject();
        child["itemId"] = item.Stable;
        child["parentId"] = item.MixId;
        child["mixId"] = WeaponChild(item.Stable, item.MixId);
        catalogue.Add((JsonNode?)child);
        known.Add(item.MixId);
        known.Add(WeaponChild(item.Stable, item.MixId));
    }

    // A booster a mod adds (boosters.c, {"kind":"booster","mixId","copyOf"}): its base's item (progressionCategory 5, no
    // parent or children) under the new id, which is its row's id (BoosterSettings +0): the client keeps a booster item
    // only when a row has its id. Held as the base is when the player may hold the base.
    static void AddBooster(JsonArray catalogue, Item item, HashSet<uint?> known, Dictionary<uint, JsonObject> parents)
    {
        if (!parents.TryGetValue(item.CopyOf, out var baseItem) || Id(baseItem, "progressionCategory") != BoosterCategory) return;
        var copy = baseItem.DeepClone().AsObject();
        copy["itemId"] = item.MixId;
        copy["mixId"] = item.MixId;
        catalogue.Add((JsonNode?)copy);
        known.Add(item.MixId);
    }

    // The catalogue's category of boosters (progressionCategory).
    public const int BoosterCategory = 5;

    void AddPackages(JsonArray packages, IReadOnlyList<Item> items)
    {
        // Each weapon's package, by weapon, and the base's children, which a copy's package names by its own ids.
        var mastery = MasteryByWeapon(packages);
        var children = Game()?.Parents ?? [];
        foreach (var item in items.Where(i => i.IsWeapon))
        {
            if (!mastery.TryGetValue(item.CopyOf, out var source) || mastery.ContainsKey(item.MixId)) continue;
            var copy = source.DeepClone().AsObject();
            copy["id32"] = PackageFor(Id(source, "id32")!.Value, item.CopyOf, item.MixId);
            copy["requiredItems"] = new JsonArray(item.MixId);
            RehomeLevels(copy, children, item);
            packages.Add((JsonNode?)copy);
            mastery[item.MixId] = copy;
        }
    }

    // A copied mastery package's rewards and unlocks that are the base's children become the new weapon's.
    static void RehomeLevels(JsonObject package, Dictionary<uint, uint> children, Item item)
    {
        uint Map(uint id) => children.TryGetValue(id, out var parent) && parent == item.CopyOf ? Rehome(id, item.CopyOf, item.MixId) : id;
        foreach (var level in (package["levels"] as JsonArray ?? []).OfType<JsonObject>())
        {
            foreach (var reward in (level["rewards"] as JsonArray ?? []).OfType<JsonObject>())
                if (Id(reward, "type") == 1 && Id(reward, "id32") is { } id) reward["id32"] = Map(id);
            foreach (var unlock in (level["unlockableItems"] as JsonArray ?? []).OfType<JsonObject>())
                if (Id(unlock, "mixId") is { } id) unlock["mixId"] = Map(id);
        }
    }

    // Saved mod progress, by package.
    Dictionary<uint, JsonObject> SavedProgress()
    {
        Dictionary<uint, JsonObject> saved = [];
        foreach (var entry in (ModProgress?.Invoke() ?? []).OfType<JsonObject>())
            if (Id(entry, "id32") is { } id) saved.TryAdd(id, entry);
        return saved;
    }

    // A copy's own level, for the weapons this session has: nothing for a copy still at level 0, as for a vanilla weapon
    // not yet levelled. Only the fields of a packageProgress entry (ProfileStore.CompletePackageEntry) reach the client.
    void AddProgress(JsonObject progression, Session current)
    {
        var saved = SavedProgress();
        if (saved.Count == 0) return;
        if (progression["packageProgress"] is not JsonArray progress) progression["packageProgress"] = progress = [];
        var listed = progress.Select(e => Id(e, "id32")).ToHashSet();
        foreach (var (package, entry) in saved)
        {
            if (!current.Tracks.ContainsKey(package) || !listed.Add(package) || ModPackages.Whole(entry["level"]) is not > 0) continue;
            var copy = entry.DeepClone().AsObject();
            copy.Remove(ModPackages.HeldItems);
            copy.Remove(ModPackages.GrantedThrough);
            ProfileStore.CompletePackageEntry(copy);
            progress.Add((JsonNode?)copy);
        }
    }

    // Each item with the child items that are its own, while the game's inventory entries (Capacity.Inventory) hold all of
    // them: past that the game ignores the rest, and a weapon would be held without its attachments.
    void AddInventory(JsonArray held, Session current)
    {
        var have = held.Select(i => Id(i, "mixId")).ToHashSet();
        var saved = SavedProgress();
        var heldChildren = HeldChildren(held);
        var withheld = Withheld?.Invoke() ?? new HashSet<uint>();
        var keeps = current.Keeps.Inventory - ReservedInventory;
        var attachments = current.Attachments.Where(a => !AttachmentLocked(a)).ToList();
        foreach (var item in current.Admitted.Where(i => !Locked(i, current) && !withheld.Contains(i.MixId) && (!i.IsDifficulty || have.Contains(i.CopyOf)))) /* a difficulty not before level 10 is unlocked */
        {
            var own = HeldWith(item, current, saved, attachments);
            var mirrored = item.IsWeapon && !current.ByWeapon.ContainsKey(item.MixId) ? heldChildren.GetValueOrDefault(item.CopyOf) ?? [] : [];
            var entries = (have.Contains(item.MixId) ? 0 : 1) + own.Count + mirrored.Count;
            if (held.Count + entries > keeps)
            {
                Report(item, $"the game keeps {current.Keeps.Inventory} inventory entries, and it needs {entries} more where {keeps - held.Count} are left");
                continue;
            }
            foreach (var mixId in own.Prepend(item.MixId))
                if (have.Add(mixId)) held.Add((JsonNode?)new JsonObject { ["mixId"] = mixId, ["amount"] = 1, ["isDiscovered"] = true });
            AddMirrored(held, have, mirrored, item);
        }
        AddPaintsHeld(held, have, current.Painted, keeps, Game(), current.Admitted);
        AddPatternsHeld(held, have, current.Patterns, keeps);
    }

    // Mods' patterns, held from the start: a weapon pattern's child of each weapon the inventory holds, and every unit
    // pattern's item; each pattern whole, or not at all, while the game's inventory entries hold them.
    void AddPatternsHeld(JsonArray held, HashSet<uint?> have, IReadOnlyList<PatternPlan> plans, int keeps)
    {
        foreach (var plan in plans.Where(p => !PatternLocked(p)))
        {
            List<uint> own = plan.Pattern.IsWeapon ? [.. plan.Weapons.Where(w => Holds(have, w)).Select(w => WeaponChild(plan.Pattern.MixId, w))] : [plan.UnitMixId];
            own.RemoveAll(m => have.Contains(m));
            if (held.Count + own.Count > keeps)
            {
                ReportPattern(plan.Pattern, $"the game keeps its inventory entries, and it needs {own.Count} more where {keeps - held.Count} are left");
                continue;
            }
            foreach (var mixId in own)
                if (have.Add(mixId)) held.Add((JsonNode?)new JsonObject { ["mixId"] = mixId, ["amount"] = 1, ["isDiscovered"] = true });
        }
    }

    // A weapon the inventory holds; a support weapon is held with its stratagem.
    bool Holds(HashSet<uint?> have, uint weapon) =>
        have.Contains(weapon) || Game()?.StratagemItems.TryGetValue(weapon, out var stratagem) == true && have.Contains(stratagem);

    // Mods' patterns in the catalogue: a weapon pattern's child at the end of each weapon's run (the client links a child
    // to the run before it), a unit pattern's item right after its base skin's.
    static void AddPatterns(JsonArray catalogue, IReadOnlyList<PatternPlan> plans)
    {
        if (plans.Count == 0) return;
        var known = catalogue.Select(i => Id(i, "mixId")).ToHashSet();
        var index = new CatalogueIndex(catalogue);
        var (runEnd, skinAt) = Places(catalogue);
        var supports = SupportPlaces(catalogue, runEnd);
        List<(int After, JsonObject Entry)> inserts = [];
        foreach (var plan in plans)
            if (plan.Pattern.IsWeapon) inserts.AddRange(PatternChildren(plan, index, runEnd, supports, known));
            else if (skinAt.TryGetValue(plan.Pattern.CopyOf, out var at) && known.Add(plan.UnitMixId)) inserts.Add((at, SkinCopy(catalogue[at]!, plan)));
        // from the end, so the places found stay right; entries after one place keep the order they were made in
        foreach (var group in inserts.Select((x, n) => (x.After, x.Entry, n)).GroupBy(x => x.After).OrderByDescending(g => g.Key))
            foreach (var x in group.OrderByDescending(x => x.n)) catalogue.Insert(group.Key + 1, x.Entry);
    }

    // Where each item's run ends (its last child, or the item itself), and where each unit skin's item is.
    static (Dictionary<uint, int> RunEnd, Dictionary<uint, int> SkinAt) Places(JsonArray catalogue)
    {
        Dictionary<uint, int> runEnd = [], skinAt = [];
        for (var i = 0; i < catalogue.Count; i++)
        {
            if (catalogue[i] is not JsonObject entry) continue;
            if (Id(entry, "parentId") is { } parent) runEnd[parent] = i;
            else if (Id(entry, "mixId") is { } mixId) runEnd.TryAdd(mixId, i);
            if (Id(entry, "progressionCategory") == 4 && Id(entry, "itemId") is { } skin) skinAt.TryAdd(skin, i);
        }
        return (runEnd, skinAt);
    }

    // A weapon pattern's children, each a copy of a vanilla child of its base paint, to go after its weapon's run. A
    // support weapon's go after its paints, children of its own entry as they are (AddPaints).
    static IEnumerable<(int, JsonObject)> PatternChildren(PatternPlan plan, CatalogueIndex index, Dictionary<uint, int> runEnd,
        Dictionary<uint, (int After, uint Parent)> supports, HashSet<uint?> known)
    {
        if (!index.ChildOfItem.TryGetValue(plan.Pattern.CopyOf, out var template)) yield break;
        foreach (var w in plan.Weapons)
        {
            var mixId = WeaponChild(plan.Pattern.MixId, w);
            var parent = runEnd.ContainsKey(w) || !supports.TryGetValue(w, out var support) ? w : support.Parent;
            if (!runEnd.TryGetValue(parent, out var end) || !known.Add(mixId)) continue;
            var child = template.DeepClone().AsObject();
            child["itemId"] = plan.Pattern.MixId;
            child["mixId"] = mixId;
            child["parentId"] = parent;
            yield return (end, child);
        }
    }

    // A unit pattern's item: its base skin's, under its own id.
    static JsonObject SkinCopy(JsonNode baseSkin, PatternPlan plan)
    {
        var skin = baseSkin.DeepClone().AsObject();
        skin["itemId"] = plan.Pattern.MixId;
        skin["mixId"] = plan.UnitMixId;
        return skin;
    }

    // A weapon pattern's child as a reward of the first level of each weapon's mastery package (as the game's own
    // first paints are): the customize screen makes its cards from rewards and unlockables only.
    static void AddPatternRewards(JsonArray packages, IReadOnlyList<PatternPlan> plans)
    {
        if (!plans.Any(p => p.Pattern.IsWeapon)) return;
        var mastery = MasteryByWeapon(packages);
        foreach (var plan in plans.Where(p => p.Pattern.IsWeapon))
            foreach (var w in plan.Weapons)
                if (mastery.TryGetValue(w, out var package) && FirstLevel(package) is { } level) AddReward(level, WeaponChild(plan.Pattern.MixId, w));
    }

    // An attachment's child as a reward of the first level of each of its weapons' mastery packages, as a pattern's: the
    // customize screen lists only rewards and unlockables, so without it an attachment never shows on a weapon with one.
    static void AddAttachmentRewards(JsonArray packages, IReadOnlyList<ModAttachment> attachments)
    {
        if (attachments.Count == 0) return;
        var mastery = MasteryByWeapon(packages);
        foreach (var a in attachments)
            foreach (var w in a.Weapons)
                if (mastery.TryGetValue(w, out var package) && FirstLevel(package) is { } level) AddReward(level, WeaponChild(a.MixId, w));
    }

    // Each weapon's mastery package (type 2, naming the weapon in requiredItems).
    static Dictionary<uint, JsonObject> MasteryByWeapon(JsonArray packages)
    {
        Dictionary<uint, JsonObject> mastery = [];
        foreach (var package in packages.OfType<JsonObject>().Where(p => Id(p, "type") == 2))
            foreach (var weapon in (package["requiredItems"] as JsonArray ?? []).OfType<JsonValue>())
                if (uint.TryParse(weapon.ToJsonString(), out var id)) mastery.TryAdd(id, package);
        return mastery;
    }

    static JsonObject? FirstLevel(JsonObject package) =>
        package["levels"] is JsonArray levels ? levels.OfType<JsonObject>().FirstOrDefault(l => Id(l, "level") == 1) ?? levels.OfType<JsonObject>().FirstOrDefault() : null;

    static void AddReward(JsonObject level, uint child)
    {
        if (level["rewards"] is not JsonArray rewards) level["rewards"] = rewards = [];
        if (!rewards.Any(r => Id(r, "type") == 1 && Id(r, "id32") == child))
            rewards.Add((JsonNode?)new JsonObject { ["type"] = 1, ["id32"] = child, ["amount"] = 1 });
    }

    // What the inventory holds with an item: the children its own progress holds, and its attachments' children.
    static HashSet<uint> HeldWith(Item item, Session current, Dictionary<uint, JsonObject> saved, IReadOnlyList<ModAttachment> attachments)
    {
        var own = OwnItems(item, current, saved);
        if (item.IsWeapon) own.UnionWith(AttachmentChildren(attachments, item.MixId));
        return own;
    }

    static HashSet<uint> OwnItems(Item item, Session current, Dictionary<uint, JsonObject> saved) =>
        current.ByWeapon.TryGetValue(item.MixId, out var track) && saved.TryGetValue(track.Package, out var progress) ? WeaponMastery.Owned(track, progress) : [];

    // For the copies of bases without a package: what the inventory holds of each base's children.
    Dictionary<uint, List<JsonObject>> HeldChildren(JsonArray held)
    {
        var parents = Game()?.Parents ?? [];
        Dictionary<uint, List<JsonObject>> children = [];
        foreach (var entry in held.OfType<JsonObject>())
            if (Id(entry, "mixId") is { } id && parents.TryGetValue(id, out var parent))
                (children.TryGetValue(parent, out var list) ? list : children[parent] = []).Add(entry);
        return children;
    }

    static void AddMirrored(JsonArray held, HashSet<uint?> have, List<JsonObject> mirrored, Item item)
    {
        foreach (var entry in mirrored)
        {
            var mixId = Rehome(Id(entry, "mixId")!.Value, item.CopyOf, item.MixId);
            if (!have.Add(mixId)) continue;
            var copy = entry.DeepClone().AsObject();
            copy["mixId"] = mixId;
            held.Add((JsonNode?)copy);
        }
    }

    // The mod that registered an entry (registry.c writes its id).
    static string ModOf(JsonElement item) => NameOf(item, "mod");

    static string NameOf(JsonElement item, string key) => item.TryGetProperty(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString()! : "";

    static void RaiseDifficultyCap(JsonObject client, uint level)
    {
        if (client["onlineOverrideConfiguration"] is not JsonArray overrides) return;
        foreach (var entry in overrides.OfType<JsonObject>().Where(o => Id(o, "mixId") == DifficultyCapOverride && Id(o, "dataType") == 6))
            if (int.TryParse(entry["data"]?.GetValue<string>(), out var cap) && cap < level) entry["data"] = level.ToString(System.Globalization.CultureInfo.InvariantCulture);
    }
}
