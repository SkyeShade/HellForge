using System.Globalization;
using System.IO.Pipes;
using System.Text;

namespace HellForge.Core;

// When a stats field's change takes effect in a running game: now, respawn or mission (mappings/components.json), and
// whether that is confirmed. Null for fields live editing does not reach (attachment deltas: from the next session).
public sealed record LiveApplies(string When, bool Verified)
{
    public static LiveApplies? Of(StatsField field) =>
        field.Kind == "EntityDelta" ? null :
        SdkMappings.Current.FieldAt(field.Kind == "component" ? field.Component : field.Kind, field.Offset, field.Storage) is { } mapped
            ? new LiveApplies(mapped.Applies, mapped.AppliesVerified) : null;

    public string Text => When switch
    {
        "now" => "applies now",
        "respawn" => "applies on respawn",
        "mission" => "applies next mission",
        _ => When
    } + (Verified ? "" : " (expected)");
}

// Mod sync's state for the in-game editor (LiveEditServer.SyncStateAsync): the offer's version, its state word, the host,
// the download's bytes and how many are done, the offer's mods, and the message. Live: answering "restart" changes the
// running game's mods instead of restarting it (HF_SYNC_LIVE, SDK 16).
public readonly record struct SyncStateLine(int Version, string State, string Host, long Bytes, long Done, int Mods, bool Live, string Message);

public sealed record LiveResult(bool Ok, string Detail, uint? Bits = null)
{
    public static readonly LiveResult NotConnected = new(false, "the game is not connected");
}

// One lobby of the in-game lobby browser's list (LiveEditServer.BrowseLobbyAsync): words as native/mod-loader/live_browse.c
// reads them. Verdict: ready, download, trust, unjoinable, blocked, full, locked or unknown; Flags: friend, mission, joinable.
// Players: the names, comma separated; ModList: the host's shared mods a join would change ("Name version: action"),
// semicolon separated; Fix: the setting that would let it in (strangers, editedstats, relays), or "".
public sealed record LiveLobby(string Verdict, IReadOnlyList<string> Flags, int Members, int MaxMembers, long? Difficulty, long? Planet, int Mods,
    long DownloadBytes, string LobbyId, string Host, string Reason, string Players = "", string ModList = "", string Fix = "");

// The launcher's end of live editing (native/mod-loader/live.c): a named pipe, \\.\pipe\hellforge-live-<run id>, that
// the session's mod loader connects to; current user only, one game at a time. Each request names a stats field as
// the stats schema does and the loader applies it with set_live, as an edit of the Local Stats mod. Solo sessions only:
// the caller decides (a friend's game would not have the change).
public sealed class LiveEditServer : IAsyncDisposable
{
    // Protocol 2 adds the mod channel's lines (native/mod-loader/channel.c); a protocol 1 game gets the older ones only.
    public const int Protocol = 2;
    const int OldestProtocol = 1;
    readonly string name, build;
    readonly CancellationTokenSource stop = new();
    readonly SemaphoreSlim sending = new(1, 1);
    readonly Dictionary<int, TaskCompletionSource<string>> pending = [];
    NamedPipeServerStream? pipe;
    StreamWriter? writer;
    Task? serving;
    int sequence;

    public static string PipeName(string runId) => "hellforge-live-" + runId;

    // The game's hello: its build, the stats schema it was planned with, and its live protocol; empty until a game
    // connects, and 0 while none does.
    public string GameBuild { get; private set; } = "";
    public string GameSchema { get; private set; } = "";
    public int GameProtocol { get; private set; }
    public bool Connected { get; private set; }
    // The connected game runs another build or schema than this HellForge: requests are not sent.
    public bool Mismatched => Connected && (GameBuild != build || GameSchema != "-" && GameSchema != StatsSchema.Fingerprint);
    public event Action? StateChanged;
    // A line the game sent on its own (not a reply), split at its tabs: mod sync's "syncanswer", "packages" (this
    // game's own packages, for friends: AssetShare), and the mod channel's "send" and "share" (ModChannel)
    // (native/mod-loader/live.c).
    public event Action<string[]>? Received;

    // build: the game build the session must run (the schema's; a test harness passes its own).
    public LiveEditServer(string runId, string? build = null)
    {
        this.build = build ?? StatsSchema.Current.Build;
        if (runId.Length is 0 or > 80 || runId.Any(c => !(char.IsAsciiLetterOrDigit(c) || c is '-' or '_')))
            throw new ArgumentException("The run id must be 1-80 letters, digits, '-' or '_'.");
        name = PipeName(runId);
    }

