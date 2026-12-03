using System.Collections.ObjectModel;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text.Json;
using Avalonia;
using HellForge.Core;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Media.Immutable;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Shape = Avalonia.Controls.Shapes.Path;

namespace HellForge.Launcher;

public sealed class LogLine(string text, IBrush brush)
{
    public string Text { get; } = text;
    public IBrush Brush { get; } = brush;
}

enum Phase { Idle, Busy, Attention, Running, Ended, Failed }

// Front end for the engine's session runner, HellForge.Session.exe play (see SessionRunner). Polls the session files once a second
// and shows status, steps, the local profile and live backend requests.
public partial class MainWindow : Window
{
    const int MaxLogLines = 2000;
    static readonly string[] StepNames = ["Build mods", "Verify files", "Network block", "Launching", "Running"];
    const int BuildStep = 0, VerifyStep = 1, NetworkStep = 2, LaunchStep = 3, RunStep = 4;

    // HellForge's colours (App.axaml): its icon's red for steps done and actions, the editor's gold for work under way.
    static readonly IBrush Accent = Solid("#E5392B"), Gold = Solid("#FFC72C"), Green = Solid("#5FD08A"), Red = Solid("#FF6054"),
        Orange = Solid("#FFA235"), Grey = Solid("#9AA0A8"), Light = Solid("#C9CDD3"), Text = Solid("#E6E6E0"),
        Pending = Solid("#3A3E46"), White = Solid("#FFFFFF"), LauncherLine = Solid("#F08A7E"), ActiveFill = Solid("#26E5392B");

    readonly LauncherPaths paths;
    readonly SessionRunner runner = new();
    readonly LineTail requests = new();
    readonly ResultFile resultFile = new();
    readonly ObservableCollection<LogLine> lines = [];
    readonly DispatcherTimer poll = new() { Interval = TimeSpan.FromSeconds(1) };
    readonly List<(Border Circle, TextBlock Number, Shape Glyph, TextBlock Label)> steps = [];
    readonly List<ProgressBar> connectors = []; /* each step's track, to the next step: its progress */
    readonly List<ProfileTemplate> templates;
    List<LocalProfile> profiles = [];
    bool loadingProfiles, updatingStrangersUi;
    SelectableTextBlock? runPathText, profilePathText;
    TaskCompletionSource<bool>? confirm;
    string? runDirectory;
    bool runFinished;  // result.json has completedUtc and the runner is gone: the run cannot change again
    string? previousRunId;
    bool runLookupPending;
    // The first launch of a new installation can stop in the cryo pod: the client asks for /SeasonPass and then never
    // reaches its Pes requests (HellForge's startup research notes). The next launch goes through.
    static readonly TimeSpan IntroStallAfter = TimeSpan.FromSeconds(45);
    DateTime? seasonPassUtc;
    bool reachedShip;
    bool modProblemsShown; // this session's mod problems (result.json mods.problems) went to the console
    string? steamInputShown; // the Steam Input note (result.json steamInput, SteamInputNote) the console shows last
    bool stopRequested, stopKilled, closeConfirmed, scrollQueued;
    int stopAttempt;
    (int Index, bool Failed) shownStep = (-2, false);
    double? stepProgress; /* the current step's progress (0 .. 1), or null while it cannot be told */

    public MainWindow() : this(LauncherPaths.Find() ?? LauncherPaths.ForRepository(AppContext.BaseDirectory)) { }

