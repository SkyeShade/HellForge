using System.Diagnostics;
using System.Net;
using System.Text.Json;
using System.Text.Json.Nodes;
using HellForge.Core;

namespace HellForge.LocalBackend;

public enum LoginMode { LocalSession, RejectGmi }

// What LocalBackend.Create serves. The caller owns a supplied profile. Without one, fixtures use an unsaved default
// profile. ItemCatalog (development) replaces the embedded catalogue with a JSON file's "items" array; FixtureOverride
// (development) is a JSON object mapping endpoint paths to replacement bodies.
public sealed record BackendSettings(int Port, string EvidenceDirectory, LoginMode Mode)
{
    public bool StartupFixtures { get; init; }
    public ProfileStore? Profile { get; init; }
    public string? ItemCatalog { get; init; }
    public string? FixtureOverride { get; init; }
    public bool CaptureMissionBodies { get; init; }
    public bool ObserveCountdown { get; init; }
    internal Func<string?>? HostMissionValues { get; init; }
    public string? MissionStatsPath { get; init; }
    public string? MissionStatsChangesPath { get; init; }
    public string? SandboxStatsDirectory { get; init; }
    public string? MissionReceiptDirectory { get; init; }
    public string? VerifiedGameBuild { get; init; }
    internal MissionObjectiveRoleSnapshot.Authority? MissionRoleAuthority { get; init; }
    public IReadOnlyDictionary<(int Faction, uint Token), uint>? MissionDefinitionTitles { get; init; }
    public WarClock? WarClock { get; init; }
    public AccountKeys? AccountKeys { get; init; }
    public LiveWar? LiveWar { get; init; }
    // The HellForge war (backend --war hellforge): served in the live war's place, and told of the game's missions.
    public HellForgeWar? HellForgeWar { get; init; }
    public FriendPresence? Presence { get; init; }
    public RegisteredItems? RegisteredItems { get; init; }
    // Warbonds mods add (--mod-warbonds), served beside the game's.
    public ModWarbondService? ModWarbonds { get; init; }
    // The player's Steam account, when known (HellForge.Core SteamAccount).
    public ulong? LocalAccount { get; init; }
    public bool OpenWar { get; init; }
    public uint WarSeed { get; init; }
    // the all-planets war deals its subfactions and SEAF allies from the seed (true) or keeps the frozen war's
    public bool DealSubfactions { get; init; } = true;
    public bool DealSeaf { get; init; } = true;
    // A war script (WarServices, docs/war-script.md): major orders, dispatches, reward mail and additions to the war.
    public string? WarScript { get; init; }
    // The launcher's Mods page while the session runs (/hellforge/live-mods), once the session's LiveMods is set up.
    public LiveModsHub? LiveMods { get; init; }
    // The planet modifiers (backend --planet-modifiers; docs/planet-modifiers.md), served with whichever war; multiplayer
    // puts a host's in while this machine is joined to it.
    public PlanetOverrides? Planets { get; init; }
    // Pickups paid here go to the other players' backends, and theirs come in, through multiplayer (PickupShare).
    public PickupRelay? Pickups { get; init; }
    // The lobby browser's API (null: the routes answer that there is none); its multiplayer services are attached later.
    public Multiplayer.BrowseApi? Browse { get; init; }
}

// A synthetic backend contract probe, not a Steam ownership verifier or a game launcher.
public static partial class LocalBackend
{
    public const int MaximumBodyBytes = 1024 * 1024;

    // The error bodies the backend answers with ({"errorCode": "HELLFORGE_..."}).
    static JsonObject Error(string code) => new() { ["errorCode"] = code };

    // A request from a program on this PC, not from a web page in the player's browser: the Host is the loopback address
    // the backend listens on (a DNS-rebinding page sends its own name), and none of a browser's marks is there (Origin,
    // Referer, Sec-Fetch-*). The game, the session runner and the launcher send none of them.
    public static bool FromLocalProgram(HttpRequest request) =>
        request.Host.Host is "127.0.0.1" or "localhost" or "[::1]" &&
        !request.Headers.ContainsKey("Origin") && !request.Headers.ContainsKey("Referer") &&
        !request.Headers.Keys.Any(k => k.StartsWith("Sec-Fetch-", StringComparison.OrdinalIgnoreCase));

