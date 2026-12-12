using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.LocalBackend.Multiplayer;

namespace HellForge.LocalBackend;

// Operates on this game's own lobby uploads and operation receipts only. A map selection is provisional until
// the same full seed reaches the in-mission states of a single matching local Start.
sealed class MissionSelection(IReadOnlyDictionary<(int Faction, uint Token), uint> titles, MissionTimerHandoff? timers = null, MissionCountdownWitness? countdown = null)
{
    readonly record struct Selection(long Seed, int Faction, int Difficulty, string MissionSeed, uint Definition, uint Title);
    sealed record Operation(long Seed, int Faction, int Difficulty, long? Planet, long? Campaign, long? Placement);
    sealed class Flight(long operation, int slot, string missionId, Selection? selection)
    {
        public long Operation { get; } = operation;
        public int Slot { get; } = slot;
        public string MissionId { get; } = missionId;
        public Selection? Selection { get; } = selection;
        public int Stage { get; set; }
    }

    const int MaxOperations = 128;
    readonly object gate = new();
    readonly Dictionary<long, Operation> known = [];
    readonly Dictionary<string, Flight> active = new(StringComparer.Ordinal);
    readonly Dictionary<(long Operation, string Seed), int> slots = [];
    Selection? candidate;
    internal MissionDecisionTrace? Trace { get; init; }
    internal Func<int, uint, int, uint?>? LoadedTitle { get; init; }

    uint Title(int faction, uint definition, int difficulty) =>
        (difficulty == 11 ? LoadedTitle?.Invoke(faction, definition, difficulty) : null) ??
        titles.GetValueOrDefault((faction, definition));

    static long? Number(JsonElement body, string field) =>
        body.ValueKind == JsonValueKind.Object && body.TryGetProperty(field, out var value) &&
        value.ValueKind == JsonValueKind.Number && value.TryGetInt64(out var number) ? number : null;

    static string? Text(JsonElement body, string field) =>
        body.ValueKind == JsonValueKind.Object && body.TryGetProperty(field, out var value) &&
        value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    Selection? ReadSelection(JsonElement body)
    {
        var mission = Text(body, "seed");
        if (Number(body, "operationSeed") is not long seed || Number(body, "race") is not long faction || faction is < 2 or > 4 ||
            Number(body, "difficulty") is not long difficulty || difficulty is < 1 or > 11 ||
            MissionSeed.DefinitionToken(mission) is not uint token)
            return null;
        var title = Title((int)faction, token, (int)difficulty);
        return title == 0 ? null : new(seed, (int)faction, (int)difficulty, mission!, token, title);
    }

    internal enum LobbyIdentity { Missing, InvalidOrUnknown, First, Same, Changed, Clear }
    internal enum LobbyBinding { None, Candidate, Started, Loading, Confirmed, Unbound, Invalidated, Ambiguous }
    internal readonly record struct LobbyDecision(LobbyIdentity Identity, LobbyBinding Before, LobbyBinding After);

    public LobbyDecision? Lobby(JsonElement body, bool observe = false)
    {
        lock (gate)
        {
            var state = Number(body, "state");
            var selection = ReadSelection(body);
            var inspect = observe || Trace != null;
            var before = inspect ? Binding() : default;
            var identity = inspect ? CompareLobbyIdentity(body, selection) : default;
            var detail = Trace != null ? DescribeLobby(body, selection) : null;
            candidate = state == 1 && active.Count == 0 ? selection : null;
            if (active.Count == 0) PublishCountdownCandidate();
            if (active.Count == 1)
            {
                var flight = active.Values.Single();
                if (state is not (1 or 3) || selection != flight.Selection) countdown?.Clear();
                Advance(flight, state, selection);
            }

            var after = inspect ? Binding() : default;
            Trace?.Selection(identity.ToString(), before, after, state, detail);
            return observe ? new(identity, before, after) : null;
        }
    }

    LobbyBinding Binding()
    {
        if (active.Count == 0) return candidate == null ? LobbyBinding.None : LobbyBinding.Candidate;
        if (active.Count != 1) return LobbyBinding.Ambiguous;
        var flight = active.Values.Single();
        return flight.Stage switch
        {
            < 0 => LobbyBinding.Invalidated,
            2 => LobbyBinding.Confirmed,
            1 => LobbyBinding.Loading,
            _ => flight.Selection == null ? LobbyBinding.Unbound : LobbyBinding.Started
        };
    }

