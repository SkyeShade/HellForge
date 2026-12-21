using HellForge.Core;
using System.Diagnostics;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography.X509Certificates;
using System.Security.Principal;

static void Require(bool condition, string message)
{
    if (!condition) throw new InvalidOperationException(message);
}

static string? Env(string name) => Environment.GetEnvironmentVariable(name);
// The helper touches real Windows settings. Local builds and self-hosted runners must never run this test.
var targetsDev = Env("GITHUB_EVENT_NAME") switch
{
    "pull_request" => Env("GITHUB_BASE_REF") == "dev",
    "push" => Env("GITHUB_REF") == "refs/heads/dev",
    _ => false
};
if (!OperatingSystem.IsWindows() || Env("GITHUB_ACTIONS") != "true" || Env("RUNNER_ENVIRONMENT") != "github-hosted"
    || Env("GITHUB_REPOSITORY") != "SkyeShade/HellForge" || Env("GITHUB_JOB") != "recovery" || !targetsDev)
{
    Console.Error.WriteLine("Run only in HellForge's disposable Windows recovery job for dev.");
    return 2;
}
using var identity = WindowsIdentity.GetCurrent();
Require(new WindowsPrincipal(identity).IsInRole(WindowsBuiltInRole.Administrator), "The disposable runner needs admin rights.");
var install = new InstallLayout(Path.GetFullPath("artifacts/smoke"));
var proxy = InventorySync.FindCaptureProxy(install.Root) ?? throw new Exception("Missing published helper.");
var original = File.ReadAllBytes(InventorySync.HostsPath);
var attributes = File.GetAttributes(InventorySync.HostsPath);
const string processName = "HellForge.CaptureProxy";

static int Roots()
{
    using var store = new X509Store(StoreName.Root, StoreLocation.LocalMachine);
    store.Open(OpenFlags.ReadOnly | OpenFlags.OpenExistingOnly);
    var all = store.Certificates;
    try { return all.Count(cert => cert.Subject == CaptureAccess.CertificateSubject); }
    finally { foreach (var cert in all) cert.Dispose(); }
}

static bool Resolves(bool local)
{
    try
    {
        var addresses = Dns.GetHostAddresses(CaptureUpstreamPins.ApiHost, AddressFamily.InterNetwork);
        return addresses.Length != 0 && addresses.All(ip => IPAddress.IsLoopback(ip) == local);
    }
    catch (SocketException) { return false; }
}

static void WaitFor(Func<bool> done, string message, int seconds = 20)
{
    var timer = Stopwatch.StartNew();
    while (!done())
    {
        Require(timer.Elapsed.TotalSeconds < seconds, message);
        Thread.Sleep(200);
    }
}

void Restored(string label)
{
    WaitFor(() => Process.GetProcessesByName(processName).Length == 0, "Helper still running.");
    Require(File.ReadAllBytes(InventorySync.HostsPath).SequenceEqual(original), "Windows hosts bytes changed.");
    Require(File.GetAttributes(InventorySync.HostsPath) == attributes, "Windows hosts attributes changed.");
    Require(Roots() == 0 && !InventorySync.HasLeftoverRedirect(), "Temporary certificate or marker left behind.");
    WaitFor(() => Resolves(false), "Windows DNS did not return to non-loopback.");
    Console.WriteLine($"PASS {label}: original hosts bytes and attributes, no sync root or redirect, DNS non-loopback.");
}

void Redirected()
{
    Require(InventorySync.HasLeftoverRedirect(), "Missing redirect.");
    Require(Roots() == 1, "Missing or duplicate temporary root.");
    Require(Resolves(true), "Expected Windows resolver to return loopback.");
}

Process Start(string name)
{
    var folder = Path.Combine(install.Logs, name);
    // No client or Steam. Both ends are loopback and the listener uses a random unprivileged port.
    return Process.Start(new ProcessStartInfo(proxy)
    {
        UseShellExecute = false, CreateNoWindow = true,
        ArgumentList = { "--listen-port", "0", "--real-ip", "127.0.0.1", "--timeout-min", "1", "--evidence", folder }
    })!;
}