    public void Start() => serving ??= Task.Run(ServeAsync);

    async Task ServeAsync()
    {
        while (!stop.IsCancellationRequested)
        {
            var server = PipeServer.Create(name, 1);
            try
            {
                await server.WaitForConnectionAsync(stop.Token);
                pipe = server;
                writer = new StreamWriter(server, new UTF8Encoding(false)) { NewLine = "\n", AutoFlush = true };
                using var reader = new StreamReader(server, new UTF8Encoding(false));
                while (await reader.ReadLineAsync(stop.Token) is { } line) Receive(line);
            }
            catch (Exception error) when (error is IOException or OperationCanceledException or ObjectDisposedException) { }
            finally
            {
                Connected = false;
                GameProtocol = 0;
                writer = null;
                pipe = null;
                lock (pending) { foreach (var waiter in pending.Values) waiter.TrySetResult("-\trefused\tthe game disconnected"); pending.Clear(); }
                await server.DisposeAsync();
                if (!stop.IsCancellationRequested) StateChanged?.Invoke();
            }
        }
    }

    // A line from the game: its hello, a reply to a request, or a line of its own (Received).
    void Receive(string line)
    {
        var parts = line.Split('\t');
        if (parts[0] == "hello" && parts.Length == 4 &&
            int.TryParse(parts[1], NumberStyles.None, CultureInfo.InvariantCulture, out var protocol) && protocol is >= OldestProtocol and <= Protocol)
        {
            (GameBuild, GameSchema, GameProtocol, Connected) = (parts[2], parts[3], protocol, true);
            StateChanged?.Invoke();
        }
        else if (int.TryParse(parts[0], CultureInfo.InvariantCulture, out var seq))
        {
            lock (pending) if (pending.Remove(seq, out var waiter)) waiter.TrySetResult(line);
        }
        else if (parts[0].Length > 0 && parts[0].All(char.IsAsciiLetterLower)) Received?.Invoke(parts);
    }

    // A stats field as a request names it: kind, component, resource, record, offset, storage.
    static string Identity(StatsField field) => string.Join('\t', field.Kind, field.Component.Length == 0 ? "-" : field.Component,
        Convert.ToUInt64(field.Resource[2..], 16).ToString("x16", CultureInfo.InvariantCulture),
        field.Record.ToString(CultureInfo.InvariantCulture), field.Offset.ToString(CultureInfo.InvariantCulture), field.Storage);

    public Task<LiveResult> SetAsync(StatsField field, uint bits, bool shared) =>
        SendAsync("set", Identity(field) + "\t" + bits.ToString("x8", CultureInfo.InvariantCulture) + "\t" + (shared ? "1" : "0"));
    // Undoes the editor's live edit of the field: its value from before it.
    public Task<LiveResult> ResetAsync(StatsField field) => SendAsync("reset", Identity(field));
    // The field at its base: without the Local Stats mod's edits, live or from the session start (a co-op joiner's own
    // values give way to the host's).
    public Task<LiveResult> BaseAsync(StatsField field) => SendAsync("base", Identity(field));
    // The session as the in-game editor shows it (HfApi session, stats_source): "solo", "host" or "joiner", whose stats
    // the game plays with ("own", or "host": joined to a host who shares its stats; the editor is read-only), and the
    // host's name.
    public Task<LiveResult> SessionAsync(string role, string host, string stats = "own") =>
        SendAsync("session", role + "\tstats=" + (stats == "host" ? "host" : "own") + "\t" + string.Concat(host.Where(c => !char.IsControl(c)).Take(60)));
    // The lobby's packages for friends' changes (native/mod-loader/packages.c): the game asks for each as it does for its
    // own edits'. Ids as the loader's "packages" line gives them; at most 256.
    public Task<LiveResult> PreloadAsync(IEnumerable<ulong> packages)
    {
        var ids = packages.Take(256).Select(id => id.ToString("x16", CultureInfo.InvariantCulture)).ToList();
        return SendAsync("preload", ids.Count == 0 ? "-" : string.Join(',', ids));
    }

    // Each player's projectile swaps, which the game's copies of their shots fire (native/mod-loader/shots.c):
    // "<peer hex>:<weapon resource hex>=<type>" comma separated, "-" none.
    public Task<LiveResult> ShotsAsync(string rules) => SendAsync("shots", rules);