    LobbyIdentity CompareLobbyIdentity(JsonElement body, Selection? selection)
    {
        if (selection == null)
        {
            return body.ValueKind == JsonValueKind.Object && (!body.TryGetProperty("seed", out _) ||
                !body.TryGetProperty("operationSeed", out _) || !body.TryGetProperty("race", out _) ||
                !body.TryGetProperty("difficulty", out _)) ? LobbyIdentity.Missing : LobbyIdentity.InvalidOrUnknown;
        }

        var previous = active.Count == 1 ? active.Values.Single().Selection : candidate;
        return previous == null ? LobbyIdentity.First : previous == selection ? LobbyIdentity.Same : LobbyIdentity.Changed;
    }

    string? DescribeLobby(JsonElement body, Selection? selection)
    {
        var details = new List<string>(5);
        Add("state", NumberIssue(body, "state", value => value is 1 or 2 or 3 or 5));
        Add("operationSeed", NumberIssue(body, "operationSeed", _ => true));
        Add("race", NumberIssue(body, "race", value => value is >= 2 and <= 4));
        Add("difficulty", NumberIssue(body, "difficulty", value => value is >= 1 and <= 11));
        if (selection == null) Add("seed", SeedIssue(body));
        var previous = active.Count == 1 ? active.Values.Single().Selection : candidate;
        if (selection is { } next)
        {
            if (previous is { } prior) CompareFields(prior, next, Add);
            Add("binding", OrderingIssue(Number(body, "state")));
        }
        return details.Count == 0 ? null : string.Join(',', details);

        void Add(string field, string? reason)
        {
            if (reason != null) details.Add(field + ":" + reason);
        }
    }

    string? OrderingIssue(long? state) => (state, Binding()) switch
    {
        (2 or 3 or 5, LobbyBinding.None or LobbyBinding.Candidate) => "before-start",
        (_, LobbyBinding.Unbound) => "start-had-no-selection",
        (5, LobbyBinding.Started or LobbyBinding.Loading) => "no-state-2",
        (_, LobbyBinding.Invalidated) => "already-invalidated",
        _ => null
    };

    static string? NumberIssue(JsonElement body, string field, Func<long, bool> allowed)
    {
        if (body.ValueKind != JsonValueKind.Object || !body.TryGetProperty(field, out var value)) return "missing";
        if (value.ValueKind != JsonValueKind.Number) return "wrong-type";
        return value.TryGetInt64(out var number) && allowed(number) ? null : "out-of-range";
    }

    string? SeedIssue(JsonElement body)
    {
        if (body.ValueKind != JsonValueKind.Object || !body.TryGetProperty("seed", out var value)) return "missing";
        if (value.ValueKind != JsonValueKind.String) return "wrong-type";
        if (MissionSeed.DefinitionToken(value.GetString()) is not uint token) return "malformed";
        return Number(body, "race") is long race && race is >= 2 and <= 4 &&
            Title((int)race, token, (int)(Number(body, "difficulty") ?? 0)) == 0 ? "unrecognized-definition" : null;
    }

    static void CompareFields(Selection prior, Selection next, Action<string, string?> add)
    {
        if (prior.Seed != next.Seed) add("operationSeed", "mismatch");
        if (prior.Faction != next.Faction) add("race", "mismatch");
        if (prior.Difficulty != next.Difficulty) add("difficulty", "mismatch");
        if (prior.MissionSeed != next.MissionSeed) add("seed", "mismatch");
    }

    void Advance(Flight flight, long? state, Selection? selection)
    {
        if (flight.Stage < 0 || flight.Selection == null) return;
        if (state is not (1 or 2 or 3 or 5) || selection != flight.Selection)
        {
            Invalidate(flight);
            return;
        }
        if (state == 3 && flight.Stage == 0) flight.Stage = 1;
        else if (state == 2 && flight.Stage < 2) Confirm(flight, flight.Selection.Value);
        else if (state == 1 && flight.Stage > 0 || state == 5 && flight.Stage < 2) Invalidate(flight);
    }