    // A response body: a JSON node or element, written compactly as the serializer writes them.
    static byte[] Utf8(object response)
    {
        using var buffer = new MemoryStream();
        using (var writer = new Utf8JsonWriter(buffer))
        {
            switch (response)
            {
                case JsonNode node: node.WriteTo(writer); break;
                case JsonElement element: element.WriteTo(writer); break;
                default: throw new InvalidOperationException("A response must be JSON: " + response.GetType().Name);
            }
        }
        return buffer.ToArray();
    }

    // The client's JSON decoder sizes its node buffer from the body length, so short or dense
    // bodies such as {"id":1} fail with "out of memory" (shown as error 0, status 200).
    // Trailing whitespace adds capacity without adding nodes; see scripts/ProbeSavedJsonDecoder.py.
    public static byte[] PadForClientDecoder(byte[] json)
    {
        var padded = new byte[json.Length + Math.Max(json.Length, 16)];
        json.CopyTo(padded, 0);
        padded.AsSpan(json.Length).Fill((byte)' ');
        return padded;
    }

    // The folder holding the game catalogues (progression-data.json, item-catalog.json) that the installation assembled from
    // the player's own Sync Inventory (HellForge.Core GameCatalog; the backend's --catalogue). HellForge does not ship them.
    public static string? CatalogueDirectory { get; set; }

