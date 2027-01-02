using System.Text.Json;
using HellForge.LocalBackend;

if (args.Contains("--help"))
{
    Console.WriteLine("HellForge.LocalBackend [--port 0..65535] [--mode local-session|reject-gmi] [--startup-fixtures true|false] [--profile-dir <directory>] [--lifetime-seconds 0..300] [--evidence <new directory>]");
    Console.WriteLine("HellForge.LocalBackend profile show <directory>");
    Console.WriteLine("HellForge.LocalBackend profile apply-template <directory> <template>   (replaces the inventory; server must be stopped)");
    Console.WriteLine("HellForge.LocalBackend profile add-template-items <directory> <template>   (adds only missing items; server must be stopped)");
    Console.WriteLine("HellForge.LocalBackend profile import-preview <directory> [template]   (the account snapshot against the profile, as JSON)");
    Console.WriteLine("HellForge.LocalBackend profile import <directory> [template]   (applies the account snapshot with the profile's account-import.json; backs up first; server must be stopped)");
    Console.WriteLine("HellForge.LocalBackend profile restore <directory> <backup file>   (backs up first; server must be stopped)");
    Console.WriteLine("--item-catalog <file> (development) serves that file's \"items\" array as /Progression/items.");
    Console.WriteLine("--profile-template <name> sets the inventory of a newly created profile: " + string.Join(", ", ProfileStore.TemplateNames));
    Console.WriteLine("Synthetic loopback-only login service. Default port 0 selects a free port. No game launch or routing changes.");
    Console.WriteLine("--profile-dir keeps a persistent local profile (requires startup fixtures); a new one starts from fixture defaults.");
    Console.WriteLine("--live-war <cache file> follows the live galactic war read-only through the community mirror " + LiveWar.Mirror + " (fetched before ready, then every 5 minutes; the cache is used offline).");
    Console.WriteLine("HellForge.LocalBackend paid-list <catalogue folder> <file>   writes the paid item list (data/paid-items.json) from a catalogue of the supported build.");
    Console.WriteLine("HellForge.LocalBackend fetch-live-war <cache file>   fetches the live war once into the cache file, for a session with no network (HELLFORGE_LINUX_NETNS=1 serves it without refreshing).");
    Console.WriteLine("--war hellforge --war-cache <cache file> [--war-server <url>] follows the HellForge war (default " + HellForge.Core.WarServer.Default + ", or " + HellForge.Core.WarServer.EnvironmentVariable + "): its snapshot fetched before ready, then every minute, the cache used offline; the game's missions are reported to it.");
    Console.WriteLine("HellForge.LocalBackend fetch-hellforge-war <installation> [<server>]   fetches the HellForge war once into the installation's cache for that server (the installation's saved server without one), for a session with no network.");
    Console.WriteLine("--war open serves the all-planets war instead: the frozen war with every planet but Super Earth an enemy's, each with a liberation campaign, and Super Earth's mega cities attacked by the Illuminate (no --live-war).");
    Console.WriteLine("--pipe <name> serves the game's lobby stand-in on that named pipe; --link none|steam:<steam_api64.dll>|udp:<id>:<port>:<peer>=<port>,... reaches friends' backends; --mod-digest <text> must match theirs; --mod-list <file> names its mods, so a refused join says which differ; --modset <file> is the session's mod set, which joiners lacking its mods may download; --directory <folder> lists public lobbies in a folder (the loopback harness; Steam's directory otherwise); --rejoin <file> (after a mod sync, a ModSyncSession) invites the game back into that host's lobby once it is on the ship.");
    Console.WriteLine("--live-run <run id> serves the game's live pipe in a solo session (a multiplayer session's comes with stats sharing); with --mods, --modset and --session-mods <file> (the mods the session runs), the launcher can change the session's mods without a restart (POST /hellforge/live-mods). --cli <HellForge.Cli.exe> builds a change's source mods and game data first (mods-live).");
    return 0;
}
if (args is ["profile", "show", var showDirectory])
{
    try
    {
        // Validates without taking the lease, so it also works while a server is running.
        Console.WriteLine(ProfileStore.Load(Path.Combine(showDirectory, ProfileStore.FileName)).ToJsonString(new JsonSerializerOptions { WriteIndented = true }));
        return 0;
    }
    catch (Exception error) when (error is InvalidDataException or IOException or UnauthorizedAccessException)
    {
        Console.Error.WriteLine($"HellForge local backend: {error.Message}");
        return 1;
    }
}
// Every other profile command opens the profile, which reads the game catalogues.
if (args is ["profile", not "show", var commandProfile, ..] && LocalBackend.UseInstallationCatalogue(commandProfile) is { } noCatalogue)
{
    Console.Error.WriteLine("HellForge local backend: " + noCatalogue);
    return 1;
}
if (args is ["profile", var templateCommand and ("apply-template" or "add-template-items"), var templateDirectory, var templateName])
{
    try
    {
        using var store = ProfileStore.Open(templateDirectory);
        if (templateCommand == "add-template-items")
        {
            Console.WriteLine($"Added {store.AddMissingTemplateItems(templateName)} items from template '{templateName}' to {store.FilePath}");
            return 0;
        }
        store.ApplyTemplate(templateName);
        Console.WriteLine($"Applied template '{templateName}' to {store.FilePath}");
        return 0;
    }
    catch (Exception error) when (error is ArgumentException or InvalidDataException or IOException or UnauthorizedAccessException)
    {
        Console.Error.WriteLine($"HellForge local backend: {error.Message}");
        return 1;
    }
}
if (args is ["profile", var accountCommand and ("import-preview" or "import"), var accountDirectory, .. var accountTemplate] && accountTemplate.Length <= 1)
{
    ulong? account;
    try { account = AccountCommands.SignedInAccount(accountDirectory); }
    catch (InvalidOperationException error)
    {
        Console.Error.WriteLine("HellForge local backend: " + error.Message);
        return 1;
    }
    return accountCommand == "import"
        ? AccountCommands.Import(accountDirectory, accountTemplate.FirstOrDefault(), account, Console.Out, Console.Error)
        : AccountCommands.Preview(accountDirectory, accountTemplate.FirstOrDefault(), account, Console.Out, Console.Error);
}
if (args is ["profile", "restore", var restoreDirectory, var backupFile])
    return AccountCommands.Restore(restoreDirectory, backupFile, Console.Out, Console.Error);