    // Each player's changes of projectile and damage rows, which the game's copies of their shots fly and hit with
    // (native/mod-loader/rounds.c): "<peer hex>=<entry>;<entry>..." comma separated, "-" none (AssetShare.Rounds).
    public Task<LiveResult> RoundsAsync(string list) => SendAsync("rounds", list);
    public Task<LiveResult> DeploysAsync(string list) => SendAsync("deploys", list);

    // The mod channel (SDK 16, native/mod-loader/channel.c): a message from the same mod on another machine, one row of
    // the host's shared table (no value: removed), and the lobby changing (every row goes, then its snapshot follows).
    public Task<LiveResult> MessageAsync(string modId, ulong from, byte[] data) =>
        SendAsync("message", Field(modId) + "\t" + from.ToString("x16", CultureInfo.InvariantCulture) + "\t" + Convert.ToHexString(data).ToLowerInvariant());
    public Task<LiveResult> ShareAsync(string modId, ulong key, byte[]? value) =>
        SendAsync("share", Field(modId) + "\t" + key.ToString("x16", CultureInfo.InvariantCulture) + "\t" +
            (value is { Length: > 0 } ? Convert.ToHexString(value).ToLowerInvariant() : "-"));
    public Task<LiveResult> ShareResetAsync() => SendAsync("sharereset", "");

    // What this player's own backend paid for a mission they joined (native/mod-loader/mission_payout.c): their results screen
    // shows it in place of the host's. effect: the difficulty multiplier's, 0 for none; the weapons' levels and progress after it.
    public Task<LiveResult> PayoutAsync(string mission, long experience, long requisition, long medals, uint effect, decimal factor, IReadOnlyList<(uint Package, int Level, long Progress)> weapons) =>
        SendAsync("payout", string.Join('\t', mission, Invariant(experience), Invariant(requisition), Invariant(medals), Invariant(effect), factor.ToString("0.####", CultureInfo.InvariantCulture),
            weapons.Count == 0 ? "-" : string.Join(',', weapons.Take(15).Select(w => string.Create(CultureInfo.InvariantCulture, $"{w.Package}:{w.Level}:{w.Progress}")))));

    // A "packages" or "preload" list: package ids, 16 hex digits each, comma separated, "-" none. Null when malformed.
    public static SortedSet<ulong>? Packages(string list, int max)
    {
        var ids = new SortedSet<ulong>();
        if (list is "-" or "") return ids;
        foreach (var part in list.Split(','))
        {
            if (part.Length != 16 || !part.All(char.IsAsciiHexDigit) || ids.Count == max) return null;
            ids.Add(ulong.Parse(part, NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture));
        }
        return ids;
    }
    // A message for the player, which the in-game editor shows over the game (HfApi notice): why a friend's lobby refused
    // this game's join, say. kind "error" or "info"; a title and up to 8 lines. A loader from before notices refuses it.
    public Task<LiveResult> NoticeAsync(string kind, string title, IEnumerable<string> lines) =>
        SendAsync("notice", string.Join('\t', new[] { kind, title }.Concat(lines.Take(8)).Select(t => string.Concat(t.Where(c => !char.IsControl(c)).Take(200)))));
    // The field's value in the running game now.
    public Task<LiveResult> GetAsync(StatsField field) => SendAsync("get", Identity(field));

    // Mod sync (HfApi sync_state / sync_mod): an offer's mods, index 0 up, then its state, which publishes them in the
    // game. A progress update is the state alone, with the same version. Words, not numbers, for actions, classes and states.
    // The mod's url: where players get it (ModCatalog.WebAddress, at most 200 characters), or "-"; then "stranger" when the
    // host is not a Steam friend (HF_SYNC_FLAG_STRANGER, and HF_SYNC_FLAG_SANDBOX_ONLY: a stranger's is offered only to a
    // sandboxed game), else "sandboxonly" when the game is sandboxed (HF_SYNC_FLAG_SANDBOX_ONLY: a trust answered there
    // counts only in sandboxed sessions). A loader from before "sandboxonly" refuses that line.
    public Task<LiveResult> SyncModAsync(int version, int index, SyncItem item, bool stranger = false, bool sandboxOnly = false) =>
        SendAsync("syncmod", string.Join('\t', Invariant(version), Invariant(index), ModSyncPlan.ActionName(item.Action), ModSets.ClassName(item.Mod.Class),
            Invariant(item.Mod.Bytes), Field(item.Mod.Id), Field(item.Mod.Name), Field(item.Mod.Version), ModCatalog.WebAddress(item.Mod.Url) ?? "-") +
            (stranger ? "\tstranger" : sandboxOnly ? "\tsandboxonly" : ""));
    public Task<LiveResult> SyncStateAsync(SyncStateLine line) =>
        SendAsync("syncstate", string.Join('\t', Invariant(line.Version), line.State, Field(line.Host), Invariant(line.Bytes), Invariant(line.Done),
            Invariant(line.Mods), line.Live ? "1" : "0", Field(line.Message)));

