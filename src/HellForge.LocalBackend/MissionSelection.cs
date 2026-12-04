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
            MissionSeed.DefinitionToken(mission) is not uint token || !titles.TryGetValue(((int)faction, token), out var title) || title == 0)
            return null;
        return new(seed, (int)faction, (int)difficulty, mission!, token, title);
    }

    public void Lobby(JsonElement body)
    {
        lock (gate)
        {
            var state = Number(body, "state");
            var selection = ReadSelection(body);
            candidate = state == 1 && active.Count == 0 ? selection : null;
            if (active.Count == 0) PublishCountdownCandidate();
            if (active.Count == 1)
            {
                var flight = active.Values.Single();
                if (state is not (1 or 3) || selection != flight.Selection) countdown?.Clear();
                Advance(flight, state, selection);
            }
        }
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
        if (timers?.Set(flight.Operation, flight.Slot, selection.Faction, selection.Difficulty, selection.Title, flight.MissionId) == false)
            Console.Error.WriteLine("Sandbox mission timer: deployment receipt could not be published.");
    }

    void Invalidate(Flight flight)
    {
        if (flight.Stage == 2 && timers?.Clear() == false)
            Console.Error.WriteLine("Sandbox mission timer: deployment receipt could not be closed.");
        countdown?.Clear();
        flight.Stage = -1;
    }

    public void ClearLobby()
    {
        lock (gate)
        {
            candidate = null;
            countdown?.Clear();
            foreach (var flight in active.Values) Invalidate(flight);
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
        foreach (var flight in active.Values.Where(flight => flight.Operation == operation)) Invalidate(flight);
        foreach (var key in slots.Keys.Where(key => key.Operation == operation).ToArray()) slots.Remove(key);
    }

    void Start(JsonElement body, string? missionId)
    {
        var selection = candidate;
        candidate = null;
        if (missionId == null || active.Count >= MaxOperations || Number(body, "operationId") is not long operation ||
            Number(body, "missionIndex") is not long slot || slot is < 0 or >= LobbyRecords.MaxMissions) return;
        if (active.Count != 0)
        {
            selection = null;
            foreach (var flight in active.Values) Invalidate(flight);
        }
        if (selection != null && !Matches(operation, selection.Value)) selection = null;
        active[missionId] = new(operation, (int)slot, missionId, selection);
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

    void StartCountdownWitness(MissionService service, string? id)
    {
        if (countdown == null) return;
        if (active.Count == 1 && id != null && active.TryGetValue(id, out var flight) &&
            flight.Selection is Selection choice && service.HasValidatedStart(id))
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
                    Start(body, id);
                    StartCountdownWitness(service, id);
                    break;
                case "/Operation/Mission/end" when reply.Outcome == "mission_ended": End(body); break;
                case "/Operation/Abandon": Abandon(body); break;
            }
            return reply;
        }
    }

    public uint? Resolve(string missionId, long operation, int slot)
    {
        lock (gate)
            return active.TryGetValue(missionId, out var flight) && flight.Operation == operation && flight.Slot == slot && flight.Stage == 2
                ? flight.Selection?.Title : null;
    }
}