// For maintainers: the compiled paid item list (HellForge.Core PaidItems, data/paid-items.json) from a catalogue of the
// supported build, when that build changes.
if (args is ["paid-list", var listCatalogue, var listFile])
{
    LocalBackend.CatalogueDirectory = Path.GetFullPath(listCatalogue);
    File.WriteAllText(listFile, PaidContentSet.FromCatalogue().ToPaidItems(PaidContentSet.CatalogueBuild()).ToJson());
    return 0;
}
if (args is ["fetch-live-war", var fetchCache])
    return await LiveWar.FetchOnceAsync(fetchCache, Console.WriteLine) ? 0 : 1;
if (args is ["fetch-hellforge-war", var hellforgeInstall, .. var fetchServer] && fetchServer.Length <= 1)
{
    try
    {
        // the server a session would use: the one named, else HELLFORGE_WAR_SERVER, else the installation's saved one
        var saved = HellForge.Core.SessionFiles.ReadJson(Path.Combine(hellforgeInstall, "launcher-settings.json")) is { } settings
            ? HellForge.Core.SessionFiles.Text(settings, "warServer") : "";
        var server = HellForgeServer(fetchServer.FirstOrDefault() ?? Environment.GetEnvironmentVariable(HellForge.Core.WarServer.EnvironmentVariable) ??
            (saved.Length > 0 ? saved : null));
        return await HellForgeWar.FetchOnceAsync(HellForge.Core.WarServer.CachePath(Path.GetFullPath(hellforgeInstall), server), server, Console.WriteLine) ? 0 : 1;
    }
    catch (ArgumentException error)
    {
        Console.Error.WriteLine($"HellForge local backend: {error.Message}");
        return 1;
    }
}
try
{
    var options = BackendOptions.Parse(args);
    // The game catalogues (HellForge.Core GameCatalog): HellForge ships none, so a backend that serves the game needs the
    // installation's, assembled from the player's own Sync Inventory.
    if (options.GetValueOrDefault("--catalogue") is { } catalogue) LocalBackend.CatalogueDirectory = Path.GetFullPath(catalogue);
    if (!int.TryParse(options.GetValueOrDefault("--port", "0"), out var port) || port is < 0 or > 65535)
        throw new ArgumentException("Port must be between 0 and 65535.");
    var mode = options.GetValueOrDefault("--mode", "local-session") switch
    {
        "local-session" => LoginMode.LocalSession,
        "reject-gmi" => LoginMode.RejectGmi,
        _ => throw new ArgumentException("Mode must be local-session or reject-gmi.")
    };
    var evidence = Path.GetFullPath(options.GetValueOrDefault("--evidence") ??
        Path.Combine("artifacts", "local-backend", Guid.NewGuid().ToString("N")));
    if (!bool.TryParse(options.GetValueOrDefault("--startup-fixtures", "false"), out var startupFixtures))
        throw new ArgumentException("Startup fixtures must be true or false.");
    if (!int.TryParse(options.GetValueOrDefault("--lifetime-seconds", "0"), out var lifetimeSeconds) ||
        lifetimeSeconds is < 0 or > 300)
        throw new ArgumentException("Lifetime must be between 0 (unlimited) and 300 seconds.");
    var profileDirectory = options.GetValueOrDefault("--profile-dir");
    if (profileDirectory != null && !startupFixtures) throw new ArgumentException("--profile-dir requires --startup-fixtures true.");
    using var lifetime = new CancellationTokenSource();
    if (lifetimeSeconds > 0) lifetime.CancelAfter(TimeSpan.FromSeconds(lifetimeSeconds));
    var profileTemplate = options.GetValueOrDefault("--profile-template");
    if (profileTemplate != null && !startupFixtures) throw new ArgumentException("--profile-template requires --startup-fixtures true.");
    using var profile = startupFixtures ? ProfileStore.Open(profileDirectory, profileTemplate) : null;
    // Premium items (OwnershipFilter): served only from the profile's account snapshot, when it is sealed on this PC for
    // the Steam account signed in now. The rest of a snapshot reaches the profile only through an import the player
    // chose (AccountCommands), never at start. The same snapshot and account decide which mods built on premium content
    // a live change may bring (LiveMods.Premium).
    var snapshotDir = profileDirectory != null ? HellForge.Core.InventorySync.SnapshotDirectoryFromProfileDir(profileDirectory) : null;
    var steamAccount = HellForge.Core.SteamAccount.Current();
    var paidContent = PaidContentSet.Load();
    if (profile != null)
    {
        profile.Ownership =OwnershipFilter.ForSnapshot(paidContent, snapshotDir, steamAccount, out var refusal);
        profile.Ownership.EarnWarbonds = ProfileStore.EarnsWarbonds(profileTemplate);
        Console.Error.WriteLine(refusal != null ? "[premium] none unlocked: " + refusal
            : "[premium] " + profile.Ownership.OwnedPaidCount + " premium items from the account snapshot");
    }
    var warClock = new WarClock();
    var accountKeys = new AccountKeys();
    var presence = new FriendPresence();
    var pickups = new PickupRelay();
    // --sandbox: the session's game runs at low integrity, so it writes only into the run's game folder (PlaySession's
    // gameOut), and the pipes it opens carry a low label (PipeServer)
    var sandboxed = options.GetValueOrDefault("--sandbox") == "true";
    var registeredItems = new RegisteredItems(RegisteredItems.PathFor(evidence, sandboxed));
    // Premium content mods build on: a copy of a premium base follows the player's ownership, and the mods mods-stage
    // locked (--premium-locked: their declared premium list is not owned) add nothing to the inventory.
    if (profile?.Ownership is { } ownership) registeredItems.OwnsBase = ownership.IsAllowed;
    registeredItems.Reserved = paidContent.IsReserved;
    registeredItems.ReservedStratagemId = paidContent.IsReservedStratagemId;
    registeredItems.LockedMods = HellForge.Core.PremiumMods.ReadLocked(options.GetValueOrDefault("--premium-locked"));
    // --mod-warbonds <file>: the warbonds the session's mods add (mods-stage writes it; HellForge.Core ModWarbonds), sold
    // like the game's; an unlock-all profile has bought them all.
    IReadOnlyList<HellForge.Core.ModWarbonds.Warbond> modWarbondList = [];
    try { modWarbondList = HellForge.Core.ModWarbonds.Read(options.GetValueOrDefault("--mod-warbonds")); }
    catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException or InvalidDataException or KeyNotFoundException or InvalidOperationException or FormatException)
    {
        Console.Error.WriteLine("[mod warbonds] none served: the session's warbonds could not be read (" + error.Message + ")");
    }
    var modWarbonds = new ModWarbondService(modWarbondList)
    {
        IsAllowed = profile?.Ownership is { } owner ? owner.IsAllowed : null,
        IsPaid = paidContent.IsPaid,
        UnlockAll = profileTemplate != null && profileTemplate.Contains("unlock-all", StringComparison.Ordinal),
    };
    // --live-war <cache file>: follow the live galactic war read-only through the community mirror (LiveWar).
    Directory.CreateDirectory(evidence);
    var liveWarLog = Path.Combine(evidence, "live-war.log");
    // --war open: the all-planets war (OpenWar); --war hellforge: the HellForge war (HellForgeWar). Either takes the
    // place of the live war.
    var war = options.GetValueOrDefault("--war");
    if (war is not (null or HellForge.Core.OpenWar.Mode or HellForgeWar.Mode)) throw new ArgumentException("--war takes \"" + HellForge.Core.OpenWar.Mode + "\" or \"" + HellForgeWar.Mode + "\".");
    var openWar = war == HellForge.Core.OpenWar.Mode;
    // --war-seed <n>: the all-planets war's subfaction seed (0 the default layout)
    var warSeed = options.GetValueOrDefault("--war-seed") is { } seedText
        ? uint.TryParse(seedText, System.Globalization.NumberStyles.None, System.Globalization.CultureInfo.InvariantCulture, out var parsed) ? parsed
            : throw new ArgumentException("--war-seed takes a whole number from 0 to 4294967295.")
        : 0u;
    // --war-subfactions / --war-seaf yes|no: whether it deals its subfactions and SEAF allies from the seed (yes, the
    // default) or keeps the frozen war's
    bool Deal(string name) => options.GetValueOrDefault(name) switch
    {
        null or "yes" => true,
        "no" => false,
        _ => throw new ArgumentException(name + " takes yes or no."),
    };
    var dealSubfactions = Deal("--war-subfactions");
    var dealSeaf = Deal("--war-seaf");
    await using var liveWar = !openWar && war != HellForgeWar.Mode && options.GetValueOrDefault("--live-war") is { } liveWarCache && startupFixtures
        ? await LiveWar.StartAsync(liveWarCache, warClock, message =>
        {
            lock (liveWarLog) File.AppendAllText(liveWarLog, DateTime.UtcNow.ToString("HH:mm:ss.fff", System.Globalization.CultureInfo.InvariantCulture) + " " + HellForge.Core.Privacy.Scrub(message) + Environment.NewLine);
        }, cacheOnly: Environment.GetEnvironmentVariable("HELLFORGE_LINUX_NETNS") == "1") // Linux: fetched before the namespace
        : null;
    // --war hellforge --war-cache <file> [--war-server <url>]: the HellForge war, its snapshot cached in that file; the
    // installation's id (HellForge.Core.InstallId) is kept beside the installation's settings, where the session runner
    // puts the cache's folder (WarServer.CachePath).
    var hellforgeLog = Path.Combine(evidence, "hellforge-war.log");
    if (war == HellForgeWar.Mode && options.GetValueOrDefault("--war-cache") == null) throw new ArgumentException("--war hellforge needs --war-cache <file>.");
    await using var hellforgeWar = war == HellForgeWar.Mode && startupFixtures
        ? await HellForgeWar.StartAsync(options["--war-cache"], HellForgeServer(options.GetValueOrDefault("--war-server")),
            HellForge.Core.InstallId.Get(Path.GetDirectoryName(Path.GetDirectoryName(Path.GetFullPath(options["--war-cache"])))!), warClock, message =>
            {
                lock (hellforgeLog) File.AppendAllText(hellforgeLog, DateTime.UtcNow.ToString("HH:mm:ss.fff", System.Globalization.CultureInfo.InvariantCulture) + " " + HellForge.Core.Privacy.Scrub(message) + Environment.NewLine);
            }, new HellForgeWar.Options(CacheOnly: Environment.GetEnvironmentVariable("HELLFORGE_LINUX_NETNS") == "1")) // Linux: fetched before the namespace
        : null;
    var liveMods = new LiveModsHub();
    var browse = new HellForge.LocalBackend.Multiplayer.BrowseApi();
    // --planet-modifiers <file>: the player's planet modifiers (PlanetOverrides), read again as it changes; a host's
    // replace them while this machine is joined to it (PlanetShare)
    var planetLog = Path.Combine(evidence, "planet-modifiers.log");
    var planets = new PlanetOverrides(options.GetValueOrDefault("--planet-modifiers") is { } planetFile ? Path.GetFullPath(planetFile) : null, message =>
    {
        lock (planetLog) File.AppendAllText(planetLog, DateTime.UtcNow.ToString("HH:mm:ss.fff", System.Globalization.CultureInfo.InvariantCulture) + " " + message + Environment.NewLine);
    });
    HellForge.LocalBackend.Multiplayer.StatsShare? missionStats = null;
    await using var app = LocalBackend.Create(new BackendSettings(port, evidence, mode)
    {
        StartupFixtures = startupFixtures, Profile = profile, ItemCatalog = options.GetValueOrDefault("--item-catalog"),
        FixtureOverride = options.GetValueOrDefault("--fixture-override"), CaptureMissionBodies = options.GetValueOrDefault("--capture-mission-bodies") == "true",
        WarClock = warClock, AccountKeys = accountKeys, LiveWar = liveWar, HellForgeWar = hellforgeWar, Presence = presence, RegisteredItems = registeredItems, ModWarbonds = modWarbonds, LocalAccount = steamAccount, OpenWar = openWar, WarSeed = warSeed,
        DealSubfactions = dealSubfactions, DealSeaf = dealSeaf, LiveMods = liveMods, Pickups = pickups, Browse = browse, Planets = planets,
        // --war-script <file>: major orders, dispatches, reward mail and war additions (WarServices); read again as it changes
        WarScript = options.GetValueOrDefault("--war-script") is { } warScript ? Path.GetFullPath(warScript) : null,
        HostMissionValues = () => Volatile.Read(ref missionStats)?.HostMissionValues,
        MissionStatsPath = options.GetValueOrDefault("--mission-stats"),
        MissionStatsChangesPath = options.GetValueOrDefault("--mission-stats-changes"),
        VerifiedGameBuild = options.GetValueOrDefault("--verified-game-build"),
        MissionRoleAuthority = MissionObjectiveRoleSnapshot.LocalAuthority(evidence, options.GetValueOrDefault("--mission-role-session"),
            options.GetValueOrDefault("--verified-game-build"), sandboxed,
            startupFixtures && mode == LoginMode.LocalSession && options.ContainsKey("--mission-stats")),
        SandboxStatsDirectory = sandboxed ? Path.Combine(Path.GetDirectoryName(Path.GetFullPath(evidence))!, "game", "sandbox-stats") : null,
        MissionReceiptDirectory = !sandboxed && startupFixtures && options.ContainsKey("--mission-stats")
            ? Path.Combine(Path.GetDirectoryName(Path.GetFullPath(evidence))!, "mission-deployment") : null
    });
    await app.StartAsync(lifetime.Token);
    var pipeName = options.GetValueOrDefault("--pipe");
    HellForge.Core.PipeServer.LowIntegrityClients = sandboxed;
    // --mod-list <file>: the digest's mods one by one (ModlistDiff's form), so a refused join can say which differ
    var modList = options.GetValueOrDefault("--mod-list") is { } modListFile ? File.ReadAllText(modListFile) : null;
    await using var multiplayer = pipeName != null
        ? HellForge.LocalBackend.Multiplayer.MultiplayerHost.Start(new(pipeName, options.GetValueOrDefault("--link", "none"), options.GetValueOrDefault("--mod-digest", "none"), evidence)
        {
            WarClock = warClock, AccountKeys = accountKeys, Presence = presence, ModsFolder = options.GetValueOrDefault("--mods"), ModList = modList,
            ModSetFile = options.GetValueOrDefault("--modset"), DirectoryFolder = options.GetValueOrDefault("--directory"), RejoinFile = options.GetValueOrDefault("--rejoin"),
            SandboxStats = sandboxed ? Path.Combine(Path.GetDirectoryName(Path.GetFullPath(evidence))!, "game", "sandbox-stats") : null, Sandboxed = sandboxed,
            Pickups = pickups, Planets = planets
        })
        : null;
    Volatile.Write(ref missionStats, multiplayer?.Stats);
    // The game's live pipe: a multiplayer session's comes with stats sharing (StatsShare); a solo session's is served here
    // (--live-run). With it the session's mods can change without a restart (LiveMods).
    await using var soloLive = multiplayer?.Stats == null && options.GetValueOrDefault("--live-run") is { } liveRun ? new HellForge.Core.LiveEditServer(liveRun) : null;
    soloLive?.Start();
    if ((multiplayer?.Stats?.Live ?? soloLive) is { } livePipe && options.GetValueOrDefault("--session-mods") is { } sessionModsFile &&
        options.GetValueOrDefault("--mods") is { } liveModsFolder && options.GetValueOrDefault("--modset") is { } liveModSetFile)
    {
        var liveLog = Path.Combine(evidence, "live-mods.log");
        var liveLogLock = new object();
        // the installation is the one whose mods folder this is (mods-stage's --install)
        var liveInstall = new HellForge.Core.InstallLayout(Path.GetDirectoryName(Path.GetFullPath(liveModsFolder))!);
        liveMods.Service = new LiveMods(livePipe, liveModsFolder, sessionModsFile, liveModSetFile, message =>
        {
            lock (liveLogLock) File.AppendAllText(liveLog, DateTime.UtcNow.ToString("HH:mm:ss.fff", System.Globalization.CultureInfo.InvariantCulture) + " " + message + Environment.NewLine);
        }, options.GetValueOrDefault("--cli"))
        {
            Premium = () => HellForge.Core.PremiumMods.ForLiveChange(liveInstall, snapshotDir, steamAccount)
        };
        if (multiplayer != null)
        {
            liveMods.Service.Changed += multiplayer.ModsChanged;
            liveMods.Service.Changing += multiplayer.ModsChanging;
        }
        // mod sync: the running game takes the host's mods when it can, instead of restarting, and is invited back into
        // the host's lobby at once (AutoRejoin from the ship)
        if (multiplayer?.Sync is { } sync)
        {
            var service = liveMods.Service;
            sync.CanApplyLive = service.CanApplySync;
            sync.ApplyLive = async session =>
            {
                var why = await service.ApplySyncAsync(session, CancellationToken.None);
                if (why == null) multiplayer.RejoinAfterLiveSync(session, session.Digest);
                return why;
            };
        }
    }
    if (multiplayer != null)
    {
        browse.Attach(multiplayer.Directory, multiplayer.Lobby, presence, multiplayer.Relays);
        multiplayer.ShowBrowser(browse); // the in-game browser (SDK 16)
    }
    var ready = new System.Text.Json.Nodes.JsonObject
    {
        ["scope"] = "synthetic-local-backend", ["urls"] = new System.Text.Json.Nodes.JsonArray(app.Urls.Select(u => (System.Text.Json.Nodes.JsonNode?)u).ToArray()),
        ["mode"] = mode.ToString(), ["evidence"] = evidence, ["startupFixtures"] = startupFixtures,
        ["profile"] = profile?.FilePath, ["profileCreated"] = profile?.Created, ["lifetimeSeconds"] = lifetimeSeconds
    };
    var json = ready.ToJsonString();
    await File.WriteAllTextAsync(Path.Combine(evidence, "ready.json"), json);
    Console.WriteLine(json);
    await app.WaitForShutdownAsync(lifetime.Token);
    await File.WriteAllTextAsync(Path.Combine(evidence, "stopped.json"),
        new System.Text.Json.Nodes.JsonObject { ["stoppedUtc"] = DateTimeOffset.UtcNow,
            ["reason"] = lifetime.IsCancellationRequested ? "lifetime_elapsed" : "shutdown_requested" }.ToJsonString());
    return 0;
}
catch (Exception error) when (error is ArgumentException or InvalidDataException or IOException or UnauthorizedAccessException)
{
    Console.Error.WriteLine($"HellForge local backend: {error.Message}");
    return 1;
}

// The HellForge war's server: the one named, else HELLFORGE_WAR_SERVER, else the default; https, or http to this PC.
static string HellForgeServer(string? named) =>
    HellForge.Core.WarServer.Normalize(named ?? Environment.GetEnvironmentVariable(HellForge.Core.WarServer.EnvironmentVariable) ?? HellForge.Core.WarServer.Default)
        ?? throw new ArgumentException("The war server must be an https address, or http to this PC (" + (named ?? HellForge.Core.WarServer.EnvironmentVariable) + ").");