    // The lobby browser (HfApi browse_state / browse_lobby, SDK 16): a list's lobbies, index 0 up, then its state, which
    // publishes them in the game. A search under way or a join's outcome is the state alone, with the same version and count.
    public Task<LiveResult> BrowseLobbyAsync(int version, int index, LiveLobby lobby) =>
        SendAsync("browselobby", string.Join('\t', Invariant(version), Invariant(index), lobby.Verdict, lobby.Flags.Count > 0 ? string.Join(',', lobby.Flags) : "-",
            Invariant(lobby.Members), Invariant(lobby.MaxMembers), lobby.Difficulty is { } d ? Invariant(d) : "-", lobby.Planet is { } p ? Invariant(p) : "-",
            Invariant(lobby.Mods), Invariant(lobby.DownloadBytes), lobby.LobbyId, Field(lobby.Host), Field(lobby.Reason), Field(lobby.Players),
            string.Concat(lobby.ModList.Where(c => !char.IsControl(c)).Take(250)), lobby.Fix is "strangers" or "editedstats" or "relays" ? lobby.Fix : "-"));
    public Task<LiveResult> BrowseStateAsync(int version, string state, int lobbies, string message) =>
        SendAsync("browsestate", string.Join('\t', Invariant(version), state, Invariant(lobbies), Field(message)));

    static string Invariant(long number) => number.ToString(CultureInfo.InvariantCulture);
    // Text inside one field: no tabs, line breaks or other control characters, at most 200 characters.
    static string Field(string text) => string.Concat(text.Where(c => !char.IsControl(c)).Take(200));

    async Task<LiveResult> SendAsync(string verb, string rest)
    {
        if (!Connected || writer == null) return LiveResult.NotConnected;
        if (Mismatched) return new(false, $"the game runs build {GameBuild} with another stats schema; restart the session");
        var waiter = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
        int seq;
        lock (pending) { seq = ++sequence; pending[seq] = waiter; }
        await sending.WaitAsync();
        try { await writer.WriteLineAsync($"{verb}\t{seq.ToString(CultureInfo.InvariantCulture)}\t{rest}"); }
        catch (Exception error) when (error is IOException or ObjectDisposedException or NullReferenceException)
        {
            lock (pending) pending.Remove(seq);
            return new(false, "the game disconnected");
        }
        finally { sending.Release(); }
        var reply = await waiter.Task.WaitAsync(TimeSpan.FromSeconds(5)).ContinueWith(t => t.IsCompletedSuccessfully ? t.Result : "-\trefused\tthe game did not answer");
        var parts = reply.Split('\t');
        if (parts.Length >= 3 && parts[1] == "ok")
            return new(true, parts[2], parts.Length >= 4 && uint.TryParse(parts[3], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out var bits) ? bits : null);
        // a refusal's reason, and for a live mod change its explanation after a tab
        return new(false, parts.Length >= 3 ? string.Join('\t', parts[2..]) : "malformed reply");
    }

    // A line of a live change of the session's mods (LiveModPlan.Lines; native/mod-loader/live_mods.c), its fields sent as
    // they are: a stats label, a folder. Field-level text was checked by the plan (no tabs or line breaks).
    public Task<LiveResult> ModAsync(string verb, IReadOnlyList<string> fields)
    {
        if (fields.Any(f => f.Length == 0 || f.Any(char.IsControl))) return Task.FromResult(new LiveResult(false, "malformed\ta field is empty or holds a control character"));
        return SendAsync(verb, string.Join('\t', fields));
    }

    public async ValueTask DisposeAsync()
    {
        stop.Cancel();
        if (serving != null) await serving;
        stop.Dispose();
        sending.Dispose();
    }
}