    void Confirm(Flight flight, Selection selection)
    {
        var key = (flight.Operation, selection.MissionSeed);
        if (slots.TryGetValue(key, out var old) ? old != flight.Slot : slots.Count >= MaxOperations * LobbyRecords.MaxMissions)
        {
            Invalidate(flight);
            return;
        }
        slots[key] = flight.Slot;
        flight.Stage = 2;
        var written = timers?.Set(flight.Operation, flight.Slot, selection.Faction, selection.Difficulty, selection.Title, flight.MissionId);
        Trace?.Timer("arm", written);
        if (written == false)
            Console.Error.WriteLine("Local mission timer: deployment receipt could not be published.");
    }

    void Invalidate(Flight flight)
    {
        if (flight.Stage == 2)
        {
            var written = timers?.Clear();
            Trace?.Timer("close", written);
            if (written == false) Console.Error.WriteLine("Local mission timer: deployment receipt could not be closed.");
        }
        countdown?.Clear();
        flight.Stage = -1;
    }

    public LobbyDecision? ClearLobby(bool observe = false)
    {
        lock (gate)
        {
            var before = observe || Trace != null ? Binding() : default;
            candidate = null;
            countdown?.Clear();
            foreach (var flight in active.Values) Invalidate(flight);
            var after = observe || Trace != null ? Binding() : default;
            Trace?.Selection("clear", before, after);
            return observe ? new(LobbyIdentity.Clear, before, after) : null;
        }
    }

    void Create(JsonElement body)
    {
        if (body.ValueKind != JsonValueKind.Object || !body.TryGetProperty("operations", out var list) ||
            list.ValueKind != JsonValueKind.Array) return;
        foreach (var node in list.EnumerateArray().Take(MaxOperations)) ObserveOperation(node);
    }

    void ObserveOperation(JsonElement node)
    {
        if (Number(node, "id") is not long id || id < 0) return;
        var seed = Number(node, "seed");
        var faction = Number(node, "race");
        var difficulty = Number(node, "difficulty");
        if (seed == null || faction is not (>= 2 and <= 4) || difficulty is not (>= 1 and <= 11)) { Forget(id); return; }
        var operation = new Operation(seed.Value, (int)faction.Value, (int)difficulty.Value,
            Number(node, "planetIndex"), Number(node, "campaignId"), Number(node, "placementNodeIndex"));
        if (known.TryGetValue(id, out var old))
        {
            if (old == operation) return;
            Forget(id);
        }
        if (known.Count < MaxOperations) known[id] = operation;
    }

    void Forget(long operation)
    {
        if (known.Remove(operation, out var old) && candidate?.Seed == old.Seed) candidate = null;
        foreach (var flight in active.Values.Where(flight => flight.Operation == operation).ToArray())
        {
            Invalidate(flight);
            active.Remove(flight.MissionId);
        }
        foreach (var key in slots.Keys.Where(key => key.Operation == operation).ToArray()) slots.Remove(key);
    }

    void Start(JsonElement body, string missionId)
    {
        var selection = candidate;
        candidate = null;
        if (active.Count >= MaxOperations || Number(body, "operationId") is not long operation ||
            Number(body, "missionIndex") is not long slot || slot is < 0 or >= LobbyRecords.MaxMissions) return;
        if (active.Count != 0)
        {
            selection = null;
            foreach (var flight in active.Values) Invalidate(flight);
        }
        if (selection != null && !Matches(operation, selection.Value)) selection = null;
        active[missionId] = new(operation, (int)slot, missionId, selection);
    }

    string? DescribeStart(JsonElement body)
    {
        if (active.Count != 0) return "start:another-flight";
        if (candidate is not Selection selected) return "start:no-candidate";
        if (Number(body, "operationId") is not long operation || !known.TryGetValue(operation, out var expected))
            return "start:unknown-operation";
        if (expected.Seed != selected.Seed) return "operationSeed:mismatch";
        if (expected.Faction != selected.Faction) return "race:mismatch";
        if (expected.Difficulty != selected.Difficulty) return "difficulty:mismatch";
        if (known.Values.Count(op => op.Seed == selected.Seed) != 1) return "operationSeed:ambiguous";
        return null;
    }