void Exercise(string mode)
{
    Console.WriteLine("Testing " + mode);
    var folder = Path.Combine(install.Logs, mode);
    using var capture = Start(mode);
    WaitFor(() => capture.HasExited || InventorySync.IsListening(folder), "Helper did not listen.", 45);
    Require(!capture.HasExited, "Helper failed during startup.");
    Redirected();
    using var watcher = Process.GetProcessesByName(processName).Single(p => p.Id != capture.Id);
    // This process was found by name. Keep a handle while it is alive so Windows retains its exit code.
    _ = watcher.Handle;
    Require(watcher.MainModule?.FileName == proxy, "Unexpected watcher path.");
    if (mode == "timeout")
    {
        Require(capture.WaitForExit(90000) && capture.ExitCode == 1, "Expected empty sync timeout.");
        Require(!File.Exists(Path.Combine(folder, CaptureState.FileName)), "Normal cleanup missed state.");
    }
    else if (mode == "power-loss" || mode == "certificate-only")
    {
        watcher.Kill();
        Require(watcher.WaitForExit(5000), "Could not end test watcher.");
        capture.Kill();
        Require(capture.WaitForExit(5000), "Could not stop test helper.");
        Redirected();
        if (mode == "certificate-only")
        {
            Require(CaptureHosts.Remove(InventorySync.HostsPath, CaptureUpstreamPins.ApiHost), "Manual repair failed.");
            Require(!InventorySync.HasLeftoverRedirect() && Roots() == 1, "Expected only the certificate.");
        }
        var problem = WindowsSyncCleanup.Restore(install);
        Require(problem == null, "Launcher's pre-uninstall cleanup failed: " + problem);
        Require(WindowsSyncCleanup.Restore(install) == null, "Second cleanup failed.");
    }
    else
    {
        var refused = WindowsSyncCleanup.Restore(install);
        Require(refused?.Contains("still running") == true, "Concurrent cleanup failed to refuse: " + refused);
        Require(!capture.HasExited && !watcher.HasExited, "Interrupted another sync.");
        Redirected();
        using (var held = mode == "brief-lock" ? File.Open(InventorySync.HostsPath, FileMode.Open, FileAccess.Read, FileShare.Read) : null)
        {
            capture.Kill();
            Require(capture.WaitForExit(5000), "Could not stop test helper.");
            if (held != null) Thread.Sleep(1800);
        }
        Require(watcher.WaitForExit(30000) && watcher.ExitCode == 0, "Recovery helper failed.");
        var log = File.ReadAllText(Path.Combine(folder, "proxy.log"));
        Require(log.Contains("retrying") && log.Contains("hosts line removed") && log.Contains("CA removed from LocalMachine"),
            "Missing proof of watcher cleanup.");
    }
    Restored(mode);
}

Require(!InventorySync.IsGameRunning() && Process.GetProcessesByName(processName).Length == 0, "Unexpected active session.");
Require(!InventorySync.HasLeftoverRedirect() && Roots() == 0, "Runner is not clean.");
Restored("baseline");
try
{
    foreach (var mode in new[] { "forced-exit", "brief-lock", "power-loss", "certificate-only", "timeout" }) Exercise(mode);
    Console.WriteLine("PASS all Windows recovery scenarios");
}
finally
{
    foreach (var p in Process.GetProcessesByName(processName))
    {
        using (p)
        {
            if (p.HasExited || p.MainModule?.FileName != proxy) continue;
            p.Kill();
            p.WaitForExit(5000);
        }
    }
    var problem = WindowsSyncCleanup.Restore(install);
    Require(problem == null, "Final cleanup failed: " + problem);
    Restored("teardown");
}
return 0;