    internal MainWindow(LauncherPaths paths)
    {
        this.paths = paths;
        playedRuntime = paths.InstallRoot != null ? SessionRuntime.Of(paths) : null;
        InitializeComponent();
        BuildSteps();
        BuildPaths();
        ConsoleList.ItemsSource = lines;
        templates = ProfileStore.LoadTemplates(paths);
        TemplateCombo.ItemsSource = templates;
        TemplateCombo.SelectedItem = templates.FirstOrDefault(t => t.Name == ProfileStore.FirstProfileTemplate) ??
            templates.FirstOrDefault(t => t.Name == ProfileStore.FallbackTemplate) ?? templates.FirstOrDefault();
        ShowTemplateDescription();
        LoadProfiles(ProfileStore.LoadSelected(paths));

        InitializeMods();
        InitializeWeaponLevels();
        InitializePlanets();
        InitializeSettingsImport();
        InitializeLanguages();
        InitializeSync();
        Nav.SelectionChanged += (_, _) => ShowPage(Nav.SelectedIndex);
        DiscordButton.Click += (_, _) => OpenLink(DiscordInvite);
        ToolTip.SetTip(DiscordButton, "Support, news and mods: the HellForge Discord (" + DiscordInvite + ")");
        PlayButton.Click += (_, _) => PlayClicked();
        GameRepairButton.Click += (_, _) => EnterSetup(repair: true);
        EndLeftoverProcessesButton.Click += (_, _) => EndLeftoverProcesses();
        DismissLeftoverProcessesButton.Click += (_, _) => LeftoverProcessesCard.IsVisible = false;
        ProfileCombo.SelectionChanged += (_, _) => OnProfileSelected();
        TemplateCombo.SelectionChanged += (_, _) => ShowTemplateDescription();
        NewProfileButton.Click += (_, _) => ShowNewProfileForm(!NewProfileForm.IsVisible);
        CancelProfileButton.Click += (_, _) => ShowNewProfileForm(false);
        CreateProfileButton.Click += (_, _) => CreateProfile();
        NewProfileName.TextChanged += (_, _) => NewProfileError.IsVisible = false;
        NewProfileName.KeyDown += (_, e) =>
        {
            if (e.Key == Key.Enter) CreateProfile();
            else if (e.Key == Key.Escape) ShowNewProfileForm(false);
        };
        OpenProfileButton.Click += (_, _) => OpenFolder(Selected.Folder);
        ConsoleLogsButton.Click += (_, _) => OpenFolder(runDirectory ?? paths.RunsFolder);
        ShareLogsButton.Click += (_, _) => SaveLogsToDesktop();
        CrashReportButton.Click += (_, _) => SaveCrashReport();
        CrashLogsButton.Click += (_, _) => SaveLogsToDesktop();
        CrashIssueButton.Click += (_, _) => OpenLink(CrashReport.IssuePage);
        SettingsLogsButton.Click += (_, _) => OpenFolder(runDirectory ?? paths.RunsFolder);
        OpenRootButton.Click += (_, _) => OpenFolder(paths.Root);
        ClearButton.Click += (_, _) => lines.Clear();
        AutoScroll.IsCheckedChanged += (_, _) => QueueScroll();
        ConfirmStop.Click += (_, _) => confirm?.TrySetResult(true);
        ConfirmCancel.Click += (_, _) => confirm?.TrySetResult(false);
        poll.Tick += (_, _) => Refresh();
        LocalPlayFabBox.IsChecked = ProfileStore.LoadLocalPlayFab(paths);
        LocalPlayFabBox.IsCheckedChanged += (_, _) => ProfileStore.SaveLocalPlayFab(paths, LocalPlayFabBox.IsChecked == true);
        SdkShimsBox.IsChecked = ProfileStore.LoadSdkShims(paths);
        SdkShimsBox.IsCheckedChanged += (_, _) => ProfileStore.SaveSdkShims(paths, SdkShimsBox.IsChecked == true);
        // Co-op over Steam relays is Linux's HELLFORGE_STEAM_UDP=1 (#62): on by default, and passed to a session only. The
        // game's lobby browser can turn it on while a session runs (ServeCoopRelays).
        SteamUdpOptions.IsVisible = OperatingSystem.IsLinux();
        SteamUdpBox.IsChecked = ProfileStore.LoadSteamUdp(paths);
        SteamUdpBox.IsCheckedChanged += (_, _) => ProfileStore.SaveSteamUdp(paths, SteamUdpBox.IsChecked == true);
        // The sandbox (docs/steam-bridge.md on Windows, docs/linux.md on Linux), then Play with strangers, whose default
        // follows it.
        InitializeSandboxSettings();
        InitializeStrangers();
        InitializeLiveChanges();
        var war = ProfileStore.LoadWar(paths);
        WarHellForgeRadio.IsChecked = war == ProfileStore.WarHellForge;
        WarLiveRadio.IsChecked = war == ProfileStore.WarLive;
        WarFrozenRadio.IsChecked = war == ProfileStore.WarFrozen;
        WarOpenRadio.IsChecked = war == ProfileStore.WarOpen;
        WarCustomRadio.IsChecked = war == ProfileStore.WarCustom;
        foreach (var (radio, mode) in new[] { (WarHellForgeRadio, ProfileStore.WarHellForge), (WarLiveRadio, ProfileStore.WarLive),
                     (WarFrozenRadio, ProfileStore.WarFrozen), (WarOpenRadio, ProfileStore.WarOpen), (WarCustomRadio, ProfileStore.WarCustom) })
            radio.IsCheckedChanged += (_, _) => { if (radio.IsChecked == true) ProfileStore.SaveWar(paths, mode); };
        // the HellForge war's server (WarServer): shown with that war, empty for HellForge's own, saved once it is an address
        // a session may use
        WarServerOptions.IsVisible = WarHellForgeRadio.IsChecked == true;
        WarHellForgeRadio.IsCheckedChanged += (_, _) => WarServerOptions.IsVisible = WarHellForgeRadio.IsChecked == true;
        var savedServer = ProfileStore.LoadSavedWarServer(paths);
        WarServerBox.Watermark = HellForge.Core.WarServer.Default;
        WarServerBox.Text = savedServer == HellForge.Core.WarServer.Default ? "" : savedServer;
        WarServerBox.TextChanged += (_, _) =>
        {
            var saved = ProfileStore.SaveWarServer(paths, WarServerBox.Text ?? "");
            WarServerWarning.Text = saved ? "" : "Not a server address yet: https://..., or http://localhost:<port> for one on this PC.";
            WarServerWarning.IsVisible = !saved;
        };
        if (Environment.GetEnvironmentVariable(HellForge.Core.WarServer.EnvironmentVariable) is { Length: > 0 } fromEnvironment)
        {
            WarServerWarning.Text = $"{HellForge.Core.WarServer.EnvironmentVariable} is set, so sessions use {fromEnvironment} instead.";
            WarServerWarning.IsVisible = true;
        }
        // the all-planets war's deals (subfactions, SEAF allies) and their seed: typed (a whole number) or rolled, saved as
        // they change
        DealSubfactionsBox.IsChecked = ProfileStore.LoadDealSubfactions(paths);
        DealSubfactionsBox.IsCheckedChanged += (_, _) => ProfileStore.SaveDealSubfactions(paths, DealSubfactionsBox.IsChecked == true);
        DealSeafBox.IsChecked = ProfileStore.LoadDealSeaf(paths);
        DealSeafBox.IsCheckedChanged += (_, _) => ProfileStore.SaveDealSeaf(paths, DealSeafBox.IsChecked == true);
        SubfactionSeedBox.Text = ProfileStore.LoadSubfactionSeed(paths).ToString(System.Globalization.CultureInfo.InvariantCulture);
        SubfactionSeedBox.TextChanged += (_, _) =>
        {
            if (uint.TryParse(SubfactionSeedBox.Text, System.Globalization.NumberStyles.None, System.Globalization.CultureInfo.InvariantCulture, out var seed))
                ProfileStore.SaveSubfactionSeed(paths, seed);
        };
        SubfactionRandomiseButton.Click += (_, _) =>
            SubfactionSeedBox.Text = ((uint)System.Security.Cryptography.RandomNumberGenerator.GetInt32(1, int.MaxValue)).ToString(System.Globalization.CultureInfo.InvariantCulture);
        EngineLogBox.IsChecked = ProfileStore.LoadEngineLog(paths);
        EngineLogBox.IsCheckedChanged += (_, _) => ProfileStore.SaveEngineLog(paths, EngineLogBox.IsChecked == true);
        CrashDumpBox.IsChecked = ProfileStore.LoadCrashDump(paths);
        CrashDumpBox.IsCheckedChanged += (_, _) => ProfileStore.SaveCrashDump(paths, CrashDumpBox.IsChecked == true);
        LaunchOptionsBox.Text = ProfileStore.LoadLaunchOptions(paths);
        ShowLaunchOptionsProblem();
        LaunchOptionsBox.TextChanged += (_, _) =>
        {
            ProfileStore.SaveLaunchOptions(paths, LaunchOptionsBox.Text ?? "");
            ShowLaunchOptionsProblem();
        };

        // Development: HELLFORGE_LAUNCHER_SHOT=<file.png> shows the play page as a session builds its mods (2 of 5), saves
        // it as a picture and closes (a look at the launcher without a session). HELLFORGE_LAUNCHER_SHOT_PAGE=<1-6> shows that
        // page instead (3: Mods); HELLFORGE_LAUNCHER_SHOT_PLANET=<index> picks that planet on the Planets page (4).
        if (Environment.GetEnvironmentVariable("HELLFORGE_LAUNCHER_SHOT") is { Length: > 0 } shot)
            Opened += async (_, _) =>
            {
                if (int.TryParse(Environment.GetEnvironmentVariable("HELLFORGE_LAUNCHER_SHOT_PAGE"), out var page) && page is >= 1 and <= 6)
                    Nav.SelectedIndex = page - 1;
                if (int.TryParse(Environment.GetEnvironmentVariable("HELLFORGE_LAUNCHER_SHOT_PLANET"), out var planet)) SelectPlanet(planet);
                RenderSteps(BuildStep, false, 0.4);
                SetStatus("Compiling mods (3 of 5)...", Phase.Busy, "Building Stratagem Compendium from its sources.");
                BootProgress.IsVisible = true;
                BootProgress.Value = 400;
                await Task.Delay(1500);
                // HELLFORGE_LAUNCHER_SHOT_SHOW=<control name> scrolls its page so that control is near the picture's top.
                if (Environment.GetEnvironmentVariable("HELLFORGE_LAUNCHER_SHOT_SHOW") is { Length: > 0 } show && this.FindControl<Control>(show) is { } shown &&
                    Avalonia.VisualTree.VisualExtensions.FindAncestorOfType<ScrollViewer>(shown) is { Content: Visual content } viewer && shown.TranslatePoint(default, content) is { } at)
                {
                    viewer.Offset = new Vector(0, Math.Max(0, at.Y - 120));
                    await Task.Delay(500);
                }
                var size = new PixelSize((int)Bounds.Width, (int)Bounds.Height);
                using var bitmap = new Avalonia.Media.Imaging.RenderTargetBitmap(size);
                bitmap.Render(this);
                bitmap.Save(shot);
                Close();
            };

        PlatformText.Text = $"{RuntimeInformation.OSDescription} · .NET {Environment.Version}";
        VersionText.Text = $"HellForge {HellForge.Core.AppVersion.Text}\nHELLDIVERS 2 build {HellForge.Core.SupportedBuild.Current.BuildId}";
        // A newer HellForge on GitHub: shown above the version, with a link to its release page (nothing is downloaded).
        // Not asked for the development pictures, so they stay the same, and not asked with the settings' switch off
        // (read when the window opens, before anything is sent).
        NewReleaseButton.Click += (_, _) => { if (update != null) OpenLink(update.Url); };
        UpdateCheckBox.IsChecked = ProfileStore.LoadUpdateCheck(paths);
        UpdateCheckBox.IsCheckedChanged += (_, _) => ProfileStore.SaveUpdateCheck(paths, UpdateCheckBox.IsChecked == true);
        ShowLanguageChoice(paths);
        if (Environment.GetEnvironmentVariable("HELLFORGE_LAUNCHER_SHOT") is not { Length: > 0 })
            Opened += async (_, _) =>
            {
                // Best effort: nothing in the check may reach the window as an error.
                try { ShowUpdate(await HellForge.Core.LauncherUpdate.CheckAsync(HellForge.Core.AppVersion.Text, ProfileStore.LoadUpdateCheck(paths), line => Append(line, Grey))); }
                catch (Exception) { }
            };
        if (SessionRunner.IsSupported)
        {
            SetStatus("Ready. Steam must be running and signed in.", Phase.Idle,
                "Press PLAY to verify the game files and launch the game.");
            // Smart App Control blocks HellForge's unsigned programs: said before the first PLAY, not only when it fails.
            if (HellForge.Core.SmartAppControl.Warning(HellForge.Core.SmartAppControl.Current) is { } appControl)
            {
                PlatformNote.Text = appControl;
                PlatformNote.IsVisible = true;
            }
        }
        else
        {
            PlatformNote.Text = SessionRunner.UnsupportedMessage;
            PlatformNote.IsVisible = true;
            SetStatus(SessionRunner.UnsupportedMessage, Phase.Idle, "Profile, console and settings still work on this system.");
        }
        RenderSteps(-1, false);
        UpdateButton();
        ShowProfile();
        InitializeSetup();
        ShowLeftoverProcesses();
        if (OperatingSystem.IsLinux() && paths.InstallRoot != null)
            InitializeLinuxPrefixBackup(new InstallLayout(paths.InstallRoot));
        poll.Start();
        PruneSessionLogs();
    }

