using System.Diagnostics;
using System.Runtime.Versioning;
using System.Text;
using HellForge.CaptureProxy;
using HellForge.Core;

static class SyncRecoveryTests
{
    const string Host = "api.example.test";
    const string Original = "# before\n0.0.0.0 example.test";
    const int WatcherTimeoutMs = 10000;
    const int MarkerRetryDelayMs = 50;

    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        test("Cleanup preserves unmarked mappings, unrelated comments, original bytes and edits after the sync", () =>
        {
            var path = Path.Combine(root, "hosts-owned");
            var player = "# HellForge-CaptureProxy notes\r\n127.0.0.1 " + Host + "\n# \u00ff\r\n";
            var bytes = Encoding.Latin1.GetBytes(player);
            File.WriteAllBytes(path, bytes);
            check(!CaptureHosts.Remove(path, Host) && !WindowsSyncCleanup.HasMarker(path), "Matched the player's own lines.");
            CaptureHosts.Add(path, Host);
            File.AppendAllText(path, Original);
            check(CaptureHosts.Remove(path, Host) && File.ReadAllBytes(path).SequenceEqual(bytes.Concat(Encoding.ASCII.GetBytes(Original))),
                "Changed unrelated bytes.");
            var block = CaptureHosts.Marker + "\r\n127.0.0.1\t" + Host + "\r\n";
            File.WriteAllText(path, block + block + Original, new UTF8Encoding(true));
            check(WindowsSyncCleanup.HasMarker(path) && CaptureHosts.Remove(path, Host), "Missed marked redirects.");
            check(File.ReadAllBytes(path).SequenceEqual(Encoding.UTF8.GetPreamble().Concat(Encoding.UTF8.GetBytes(Original))),
                "Changed the BOM or left a redirect.");
        });
        test("Uninstall needs verified cleanup before deleting its repair tool", () =>
        {
            check(WindowsSyncCleanup.Restore(() => false, () => throw new Exception("Unneeded elevation.")) == null, "Clean uninstall.");
            check(WindowsSyncCleanup.Restore(() => true, () => "declined") == "declined", "Ignored refused elevation.");
            check(WindowsSyncCleanup.Restore(() => true, () => null) != null, "Ignored a leftover after exit 0.");
            var pending = true;
            check(WindowsSyncCleanup.Restore(() => pending, () => { pending = false; return "CA failed"; }) == "CA failed",
                "Ignored failure after removing the marker.");
            pending = true;
            check(WindowsSyncCleanup.Restore(() => pending, () => { pending = false; return null; }) == null, "Verified removal.");
        });
        if (OperatingSystem.IsWindows())
            test("Windows recovery survives a killed sync and leaves a completed sync alone", () =>
            {
                if (OperatingSystem.IsWindows()) ExerciseRecovery(root, check);
            });
    }

    [SupportedOSPlatform("windows")]
    static void ExerciseRecovery(string root, Action<bool, string> check)
    {
        foreach (var mode in new[] { "killed", "finished" })
        {
            var path = Path.Combine(root, "test-sync-" + mode);
            using var child = Process.Start(new ProcessStartInfo(Environment.ProcessPath!)
            {
                UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true,
                ArgumentList = { "--fake-sync", path, mode }
            })!;
            var ready = child.StandardOutput.ReadLineAsync();
            check(ready.Wait(15000) && ready.Result == "ready", "The fake capture did not start.");
            if (mode == "killed") child.Kill();
            check(child.WaitForExit(5000), "Fake capture did not end.");
            var done = WaitForDone(path + ".done", mode);
            check(done == mode && File.ReadAllText(path) == Original, "Wrong recovery outcome for " + mode);
        }
    }

    static string WaitForDone(string path, string mode)
    {
        var elapsed = Stopwatch.StartNew();
        var problem = "the marker is missing";
        while (true)
        {
            try { return File.ReadAllText(path); }
            catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException)
            {
                problem = "the marker is missing";
            }
            catch (IOException error) when (IsTransientMarkerLock(error))
            {
                problem = $"the marker is locked (0x{error.HResult:X8})";
            }
            var remaining = WatcherTimeoutMs - (int)elapsed.ElapsedMilliseconds;
            if (remaining <= 0) throw new Exception($"The watcher did not finish for {mode}: {problem}.");
            Thread.Sleep(Math.Min(MarkerRetryDelayMs, remaining));
        }
    }

    // ERROR_SHARING_VIOLATION and ERROR_LOCK_VIOLATION: another process still has the marker open.
    static bool IsTransientMarkerLock(IOException error) => (error.HResult & 0xFFFF) is 32 or 33;

    [SupportedOSPlatform("windows")]
    public static int Child(string[] args)
    {
        var path = args[^1];
        if (args[0] == "--recover")
        {
            var recover = CaptureRecovery.NeedsCleanup(int.Parse(args[1]), Guid.Parse(args[2]));
            if (recover) CaptureHosts.Remove(path, Host);
            File.WriteAllText(path + ".done", recover ? "killed" : "finished");
            return 0;
        }
        path = args[1];
        using var watch = CaptureRecovery.Arm(path);
        File.WriteAllText(path, Original);
        CaptureHosts.Add(path, Host);
        Console.WriteLine("ready");
        if (args[2] == "killed") Thread.Sleep(20000);
        CaptureHosts.Remove(path, Host);
        watch.Reset();
        return 0;
    }
}