    void PublishCountdownCandidate()
    {
        if (countdown == null || active.Count != 0) return;
        if (candidate is Selection choice)
        {
            var records = known.Where(pair => pair.Value.Seed == choice.Seed).Take(2).ToArray();
            if (records.Length == 1 && Matches(records[0].Key, choice))
            {
                countdown.Stage(CountdownIdentity(records[0].Key, choice));
                return;
            }
        }
        countdown.Clear();
    }

    static MissionCountdownWitness.Identity CountdownIdentity(long operation, Selection choice) =>
        new(operation, choice.Seed, choice.MissionSeed, choice.Definition, choice.Title, choice.Faction, choice.Difficulty);

    void StartCountdownWitness(string? id, bool validated)
    {
        if (countdown == null) return;
        if (active.Count == 1 && id != null && active.TryGetValue(id, out var flight) &&
            flight.Selection is Selection choice && validated)
            countdown.Started(CountdownIdentity(flight.Operation, choice), flight.Slot, id);
        else countdown.Clear();
    }

    bool Matches(long operation, Selection selection)
    {
        return known.TryGetValue(operation, out var expected) && expected.Seed == selection.Seed &&
            expected.Faction == selection.Faction && expected.Difficulty == selection.Difficulty &&
            known.Values.Count(op => op.Seed == selection.Seed) == 1;
    }

    void End(JsonElement body)
    {
        if (Text(body, "missionId") is { } id && active.TryGetValue(id, out var flight) &&
            Number(body, "operationId") == flight.Operation && Number(body, "missionIndex") == flight.Slot)
        {
            Invalidate(flight);
            active.Remove(id);
        }
    }

    void Abandon(JsonElement body)
    {
        var ids = HellForgeWar.AbandonedOperations(body);
        if (ids.Count == 0)
        {
            foreach (var operation in known.Keys.ToArray()) Forget(operation);
            active.Clear();
        }
        else
        {
            foreach (var operation in ids) Forget(operation);
            foreach (var id in active.Where(pair => ids.Contains(pair.Value.Operation)).Select(pair => pair.Key).ToArray())
                active.Remove(id);
        }
        candidate = null;
        countdown?.Clear();
    }

    public (JsonNode Reply, string Outcome) Handle(MissionService service, string path, JsonElement body)
    {
        if (path is not ("/Operation/Create" or "/Operation/Mission/Start" or "/Operation/Mission/end" or "/Operation/Abandon"))
            return service.Handle(path, body);
        lock (gate)
        {
            var reply = service.Handle(path, body);
            switch (path)
            {
                case "/Operation/Create": Create(body); PublishCountdownCandidate(); break;
                case "/Operation/Mission/Start":
                    var id = (string?)reply.Reply["missionId"];
                    ObserveStart(service, body, id);
                    break;
                case "/Operation/Mission/end" when reply.Outcome == "mission_ended": End(body); break;
                case "/Operation/Abandon": Abandon(body); break;
            }
            return reply;
        }
    }

    void ObserveStart(MissionService service, JsonElement body, string? id)
    {
        var before = Trace != null ? Binding() : default;
        if (id != null && active.ContainsKey(id))
        {
            Trace?.Selection("start-retry", before, before);
            return;
        }
        var validated = id != null && service.HasValidatedStart(id);
        var detail = Trace != null ? DescribeStart(body) : null;
        if (id != null && validated) Start(body, id);
        if (validated || active.Count == 0) StartCountdownWitness(id, validated);
        Trace?.Selection(validated ? "start-validated" : "start-unvalidated", before, Binding(), detail: detail);
    }

    internal MissionObjectiveReport.Scope? ResolveScope(string missionId, long operation, int slot)
    {
        lock (gate)
            return active.TryGetValue(missionId, out var flight) && flight.Operation == operation && flight.Slot == slot &&
                flight.Stage == 2 && flight.Selection is { } selected
                ? new(selected.Definition, selected.Title, selected.Faction, selected.Difficulty) : null;
    }
}