    // Only the newest SessionLogs.Keep sessions' logs stay (crash dumps and engine logs added up to gigabytes): when the
    // launcher opens and when a session ends, never while one runs. In the background: the first time can be many GB.
    void PruneSessionLogs()
    {
        if (runner.IsRunning) return;
        var sessions = paths.RunsFolder;
        _ = Task.Run(() =>
        {
            try { return HellForge.Core.SessionLogs.Prune(sessions); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { return null; }
        }).ContinueWith(done =>
        {
            if (done.Result is { Removed: > 0 } pruned)
                Dispatcher.UIThread.Post(() => Append($"Removed the logs of {pruned.Removed} older session(s) ({pruned.Bytes / 1e6:0} MB); the newest {HellForge.Core.SessionLogs.Keep} stay.", LauncherLine));
        }, TaskScheduler.Default);
    }

    // modSync: start with a host's mods after a mod sync (the backend stopped the last session for it).
    void PlayClicked()
    {
        if (runner.IsRunning) RequestStop();
        else if (SyncBusy) SetStatus("Inventory sync is running. Play once it finishes.", Phase.Idle);
        else if (!installingRuntimes && VisualCppRuntimes.Needed().Count > 0) _ = InstallRuntimesThenStart();
        else if (!installingRuntimes) Start();
    }

    bool installingRuntimes;

    // An installation set up before setup installed the Visual C++ runtimes (0.2), or a runtime removed since: Microsoft's
    // installer runs first, with Windows' permission prompt; PLAY stays disabled and says so meanwhile.
    async Task InstallRuntimesThenStart()
    {
        installingRuntimes = true;
        UpdateButton();
        string? problem;
        try
        {
            var downloads = paths.InstallRoot != null ? new InstallLayout(paths.InstallRoot).Temp : Path.Combine(Path.GetTempPath(), "HellForge");
            problem = await VisualCppRuntimes.EnsureAsync(downloads, "press PLAY again.",
                detail => Dispatcher.UIThread.Post(() => SetStatus(detail, Phase.Busy, "The game cannot start without it.")));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { problem = VisualCppRuntimes.Problem("press PLAY again.") + " (" + error.Message + ")"; }
        finally
        {
            installingRuntimes = false;
            UpdateButton();
        }
        if (problem != null) SetStatus("A Microsoft runtime the game needs is missing.", Phase.Failed, failure: problem);
        else Start();
    }

    // When the session runner was last started: an early failure's reason is read only from logs written since.
    DateTime runnerStartedUtc;

    void Start(string? modSync = null)
    {
        if (runner.IsRunning) return;
        runDirectory = null;  // Forget the previous run so its final state does not overwrite this one.
        resultFile.Reset();
        runFinished = false;
        previousRunId = null;
        runLookupPending = false;
        crashRun = crashEnding = null;
        CrashReportPanel.IsVisible = false;
        GameRepairButton.IsVisible = false;
        NoteSessionEditor();
        if (!StartPreflight()) return;
        // A name typed into the open new-profile form is created and used rather than dropped.
        if (NewProfileForm.IsVisible && !string.IsNullOrWhiteSpace(NewProfileName.Text) && !CreateProfile()) return;
        var profile = Selected;
        ShowNewProfileForm(false);
        requests.Reset();
        seasonPassUtc = null;
        reachedShip = false;
        stopRequested = false;
        stopKilled = false;
        stopAttempt++;
        LeftoverProcessesCard.IsVisible = false;
        lines.Clear();
        modProblemsShown = false;
        steamInputShown = null;
        Append("Starting play session.", LauncherLine);
        Append($"Profile: {profile.Name} (template {profile.Template}) in {profile.Folder}", LauncherLine);
        // both on by default (Settings > Multiplayer): only a switch turned off is worth a line
        if (LocalPlayFabBox.IsChecked != true) Append("Local PlayFab is off (Settings > Multiplayer): co-op with friends needs it.", Orange);
        if (SdkShimsBox.IsChecked != true) Append("Lobby and session through Steam friends is off (Settings > Multiplayer): co-op with friends needs it.", Orange);
        AppendCoopRelaysLine();
        List<string> gameOptions;
        try { gameOptions = HellForge.Core.GameLaunchOptions.Parse(LaunchOptionsBox.Text); }
        catch (InvalidDataException error)
        {
            SetStatus("The launch options cannot be used.", Phase.Failed, failure: error.Message + " (Settings, Launch options)");
            return;
        }
        if (gameOptions.Count > 0) Append("Launch options: " + HellForge.Core.GameLaunchOptions.CommandLine(gameOptions), LauncherLine);
        foreach (var warning in HellForge.Core.GameLaunchOptions.Warnings(gameOptions)) Append(warning, Orange);
        AppendSandboxLine();
        AppendRuntimeLines();
        var appControl = HellForge.Core.SmartAppControl.Current;
        if (HellForge.Core.SmartAppControl.Warning(appControl) is { } blockWarning) Append(blockWarning, Orange);
        try
        {
            previousRunId = SessionRunner.LatestRunId(paths);
            runLookupPending = true;
            runnerStartedUtc = DateTime.UtcNow;
            runner.Start(paths, profile, new(LocalPlayFabBox.IsChecked == true, SdkShimsBox.IsChecked == true, ProfileStore.LoadWar(paths),
                EngineLogBox.IsChecked == true, CrashDumpBox.IsChecked == true, gameOptions, modSync, SandboxBox.IsChecked == true,
                SteamUdp: SteamUdpBox.IsChecked == true));
            ShowStrangersDefaultNotice();
        }
        catch (System.ComponentModel.Win32Exception error) when (HellForge.Core.SmartAppControl.IsBlock(error.NativeErrorCode))
        {
            runLookupPending = false;
            SetStatus("Windows blocked HellForge's session runner.", Phase.Failed, failure: HellForge.Core.SmartAppControl.BlockedMessage(paths.Session, appControl));
            return;
        }
        catch (Exception error) when (error is System.ComponentModel.Win32Exception or InvalidOperationException or PlatformNotSupportedException)
        {
            runLookupPending = false;
            SetStatus("Could not start the session runner.", Phase.Failed, failure: error.Message);
            return;
        }
        RenderSteps(BuildStep, false);
        SetStatus("Preparing the session...", Phase.Busy, "Building mods that ship their sources, then checking the copied game.");
        UpdateButton();
    }

    // The checks a session needs before it is built: the platform is supported, the engine's programs are present, and
    // multiplayer is not asked for without Local PlayFab. False (with the status set) when one fails.
    bool StartPreflight()
    {
        if (!SessionRunner.IsSupported)
        {
            SetStatus(SessionRunner.UnsupportedMessage, Phase.Idle);
            return false;
        }
        foreach (var (part, file) in new[] { ("Local backend", paths.Backend), ("Session runner", paths.Session) })
            if (!File.Exists(file))
            {
                SetStatus(part + " is missing.", Phase.Failed,
                    failure: paths.InstallRoot != null ? "Reinstall HellForge: " + file + " is missing." : "Sessions run in installations made with HellForge-Setup.");
                return false;
            }
        // No sync yet: the session plays with HellForge's own fallback catalogue (GameCatalog.Fallback); a sync adds the rest.
        if (paths.InstallRoot != null && playedRuntime is not { NeedsCatalogue: false } && HellForge.Core.GameCatalog.Missing(paths.InstallRoot))
            Append(HellForge.Core.GameCatalog.WithoutSync, Orange);
        // A sync's catalogue that could not be used: the same fallback, and a sync again replaces it.
        else if (paths.InstallRoot != null && playedRuntime is not { NeedsCatalogue: false } && HellForge.Core.GameCatalog.SyncUnusable(paths.InstallRoot))
            Append(HellForge.Core.GameCatalog.UnusableSync, Orange);
        // A finished sync's capture still forwards the normal game until it closes; ending it would cut the game off.
        if (SyncCaptureId != null)
        {
            SetStatus("Account Sync is finishing: it keeps the normal HELLDIVERS 2 connected until you close it.", Phase.Attention,
                "Close HELLDIVERS 2, then press PLAY again.");
            return false;
        }
        if (ShowLeftoverProcesses())
        {
            SetStatus("A game, anti-cheat or session process is still running.", Phase.Attention,
                "End it on the play page, then press PLAY again.");
            return false;
        }
        // Without Local PlayFab the game's own lobby search would list vanilla players' Steam lobbies: the session runner
        // refuses multiplayer then, and so does the launcher, with the switch to change.
        if (SdkShimsBox.IsChecked == true && LocalPlayFabBox.IsChecked != true)
        {
            SetStatus("Multiplayer needs Local PlayFab.", Phase.Failed, failure: "Turn on Experiments > Local PlayFab (or turn off the PlayFab SDK stand-ins) and press PLAY again.");
            return false;
        }
        return true;
    }

    void Refresh()
    {
        try { RefreshState(); }
        catch (Exception error) { Append("Launcher status error: " + error.Message, Red); }  // Keep the window usable.
        UpdateButton();
    }

    void RefreshState()
    {
        ShowProfile();
        RefreshSync();
        if (runDirectory == null && runLookupPending) FindRun();
        if (runDirectory != null) RefreshRun();
        var runnerExited = runner.CollectExited();
        var runnerExitCode = runner.ExitCode;
        if (runnerExited)
        {
            // The run record can be published between this tick's first lookup and the process-exit check.
            if (runDirectory == null && runLookupPending) FindRun();
            runLookupPending = false;
            PruneSessionLogs();
            OfferCrashReport(runDirectory);
        }
        // Mod sync: the backend stopped the session so that it starts again with the host's mods it downloaded.
        if (runnerExited && TryModSyncRestart()) return;
        if (runnerExited && runDirectory == null) HandleEarlyExit(runnerExitCode);
        if (runnerExited)
        {
            stopRequested = false;
            stopAttempt++;
            ShowLeftoverProcesses();
        }
    }

    // While a run folder exists: new backend requests, the latest result.json (or mod-build progress before it), the mod-sync card.
    void RefreshRun()
    {
        if (runFinished) return;
        foreach (var line in requests.ReadNewLines(Path.Combine(runDirectory!, "backend", "requests.jsonl"))) AppendRequest(line);
        if (resultFile.Read(Path.Combine(runDirectory!, "result.json"), runner.IsRunning) is { } state) ShowState(state);
        // Mods are built before the script writes its first result.json: their progress shows from the start.
        else if (!runner.IsRunning && !resultFile.Finished) { ShowRunnerEnded(); return; }
        else if (resultFile.Finished)
        {
            // The final state is already on screen; finish showing any backend requests that are still queued.
            if (requests.AtEnd) runFinished = true;
            return;
        }
        else if (!stopRequested && ShowModBuilds(out var built)) RenderSteps(BuildStep, false, built);
        if (runner.IsRunning) ShowModSync(runDirectory!);
        if (runner.IsRunning) ServeCoopRelays(runDirectory!);
        else ModSyncCard.IsVisible = false;
        FollowModStatuses();
        // Once the result has completedUtc and the runner is gone the run cannot change again. A request backlog larger
        // than one poll's chunk is still shown first.
        if (resultFile.Finished && requests.AtEnd) runFinished = true;
    }

    // Linux: co-op over Steam relays, when it is off or cannot open (the session then plays without it, and its lobby
    // browser says so and offers to turn it on).
    void AppendCoopRelaysLine()
    {
        if (!OperatingSystem.IsLinux()) return;
        if (SteamUdpBox.IsChecked != true)
            Append("Co-op over Steam relays is off (Settings > Multiplayer): other players' lobbies show but can't be joined; the lobby browser can turn it on.", Orange);
        else if (SessionRunner.SteamUdpProblem() is { } problem)
            Append(problem + " Until then this session plays without co-op.", Orange);
    }

    // Linux: the game's lobby browser asked to turn co-op over Steam relays on (the session's backend wrote the ask in its
    // folder; CoopRelaysSwitch). The launcher, outside the session's network namespace, opens it (hf-coop-relays.sh),
    // keeps the switch on (the player chose it in the game), and answers. One at a time.
    bool coopRelaysBusy;
    void ServeCoopRelays(string run)
    {
        if (!OperatingSystem.IsLinux() || coopRelaysBusy || paths.InstallRoot is not { } install) return;
        var backend = Path.Combine(run, "backend");
        if (!CoopRelaysSwitch.TakeRequest(backend)) return;
        coopRelaysBusy = true;
        Append("The game's lobby browser asked to turn co-op over Steam relays on; opening it for this session...", LauncherLine);
        ProfileStore.SaveSteamUdp(paths, true);
        SteamUdpBox.IsChecked = true;
        _ = Task.Run(() =>
        {
            var (open, message, log) = CoopRelaysSwitch.TurnOn(install, TimeSpan.FromSeconds(50));
            var answer = open ? "" : message + ". It is on from the next session: STOP, then PLAY, to join";
            try { CoopRelaysSwitch.WriteAnswer(backend, open, answer); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { log += "\nCould not answer the session: " + error.Message; }
            Dispatcher.UIThread.Post(() =>
            {
                coopRelaysBusy = false;
                foreach (var line in log.Split('\n', StringSplitOptions.RemoveEmptyEntries)) Append(line, LauncherLine);
                Append(open ? "Co-op over Steam relays is on for this session (UDP to Valve's relays only) and stays on (Settings > Multiplayer)."
                    : "Co-op over Steam relays could not open in this session: " + message + ". It is on from the next session.", open ? LauncherLine : Orange);
            });
        });
    }

    // The backend stopped the session so the launcher starts again with the host's mods it downloaded; true when it restarted.
    bool TryModSyncRestart()
    {
        if (runDirectory == null || stopRequested || paths.InstallRoot == null ||
            SessionFiles.ReadJson(Path.Combine(runDirectory, "result.json")) is not { } final || SessionFiles.Text(final, "restart") != "mod-sync")
            return false;
        Append("Restarting with the host's mods (mod sync). Once the game is on the ship, the host's invitation to their lobby waits in game.", LauncherLine);
        Start(HellForge.Core.ModSyncSession.PathIn(new HellForge.Core.InstallLayout(paths.InstallRoot)));
        return true;
    }

    // The session runner exited before a run folder appeared: cancelled before launch, or an early failure.
    void HandleEarlyExit(int? exitCode)
    {
        if (stopRequested)
        {
            RenderSteps(-1, false);
            SetStatus("Cancelled before launch.", Phase.Idle);
        }
        else
        {
            FailCurrentStep();
            ShowEarlyFailure(exitCode);
        }
        runLookupPending = false;
    }

    void FindRun()
    {
        if (SessionRunner.RunSince(paths, previousRunId) is not { } run) return;
        runDirectory = run;
        resultFile.Reset();
        runFinished = false;
        runLookupPending = false;
        if (runPathText != null) runPathText.Text = run;
    }

    // Mods the session left out (did not compile, data not built, the compiler not installed...): once, in the console,
    // so a player sees why a mod is missing in game.
    void ShowModProblems(JsonElement state)
    {
        if (modProblemsShown || !state.TryGetProperty("mods", out var mods) || mods.ValueKind != JsonValueKind.Object ||
            !mods.TryGetProperty("problems", out var problems) || problems.ValueKind != JsonValueKind.Array) return;
        modProblemsShown = true;
        foreach (var problem in problems.EnumerateArray())
            if (problem.ValueKind == JsonValueKind.String) Append("Mod left out of this session: " + problem.GetString(), Orange);
    }

    // A sandboxed game's controllers that Steam Input handles cannot reach it (SteamInputNote): in the console each time
    // the note changes, and under the status while the game runs (ShowObserving).
    void ShowSteamInput(JsonElement state)
    {
        if (SteamInputNote.Of(state) is not { } note || note == steamInputShown) return;
        steamInputShown = note;
        Append(note, Orange);
    }

    void ShowState(JsonElement state)
    {
        var stopped = !runner.IsRunning;
        SetLiveBackend(stopped ? null : SessionFiles.Text(state, "backendOrigin"));
        var status = SessionFiles.Text(state, "status");
        ShowModProblems(state);
        ShowSteamInput(state);
        if (stopped && !state.TryGetProperty("completedUtc", out _))
        {
            var canRepair = state.TryGetProperty("gameCopyProblem", out var problem) && problem.ValueKind == JsonValueKind.String;
            ShowRunnerEnded(SessionFiles.Text(state, "failure"), canRepair);
            return;
        }
        if (status != "failed") GameRepairButton.IsVisible = false;
        switch (status)
        {
            case "preparing": ShowPreparing(); break;
            case "awaiting_network_block_install":
                RenderSteps(NetworkStep, false);
                if (!stopRequested) SetStatus("Approve the Windows prompt to install the network block.", Phase.Attention,
                    "Asked once: the network block keeps the copied game off the internet. Later sessions need no prompt.");
                break;
            case "awaiting_windows_firewall_consent":
                RenderSteps(NetworkStep, false);
                if (!stopRequested) SetStatus("Approve the Windows prompt to place a network block for this session.", Phase.Attention,
                    "It keeps the copied game off the internet until the session ends.");
                break;
            case "awaiting_steam_broker":
                RenderSteps(LaunchStep, false);
                if (!stopRequested) SetStatus("Waiting for Steam...", Phase.Busy, "The sandboxed game reaches Steam through HellForge's Steam broker, which is starting.");
                break;
            case "patching":
                RenderSteps(LaunchStep, false);
                if (!stopRequested) SetStatus("Launching the game...", Phase.Busy, "Starting the copied game against the local backend.");
                break;
            case "observing": ShowObserving(state); break;
            case "observed": ShowObserved(state, stopped); break;
            case "failed": ShowFailed(state, stopped); break;
            case "cleanup_failed":
                FailCurrentStep();
                SetStatus("Cleanup failed.", Phase.Failed, "", "Cleanup failed. Check the session logs before playing again.");
                break;
        }
    }

    void ShowPreparing()
    {
        if (!stopRequested && ShowModBuilds(out var built)) { RenderSteps(BuildStep, false, built); return; }
        RenderSteps(VerifyStep, false);
        if (!stopRequested) SetStatus("Verifying game files...", Phase.Busy, "Checking the copied game against its pinned hashes.");
    }

    void ShowObserving(JsonElement state)
    {
        RenderSteps(RunStep, false);
        if (stopRequested) return;
        // No shader cache yet: the game builds it behind a black screen before it asks the backend for anything.
        if (seasonPassUtc == null && !reachedShip && ShaderCache.Building(state))
            SetStatus("Building the shader cache (first start only, this can take a few minutes)...", Phase.Running,
                "The game window stays black until it is done. Later starts are quick. Press STOP or close the game to end the session.");
        else if (!reachedShip && DateTime.UtcNow - seasonPassUtc > IntroStallAfter)
            SetStatus("The game seems stuck in the cryo pod.", Phase.Attention,
                "This can happen on the first launch of a new installation. Press STOP, then PLAY again: the next launch goes through.");
        else if (SteamInputNote.Of(state) is { } controllers)
            SetStatus("Running. Steam Input can't reach the sandboxed game.", Phase.Attention, controllers);
        else SetStatus("Running", Phase.Running, "Press STOP or close the game to end the session.");
    }

    void ShowObserved(JsonElement state, bool stopped)
    {
        RenderSteps(SessionFiles.Text(state, "gameLaunched") == "true" ? StepNames.Length : -1, false);
        // the game closed its window and kept running: the session runner ended it (QuitWatch) and finished as after STOP
        var stuck = state.TryGetProperty("stuckQuitting", out _)
            ? "The game closed its window but did not exit, so HellForge ended it and finished the session as usual. " : "";
        if (!stopped) SetStatus("Ending the session...", Phase.Busy);
        else if (ShowCrashEnding()) return;
        else if (stopKilled) SetStatus("The session did not stop; HellForge ended it.", Phase.Ended,
            stuck + Cleanup(state) + "Its own cleanup may not have finished. Check the session logs before playing again.");
        else SetStatus("Session ended.", Phase.Ended, stuck + Cleanup(state) + "Press PLAY to start another session.");
    }

    void ShowFailed(JsonElement state, bool stopped)
    {
        FailCurrentStep();
        var failure = SessionFiles.Text(state, "failure");
        var canRepair = stopped && state.TryGetProperty("gameCopyProblem", out var problem) &&
            problem.ValueKind == JsonValueKind.String && !string.IsNullOrWhiteSpace(problem.GetString());
        GameRepairButton.IsVisible = canRepair;
        if (stopped && stopKilled)
            SetStatus("The session did not stop; HellForge ended it.", Phase.Ended,
                "Its own cleanup may not have finished. Check the session logs before playing again.",
                failure.Length > 0 ? failure : null);
        else
            SetStatus(stopped ? "Session failed." : "Session failed. Cleaning up...", Phase.Failed,
                !stopped ? "" : canRepair ? "The bad file is named here. Check and repair verifies and replaces it." : "Open the session logs for details.",
                failure.Length > 0 ? failure : "unknown");
    }

    // The runner is gone, so its last result cannot change. A run without completedUtc means its cleanup did not
    // finish; never leave the page saying it is preparing or launching.
    void ShowRunnerEnded(string? failure = null, bool canRepair = false)
    {
        runFinished = true;
        ModSyncCard.IsVisible = false;
        GameRepairButton.IsVisible = canRepair;
        if (stopKilled)
        {
            SetStatus("The session did not stop; HellForge ended it.", Phase.Ended,
                canRepair ? "The bad file is named here. Check and repair verifies and replaces it." :
                    "Its own cleanup may not have finished. Check the session logs before playing again.",
                failure is { Length: > 0 } ? failure : null);
            return;
        }
        SetStatus("The session ended without finishing cleanup.", Phase.Ended,
            canRepair ? "The bad file is named here. Check and repair verifies and replaces it." :
                "The session runner exited before writing completedUtc. Check the session logs before playing again.",
            failure is { Length: > 0 } ? failure : null);
    }

    // The network block an installation keeps (WFP, the Linux namespace, persistent rules) stays; only a session that placed
    // rules of its own for itself (older runners: firewallCleanup) reports taking them down.
    static string Cleanup(JsonElement state) => !state.TryGetProperty("firewallCleanup", out _) ? ""
        : "The session's network block removed: " + (state.TryGetProperty("firewallCleanup", out var cleanup) && SessionFiles.Text(cleanup, "rulesRemoved") == "true" ? "yes" : "unconfirmed") + ". ";

    LocalProfile Selected => ProfileCombo.SelectedItem as LocalProfile ?? profiles[0];

    // Reloads the profile list and selects `name` (else the first profile).
    void LoadProfiles(string name)
    {
        loadingProfiles = true;
        profiles = ProfileStore.List(paths);
        ProfileCombo.ItemsSource = profiles;
        ProfileCombo.SelectedItem = profiles.FirstOrDefault(p => p.Name == name) ?? profiles[0];
        loadingProfiles = false;
        ShowSelectedProfile();
    }

    void OnProfileSelected()
    {
        if (loadingProfiles || ProfileCombo.SelectedItem is not LocalProfile profile) return;
        ProfileStore.SaveSelected(paths, profile.Name);
        ShowSelectedProfile(); RefreshMods(); // each profile has its own list
    }

    void ShowSelectedProfile()
    {
        var profile = Selected;
        ProfileTitle.Text = profile.Name;
        ProfilePathText.Text = profile.ProfileFile;
        if (profilePathText != null) profilePathText.Text = profile.Folder;
        TemplateText.Text = profile.Template;
        TemplateBadge.IsVisible = profile.IsDev;
        TemplateCaption.Text = "Applied when the profile is first created";
        ImportSettingsStatus.Text = "";
        ShowProfile();
        UpdateSettingsImport();
        UpdateSyncStatus();
    }

    void ShowTemplateDescription()
    {
        var template = TemplateCombo.SelectedItem as ProfileTemplate;
        TemplateDescription.Text = template?.Summary ?? "No templates found in " + paths.TemplatesFile + ".";
        CreateProfileButton.IsEnabled = template != null && !runner.IsRunning;
    }

    void ShowNewProfileForm(bool show)
    {
        if (show && runner.IsRunning) return;
        NewProfileForm.IsVisible = show;
        StepsCard.IsVisible = !show;
        NewProfileError.IsVisible = false;
        if (!show) return;
        NewProfileName.Text = "";
        NewProfileName.Focus();
    }

    // Returns false (showing why) when no profile was created.
    bool CreateProfile()
    {
        if (runner.IsRunning) return false;
        var name = (NewProfileName.Text ?? "").Trim();
        var error = TemplateCombo.SelectedItem is ProfileTemplate template ? ProfileStore.Create(paths, name, template.Name) : "Pick a template.";
        if (error != null)
        {
            NewProfileError.Text = error;
            NewProfileError.IsVisible = true;
            return false;
        }
        Append($"Created profile {name} (template {((ProfileTemplate)TemplateCombo.SelectedItem!).Name}). The backend fills it on the first session.", LauncherLine);
        LoadProfiles(name);
        ProfileStore.SaveSelected(paths, name);
        ShowNewProfileForm(false); RefreshMods(); // the new profile starts with every mod on
        return true;
    }

    void ShowProfile()
    {
        var profile = Selected;
        if (SessionFiles.ReadJson(profile.ProfileFile) is not { ValueKind: JsonValueKind.Object } data ||
            !data.TryGetProperty("progression", out var progression) || progression.ValueKind != JsonValueKind.Object)
        {
            ProfileNote.Text = $"Not used yet. The backend creates it from the \"{profile.Template}\" template on the first session.";
            XpText.Text = ShipText.Text = InventoryText.Text = OnboardingStateText.Text = OnboardingFlagsText.Text = "-";
            OnboardingFlagsHex.Text = "";
            ShowWeaponLevels(null);
            return;
        }
        ShowWeaponLevels(data);
        ProfileNote.Text = "Stored on this computer and served by the local backend.";
        InventoryText.Text = data.TryGetProperty("inventory", out var inventory) && inventory.ValueKind == JsonValueKind.Object &&
            inventory.TryGetProperty("items", out var items) && items.ValueKind == JsonValueKind.Array
            ? items.GetArrayLength().ToString("N0", CultureInfo.CurrentCulture) : "0";
        XpText.Text = Number(progression, "experience", out var xp) ? xp.ToString("N0", CultureInfo.CurrentCulture) : "-";
        ShipText.Text = progression.TryGetProperty("shipName", out var name) && name.ValueKind == JsonValueKind.Array &&
            name.GetArrayLength() >= 2 && name[0].ValueKind == JsonValueKind.Number && name[1].ValueKind == JsonValueKind.Number
            ? $"#{name[0].GetRawText()} + #{name[1].GetRawText()}" : "Not named yet";
        OnboardingStateText.Text = Number(progression, "onboardingState", out var onboarding) ? onboarding.ToString(CultureInfo.InvariantCulture) : "-";
        var hasFlags = Number(progression, "onboardingFlags", out var flags);
        OnboardingFlagsText.Text = hasFlags ? flags.ToString(CultureInfo.InvariantCulture) : "-";
        OnboardingFlagsHex.Text = hasFlags ? $"0x{flags:X}" : "";
    }

    static bool Number(JsonElement parent, string name, out long value)
    {
        value = 0;
        return parent.TryGetProperty(name, out var element) && element.ValueKind == JsonValueKind.Number && element.TryGetInt64(out value);
    }

    void AppendRequest(string line)
    {
        try
        {
            using var record = JsonDocument.Parse(line);
            var r = record.RootElement;
            var time = DateTimeOffset.TryParse(SessionFiles.Text(r, "timeUtc"), CultureInfo.InvariantCulture, DateTimeStyles.None, out var at)
                ? at.ToLocalTime().ToString("HH:mm:ss", CultureInfo.InvariantCulture) : "--:--:--";
            var status = int.TryParse(SessionFiles.Text(r, "status"), out var code) ? code : 0;
            var path = SessionFiles.Text(r, "path");
            if (path == "/SeasonPass") seasonPassUtc ??= DateTime.UtcNow;
            else if (path.StartsWith("/Pes/", StringComparison.Ordinal)) reachedShip = true;
            Append($"{time}  {status,3}  {SessionFiles.Text(r, "method"),-6} {path}   {SessionFiles.Text(r, "outcome")}",
                status switch { >= 200 and < 300 => Green, 501 => Red, >= 400 => Orange, _ => Light });
        }
        catch (JsonException) { Append(line, Grey); }  // A complete but malformed line: show it as is.
    }

    void Append(string text, IBrush brush)
    {
        lines.Add(new LogLine(Privacy.Scrub(text), brush));
        while (lines.Count > MaxLogLines) lines.RemoveAt(0);
        QueueScroll();
    }

    void QueueScroll()
    {
        if (scrollQueued) return;
        scrollQueued = true;
        Dispatcher.UIThread.Post(() =>
        {
            scrollQueued = false;
            if (AutoScroll.IsChecked == true && lines.Count > 0 && ConsolePage.IsVisible) ConsoleList.ScrollIntoView(lines.Count - 1);
        }, DispatcherPriority.Background);
    }

    // Source mods being compiled before the game starts (HellForge.Cli mods-stage --progress, ModBuilds): the status, a
    // bar and *progress (null while the compiler is fetched). False when no build is under way.
    bool ShowModBuilds(out double? progress)
    {
        progress = null;
        if (runDirectory == null || SessionFiles.ReadJson(Path.Combine(runDirectory, "mod-builds.json")) is not { } builds) return false;
        var stage = SessionFiles.Text(builds, "stage");
        if (stage is not ("compiling" or "tools")) return false;
        int Count(string name) => builds.TryGetProperty(name, out var v) && v.TryGetInt32(out var n) ? n : 0;
        int done = Count("done"), total = Math.Max(1, Count("total"));
        var mod = SessionFiles.Text(builds, "mod");
        SetStatus(stage == "tools" ? "Fetching the mod compiler..." : $"Compiling mods ({done + 1} of {total})...", Phase.Busy,
            stage == "tools" ? "Once per installation: HellForge's pinned Zig, to build mods that ship their sources."
                : $"Building {mod} from its sources.");
        BootProgress.IsVisible = true;
        BootProgress.IsIndeterminate = stage == "tools";
        BootProgress.Value = 1000.0 * done / total;
        if (stage != "tools") progress = (double)done / total;
        return true;
    }

    void SetStatus(string text, Phase phase, string hint = "", string? failure = null)
    {
        if (BootProgress.IsVisible && !text.StartsWith("Compiling mods", StringComparison.Ordinal) && !text.StartsWith("Fetching the mod compiler", StringComparison.Ordinal))
            BootProgress.IsVisible = false;
        // Shown text is screenshotted for help: it does not name the PC (Privacy).
        StatusText.Text = Privacy.Scrub(text);
        HintText.Text = Privacy.Scrub(hint);
        HintText.IsVisible = hint.Length > 0;
        FailureText.Text = failure != null ? Privacy.Scrub(failure) : null;
        FailureText.IsVisible = failure != null;
        var (brush, label, pulse) = phase switch
        {
            Phase.Busy => (Gold, "Working", true),
            Phase.Attention => (Orange, "Action needed", true),
            Phase.Running => (Green, "Running", true),
            Phase.Ended => (Light, "Ended", false),
            Phase.Failed => (Red, "Failed", false),
            _ => (Grey, "Idle", false)
        };
        var color = ((ISolidColorBrush)brush).Color;
        foreach (var dot in new[] { StatusDot, SidebarDot })
        {
            dot.Background = brush;
            dot.Classes.Set("pulse", pulse);
            dot.BoxShadow = phase == Phase.Idle ? default
                : new BoxShadows(new BoxShadow { Blur = 12, Spread = 1, Color = Color.FromArgb(140, color.R, color.G, color.B) });
        }
        SidebarState.Text = label;
        SidebarState.Foreground = phase == Phase.Idle ? Text : brush;
    }

    void UpdateButton()
    {
        var running = runner.IsRunning;
        PlayLabel.Text = installingRuntimes ? "INSTALLING" : !running ? "PLAY" : stopRequested ? "STOPPING" : "STOP";
        PlayButton.Classes.Set("stop", running);
        PlayButton.IsEnabled = SessionRunner.IsSupported && !installingRuntimes && !(running && stopRequested) && !(bundledSyncing && !running);
        // The session keeps the profile it started with.
        ProfileCombo.IsEnabled = NewProfileButton.IsEnabled = !running;
        CreateProfileButton.IsEnabled = !running && TemplateCombo.SelectedItem != null;
        if (running && NewProfileForm.IsVisible) ShowNewProfileForm(false);
        if (!running) SetLiveBackend(null);
        SetModsLocked(running);
        SetWeaponLevelsLocked(running);
        UpdateSettingsImport();
        UpdateLanguages();
    }

    void BuildSteps()
    {
        StepsGrid.ColumnDefinitions = new ColumnDefinitions(string.Join(",", Enumerable.Repeat("Auto", StepNames.Length)
            .Select((c, i) => i == 0 ? c : "*," + c)));
        for (var i = 0; i < StepNames.Length; i++)
        {
            var number = new TextBlock
            {
                Text = (i + 1).ToString(CultureInfo.InvariantCulture), FontWeight = FontWeight.Bold,
                HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center
            };
            var glyph = new Shape
            {
                StrokeThickness = 2.6, StrokeLineCap = PenLineCap.Round, StrokeJoin = PenLineJoin.Round,
                HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center
            };
            var circle = new Border
            {
                Width = 40, Height = 40, CornerRadius = new CornerRadius(20), BorderThickness = new Thickness(2),
                HorizontalAlignment = HorizontalAlignment.Center, Child = new Panel { Children = { number, glyph } }
            };
            var label = new TextBlock { Text = StepNames[i], FontSize = 13, FontWeight = FontWeight.SemiBold, HorizontalAlignment = HorizontalAlignment.Center };
            var cell = new StackPanel { Spacing = 10, Children = { circle, label } };
            Grid.SetColumn(cell, i * 2);
            StepsGrid.Children.Add(cell);
            steps.Add((circle, number, glyph, label));
            if (i == StepNames.Length - 1) continue;
            var connector = new ProgressBar
            {
                Classes = { "track" }, Minimum = 0, Maximum = 1000, VerticalAlignment = VerticalAlignment.Top, Margin = new Thickness(12, 18, 12, 0)
            };
            Grid.SetColumn(connector, i * 2 + 1);
            StepsGrid.Children.Add(connector);
            connectors.Add(connector);
        }
    }

    // Steps before `current` are complete, `current` is active (or failed), later steps are pending.
    // current == StepNames.Length marks every step complete; -1 marks every step pending. The active step's track (to
    // the next step) fills with its progress (0 .. 1), or moves while its progress cannot be told.
    void RenderSteps(int current, bool failed, double? progress = null)
    {
        UpdateTracks(current, failed, progress);
        if (shownStep == (current, failed)) return;
        shownStep = (current, failed);
        for (var i = 0; i < steps.Count; i++)
        {
            var (circle, number, glyph, label) = steps[i];
            var done = i < current;
            var active = i == current;
            circle.Background = StepFill(done, active, failed);
            circle.BorderBrush = StepBorder(done, active, failed);
            number.IsVisible = !done && !(active && failed);
            number.Foreground = active ? Accent : Grey;
            glyph.IsVisible = done || (active && failed);
            glyph.Data = Geometry.Parse(done ? "M 0,6 L 5,11 L 14,1" : "M 0,0 L 11,11 M 11,0 L 0,11");
            glyph.Stroke = done ? White : Text;
            label.Foreground = LabelColor(done, active, failed);
        }
    }

    // A step circle's fill and border, and its label colour: done (accent), active (gold fill, or red when failed), pending.
    static IBrush StepFill(bool done, bool active, bool failed) => done ? Accent : active && failed ? Red : active ? ActiveFill : Brushes.Transparent;
    static IBrush StepBorder(bool done, bool active, bool failed) => done ? Accent : active && failed ? Red : active ? Accent : Pending;
    static IBrush LabelColor(bool done, bool active, bool failed) => active && failed ? Red : done || active ? Text : Grey;

    void UpdateTracks(int current, bool failed, double? progress)
    {
        if (shownStep.Index == current && shownStep.Failed == failed && stepProgress == progress) return;
        stepProgress = progress;
        for (var i = 0; i < connectors.Count; i++)
        {
            var track = connectors[i];
            var active = i == current && !failed;
            track.IsIndeterminate = active && progress == null;
            track.Value = i < current ? 1000 : active && progress != null ? 1000 * Math.Clamp(progress.Value, 0, 1) : 0;
            track.Classes.Set("busy", active);
            if (i == current && failed) track.Foreground = Red; else track.ClearValue(ForegroundProperty);
        }
    }

    void FailCurrentStep() => RenderSteps(Math.Clamp(shownStep.Index, 0, StepNames.Length - 1), true);

    void BuildPaths()
    {
        var rows = new (string Label, string Value)[]
        {
            (paths.InstallRoot != null ? "Installation" : "Project", paths.Root), ("Session runner", paths.Session), ("Data folder", paths.HostRoot),
            ("Profiles", paths.ProfilesRoot), ("Templates", paths.TemplatesFile), ("Selected profile", ""),
            ("Current run", "No session started yet")
        };
        for (var i = 0; i < rows.Length; i++)
        {
            PathsGrid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
            var label = new TextBlock { Text = rows[i].Label, Foreground = Grey, Margin = new Thickness(0, 4) };
            var value = Translation.Kept(new SelectableTextBlock { Text = rows[i].Value, TextWrapping = TextWrapping.Wrap, Margin = new Thickness(0, 4), FontSize = 13 });
            Grid.SetRow(label, i);
            Grid.SetRow(value, i);
            Grid.SetColumn(value, 1);
            PathsGrid.Children.Add(label);
            PathsGrid.Children.Add(value);
            if (rows[i].Label == "Selected profile") profilePathText = value;
            runPathText = value;  // The last row is updated when a run starts.
        }
    }

    void ShowPage(int index)
    {
        Control[] pages = [PlayPage, ProfilePage, ModsPage, PlanetsPage, ConsolePage, SettingsPage];
        for (var i = 0; i < pages.Length; i++) pages[i].IsVisible = i == index;
        SetupPage.IsVisible = false;
        if (index == 0) UpdateSyncStatus();  // Steam may have signed in to another account since
        if (index == 2) RefreshMods(onlyIfChanged: true); // shows the page as drawn, then what changed

        if (index == 3) ShowPlanets(); // the file and the war as they are now
        if (index == 4) QueueScroll();
        if (index == 5) UpdateLanguages();  // Steam may have downloaded a pack since
    }

    // The HellForge Discord server: support, news and mods (the sidebar's Discord button).
    const string DiscordInvite = "https://discord.gg/3Yye92xCzh";

    HellForge.Core.LauncherUpdate.Release? update;

    // The update notice: "HellForge 0.5.0-beta is out", which opens that release's page.
    void ShowUpdate(HellForge.Core.LauncherUpdate.Release? release)
    {
        if (release == null) return;
        update = release;
        var version = HellForge.Core.LauncherUpdate.Number.Parse(release.Tag)?.ToString() ?? release.Tag;
        NewReleaseTitle.Text = $"HellForge {version} is out";
        ToolTip.SetTip(NewReleaseButton, "You have " + HellForge.Core.AppVersion.Text + ". Opens " + release.Url);
        NewReleaseButton.IsVisible = true;
        Append($"HellForge {version} is out: {release.Url}", Gold);
    }

    // A web page in the player's browser.
    async void OpenLink(string url)
    {
        try { if (!await this.Launcher.LaunchUriAsync(new Uri(url))) Append("Could not open " + url, Red); }
        catch (Exception error) when (error is InvalidOperationException or System.ComponentModel.Win32Exception) { Append("Could not open " + url + ": " + error.Message, Red); }
    }

    async void OpenFolder(string path)
    {
        try
        {
            Directory.CreateDirectory(path);
            if (!await this.Launcher.LaunchDirectoryInfoAsync(new DirectoryInfo(path))) Append("Could not open " + path, Red);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { Append("Could not open " + path + ": " + error.Message, Red); }
    }

    protected override void OnClosing(WindowClosingEventArgs e)
    {
        if (!closeConfirmed && NativeLinux && (syncClosing || syncProxy != null || syncWorkingFolder != null))
        {
            e.Cancel = true;
            if (!syncClosing) _ = StopSyncForCloseAsync();
        }
        else if (!closeConfirmed && runner.IsRunning)
        {
            e.Cancel = true;
            _ = ConfirmCloseAsync();
        }
        else poll.Stop();
        base.OnClosing(e);
    }

    async Task ConfirmCloseAsync()
    {
        if (ConfirmOverlay.IsVisible) return;
        ConfirmTitle.Text = "Session running";
        ConfirmText.Text = "A play session is running. Stop it and close the game?";
        (ConfirmCancel.Content, ConfirmStop.Content) = ("Keep playing", "Stop and close"); // the crash report's question uses them too
        ConfirmButtons.IsVisible = true;
        ConfirmOverlay.IsVisible = true;
        confirm = new TaskCompletionSource<bool>();
        if (!await confirm.Task)
        {
            ConfirmOverlay.IsVisible = false;
            return;
        }
        ConfirmTitle.Text = "Stopping session";
        ConfirmText.Text = "Closing the game and the local backend...";
        ConfirmButtons.IsVisible = false;
        RequestStop();
        // Give the script time to stop the game and restore its logs; the game's job ends with the script anyway.
        await runner.WaitForExitAsync(TimeSpan.FromSeconds(60));
        if (OperatingSystem.IsLinux() && runner.IsRunning)
        {
            try
            {
                runner.Kill();
                ConfirmTitle.Text = "Session stopped";
                ConfirmText.Text = "The session did not stop in time, so it was ended before closing.";
            }
            catch (Exception error)
            {
                // The process may have gone between the check and the kill, or this user may not be allowed to kill it.
                ConfirmTitle.Text = "Session did not stop";
                ConfirmText.Text = "The session did not stop in time and could not be ended: " + error.Message + " Closing anyway.";
            }
            // Leave the outcome on screen for a moment before the window closes.
            await Task.Delay(TimeSpan.FromSeconds(1));
        }
        closeConfirmed = true;
        Close();
    }

    // What is wrong with the typed launch options, under their box (nothing when they can be used), and what they do that a
    // player would not expect (GameLaunchOptions.Warnings).
    void ShowLaunchOptionsProblem()
    {
        string? problem = null, warning = null;
        try { warning = string.Join(" ", HellForge.Core.GameLaunchOptions.Warnings(HellForge.Core.GameLaunchOptions.Parse(LaunchOptionsBox.Text))); }
        catch (InvalidDataException error) { problem = error.Message; }
        LaunchOptionsProblem.Text = problem;
        LaunchOptionsProblem.IsVisible = problem != null;
        LaunchOptionsWarning.Text = warning;
        LaunchOptionsWarning.IsVisible = !string.IsNullOrEmpty(warning);
    }

    static IBrush Solid(string color) => new ImmutableSolidColorBrush(Color.Parse(color));
}