    // The profile commands (profile import, restore, apply-template...) get no --catalogue: they take the catalogue of the
    // installation the profile belongs to (<root>/profiles/<name>), brought up to date first. Null when it is set, else why not.
    public static string? UseInstallationCatalogue(string profileDirectory)
    {
        var profile = Path.GetFullPath(profileDirectory.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar));
        if (Path.GetDirectoryName(Path.GetDirectoryName(profile)) is not { Length: > 0 } root) return GameCatalog.SyncFirst;
        if (GameCatalog.Ensure(root) is { } problem) return problem;
        CatalogueDirectory = GameCatalog.Directory(root);
        return null;
    }

    static readonly string[] CatalogueFiles = [GameCatalog.ProgressionDataFile, GameCatalog.ItemCatalogFile];

    public static JsonDocument LoadResource(string name)
    {
        if (CatalogueFiles.Contains(name, StringComparer.Ordinal))
        {
            var folder = CatalogueDirectory ?? throw new InvalidOperationException(
                "No game catalogue: start the backend with --catalogue <folder> (" + GameCatalog.SyncFirst + ")");
            return JsonDocument.Parse(File.ReadAllBytes(Path.Combine(folder, name)));
        }
        using var stream = typeof(LocalBackend).Assembly.GetManifestResourceStream("HellForge.LocalBackend." + name)
            ?? throw new InvalidOperationException("Missing embedded resource " + name);
        return JsonDocument.Parse(stream);
    }

    // A "bodySource" names an embedded data file and optional "#key" (default "items") whose value is the
    // body: the game catalogues from the player's own Sync Inventory (CatalogueDirectory, HellForge.Core GameCatalog), and
    // the game client's feature switches (game-client-config.json, with the idle kick turned off).
    // "reverse" serves an array source back to front: the warbond list (/SeasonPass) was read from the client's memory,
    // which holds it oldest first, and served so the game listed it oldest first, Helldivers Mobilize at the top, where
    // the live game lists the newest first.
    public static Dictionary<string, JsonElement> LoadStartupFixtures()
    {
        using var document = LoadResource("startup-fixtures.json");
        var fixtures = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        foreach (var endpoint in document.RootElement.GetProperty("endpoints").EnumerateArray())
        {
            var body = endpoint.GetProperty("body").Clone();
            if (endpoint.TryGetProperty("bodySource", out var source))
            {
                var parts = source.GetString()!.Split('#');
                using var data = LoadResource(parts[0]);
                body = data.RootElement.GetProperty(parts.Length > 1 ? parts[1] : "items").Clone();
            }
            if (endpoint.TryGetProperty("reverse", out var reverse) && reverse.GetBoolean())
                body = JsonSerializer.SerializeToElement(new JsonArray([.. body.EnumerateArray().Reverse()
                    .Select(entry => JsonNode.Parse(entry.GetRawText()))]), BackendJson.Default.JsonNode);
            var path = endpoint.GetProperty("path").GetString()!;
            if (path == "/Configuration/GameClient") body = IdleKick.TurnOff(body);
            if (path == "/Mission/RewardEntries") body = MissionBadges.Startup();
            fixtures.Add(path, body);
        }
        return fixtures;
    }

    static (MissionService? Service, MissionSelection? Selection) MissionRewards(BackendSettings settings, ProfileStore? profile, HellForgeWar? hellforgeWar)
    {
        if (profile == null) return (null, null);
        var receiptDirectory = settings.SandboxStatsDirectory ?? settings.MissionReceiptDirectory;
        var titles = receiptDirectory != null && settings.Mode == LoginMode.LocalSession
            ? settings.MissionDefinitionTitles ?? MissionDefinitionTitleMap.Load() : null;
        var trace = new MissionDecisionTrace(settings.EvidenceDirectory, observeOnly: titles is not { Count: > 0 });
        var authority = settings.MissionRoleAuthority;
        var missionSelection = titles is { Count: > 0 }
            ? new MissionSelection(titles, MissionTimers(receiptDirectory), MissionCountdownWitness.TryCreate(settings))
            {
                Trace = trace,
                LoadedTitle = authority != null
                    ? (faction, definition, difficulty) => authority.LoadedTitle(faction, definition, difficulty, settings.VerifiedGameBuild) : null
            } : null;
        var missions = new MissionService(profile, settings.Pickups)
        {
            Registered = settings.RegisteredItems, LocalAccount = settings.LocalAccount, Reports = hellforgeWar,
            StatusDirectory = settings.Mode == LoginMode.LocalSession ? receiptDirectory : null,
            HostMissionValues = settings.HostMissionValues,
            MissionStatsPath = settings.MissionStatsPath, MissionStatsChangesPath = settings.MissionStatsChangesPath,
            ResolveMissionScope = missionSelection != null ? missionSelection.ResolveScope : null,
            ResolveObjectiveRoles = authority != null ? scope => authority.ReadFor(scope, settings.VerifiedGameBuild) : null,
            Trace = trace
        };
        return (missions, missionSelection);
    }


    static MissionTimerHandoff? MissionTimers(string? directory)
    {
        if (directory == null) return null;
        var timers = new MissionTimerHandoff(directory);
        try
        {
            // The backend starts before the copied game's editor directory is needed.
            Directory.CreateDirectory(directory);
            if (timers.Clear()) return timers;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        Console.Error.WriteLine("Local mission timer: deployment handoff unavailable for this session.");
        return null;
    }

    public static WebApplication Create(BackendSettings settings)
    {
        CheckSettings(settings);
        var fixtures = Fixtures(settings);
        var (hellforgeWar, liveWar) = Wars(settings);
        var profile = settings.Profile;
        if (settings.StartupFixtures) profile ??= ProfileStore.Open(null);
        var (missions, missionSelection) = MissionRewards(settings, profile, hellforgeWar);
        // Friends' lobbies and profiles for the social tab, filled by multiplayer when a caller supplies it.
        var presence = settings.Presence ?? new FriendPresence();
        var playFab = new PlayFabService(presence);
        string? captureBodies = settings.CaptureMissionBodies ? Path.Combine(settings.EvidenceDirectory, "mission-bodies") : null;
        if (captureBodies != null) Directory.CreateDirectory(captureBodies);
        var seasonPassDetails = settings.StartupFixtures ? SeasonPassDetails() : new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        // The war clock continues from the imported war's time; the client re-polls it (parser 0x10817b0). A caller's
        // clock is shared with multiplayer, which aligns it with a host's.
        var warClock = settings.WarClock ?? new WarClock();
        // A live war (LiveWar) has set the clock from its own Status; otherwise it continues from the embedded war.
        // Players' public keys, shared with multiplayer when a caller supplies them.
        var accountKeys = settings.AccountKeys ?? new AccountKeys();
        if (settings.StartupFixtures && liveWar?.HasWar != true)
        {
            using var war = LoadResource("war-data.json");
            warClock.Set(war.RootElement.GetProperty("status").GetProperty("time").GetInt64());
        }
        var startup = new StartupBodies(profile, liveWar, fixtures);
        if (settings.RegisteredItems != null)
        {
            settings.RegisteredItems.Source = path => startup.TryGet(path, out var body, out _) ? body : null;
            settings.RegisteredItems.ModProgress = profile != null ? profile.ModProgress : null;
        }
        if (settings.ModWarbonds != null) ConnectModWarbonds(settings.ModWarbonds, settings.RegisteredItems, startup, profile);
        // Purchases price items by the catalogue the game was served, mods' registered items included.
        JsonElement? Catalogue(uint mixId)
        {
            if (!startup.TryGet("/Progression/items", out var items, out _)) return null;
            items = settings.RegisteredItems?.Apply("/Progression/items", items) ?? items;
            foreach (var item in items.EnumerateArray())
                if (item.TryGetProperty("mixId", out var id) && id.TryGetUInt32(out var found) && found == mixId) return item;
            return null;
        }
        var purchases = profile != null ? new Purchases(profile, Catalogue, settings.ModWarbonds) { Registered = settings.RegisteredItems } : null;
        var warServices = settings.StartupFixtures ? PolledWarServices(settings, warClock, profile, accountKeys, hellforgeWar) : null;
        Directory.CreateDirectory(settings.EvidenceDirectory);
        var auditPath = Path.Combine(settings.EvidenceDirectory, "requests.jsonl");
        // A fresh evidence directory prevents accidental mixing of runs.
        using (new FileStream(auditPath, FileMode.CreateNew, FileAccess.Write)) { }
        var builder = WebApplication.CreateEmptyBuilder(new WebApplicationOptions
        {
            ApplicationName = typeof(LocalBackend).Assembly.GetName().Name,
            EnvironmentName = "Production"
        });
        builder.WebHost.UseKestrel(options =>
        {
            options.Listen(IPAddress.Loopback, settings.Port);
            options.Limits.MaxRequestBodySize = MaximumBodyBytes;
        });
        var app = builder.Build();
        var requests = new Requests
        {
            Mode = settings.Mode, StartupFixtures = settings.StartupFixtures, Profile = profile, Missions = missions, Purchases = purchases, War = warServices, Presence = presence,
            PlayFab = playFab, MissionIdentity = MissionIdentityEvidence.TryCreate(settings), MissionSelection = missionSelection, CaptureBodies = captureBodies, SeasonPassDetails = seasonPassDetails, WarClock = warClock,
            AccountKeys = accountKeys, RegisteredItems = settings.RegisteredItems, ModWarbonds = settings.ModWarbonds, Startup = startup, AuditPath = auditPath, Browse = settings.Browse,
            LiveMods = settings.LiveMods, Planets = settings.Planets
        };
        app.Run(requests.HandleAsync);
        return app;
    }

    // --war open: the all-planets war (OpenWar) replaces the live war; the HellForge war does too.
    static (HellForgeWar? HellForge, IServedWar? Served) Wars(BackendSettings settings) =>
        settings.OpenWar ? (null, null) : (settings.HellForgeWar, (IServedWar?)settings.HellForgeWar ?? settings.LiveWar);

    // The war's polled services (major orders, dispatches, mail...), with the war script's content when there is one.
    static WarServices PolledWarServices(BackendSettings settings, WarClock warClock, ProfileStore? profile, AccountKeys accountKeys, HellForgeWar? hellforgeWar)
    {
        var warLog = Path.Combine(settings.EvidenceDirectory, "war-script.log");
        return new WarServices(settings.WarScript, warClock, profile, () => accountKeys.LocalId ?? 0, message =>
        {
            lock (warLog) File.AppendAllText(warLog, DateTime.UtcNow.ToString("HH:mm:ss.fff", System.Globalization.CultureInfo.InvariantCulture) + " " + message + Environment.NewLine);
        }, hellforgeWar);
    }

    // Mods' warbonds read the startup bodies and the registered items, and decide which registered items the profile holds
    // from what it has bought (its saved purchasedSeasonPassItems); what it holds leaves its items out of their pages.
    static void ConnectModWarbonds(ModWarbondService modWarbonds, RegisteredItems? registered, StartupBodies startup, ProfileStore? profile)
    {
        modWarbonds.Source = path => startup.TryGet(path, out var body, out _) ? body : null;
        modWarbonds.Registered = registered;
        modWarbonds.Purchased = () => profile != null && profile.TryGetResponse("/Progression", out var progression) &&
            progression.TryGetProperty("purchasedSeasonPassItems", out var bought) && bought.ValueKind == JsonValueKind.Array
            ? bought.EnumerateArray().Where(b => b.TryGetInt64(out _)).Select(b => b.GetInt64()).ToHashSet() : new HashSet<long>();
        modWarbonds.Holds = () => profile != null && profile.TryGetResponse("/Progression/inventory", out var inventory) &&
            inventory.TryGetProperty("items", out var items) && items.ValueKind == JsonValueKind.Array
            ? items.EnumerateArray().Where(i => i.TryGetProperty("mixId", out var m) && m.TryGetUInt32(out _) && i.TryGetProperty("amount", out var a) &&
                a.TryGetInt64(out var n) && n > 0).Select(i => i.GetProperty("mixId").GetUInt32()).ToHashSet() : new HashSet<uint>();
        if (registered == null) return;
        registered.Withheld = modWarbonds.Withheld;
        // each warbond's spent counter, and its token when it has one, in the catalogue and the inventory
        registered.ReservedCatalogue = registered.ReservedInventory = modWarbonds.Warbonds.Count + modWarbonds.Warbonds.Count(w => w.HasToken);
    }

    static void CheckSettings(BackendSettings settings)
    {
        if (settings.Port is < 0 or > 65535) throw new ArgumentOutOfRangeException("port");
        if (!Enum.IsDefined(settings.Mode)) throw new ArgumentOutOfRangeException("mode");
        if (settings.StartupFixtures && settings.Mode != LoginMode.LocalSession)
            throw new ArgumentException("Startup fixtures require local-session mode.");
        if (settings.Profile != null && !settings.StartupFixtures) throw new ArgumentException("A profile requires startup fixtures.");
    }

    // The startup bodies: the embedded fixtures, with a development catalogue or override in their place, and the
    // all-planets war's Status.
    static Dictionary<string, JsonElement> Fixtures(BackendSettings settings)
    {
        var fixtures = settings.StartupFixtures ? LoadStartupFixtures() : new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        if (settings.ItemCatalog != null)
        {
            if (!settings.StartupFixtures) throw new ArgumentException("An item catalogue requires startup fixtures.");
            using var data = JsonDocument.Parse(File.ReadAllText(settings.ItemCatalog));
            fixtures["/Progression/items"] = data.RootElement.GetProperty("items").Clone();
        }
        if (settings.FixtureOverride != null)
        {
            if (!settings.StartupFixtures) throw new ArgumentException("A fixture override requires startup fixtures.");
            Override(fixtures, settings.FixtureOverride);
        }
        // --war open: the all-planets war (OpenWar), made from the frozen war's bodies.
        if (settings.OpenWar)
        {
            if (!settings.StartupFixtures) throw new ArgumentException("The all-planets war requires startup fixtures.");
            fixtures[$"/WarSeason/{LiveWar.WarId}/Status"] = OpenWar.Status(fixtures[$"/WarSeason/{LiveWar.WarId}/warinfo"], fixtures[$"/WarSeason/{LiveWar.WarId}/Status"], seed: settings.WarSeed,
                dealSubfactions: settings.DealSubfactions, dealSeaf: settings.DealSeaf);
        }
        return fixtures;
    }

    static void Override(Dictionary<string, JsonElement> fixtures, string fixtureOverride)
    {
        using var data = JsonDocument.Parse(File.ReadAllText(fixtureOverride));
        foreach (var entry in data.RootElement.EnumerateObject())
        {
            if (!fixtures.ContainsKey(entry.Name)) throw new ArgumentException("Override for an unknown fixture: " + entry.Name);
            fixtures[entry.Name] = entry.Value.Clone();
        }
    }

    // Warbond pages (GET /SeasonPass/<id32>, request 0x6a23fbc2, parser 0x1068a80) from the snapshot export.
    static Dictionary<string, JsonElement> SeasonPassDetails()
    {
        var seasonPassDetails = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        using var data = LoadResource("progression-data.json");
        if (data.RootElement.TryGetProperty("seasonPassDetails", out var details))
            foreach (var detail in details.EnumerateObject()) seasonPassDetails[detail.Name] = detail.Value.Clone();
        return seasonPassDetails;
    }

    // A startup path's body: the local profile's, else the live or HellForge war's (for a path the fixtures serve), else
    // the synthetic fixture's; source says which, for the audit.
    sealed class StartupBodies(ProfileStore? profile, IServedWar? liveWar, Dictionary<string, JsonElement> fixtures)
    {
        public bool TryGet(string path, out JsonElement body, out string source)
        {
            source = "local_profile";
            if (profile != null && profile.TryGetResponse(path, out body)) return true;
            if (liveWar != null && fixtures.ContainsKey(path) && liveWar.TryGet(path, out body))
            {
                source = liveWar.Source;
                return true;
            }
            source = "synthetic_startup_fixture";
            return fixtures.TryGetValue(path, out body);
        }
    }
}
