using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

namespace HellForge.Core;

// Uninstall must keep the repair tool until Windows confirms cleanup, even when a player has already
// removed the hosts entry by hand. A missing file is fine. An unreadable one is not evidence of success.
public static class WindowsSyncCleanup
{
    static bool Pending() => HasMarker(InventorySync.HostsPath) || HasCertificate();

    internal static bool HasMarker(string path)
    {
        try { return File.ReadLines(path).Any(CaptureHosts.IsMarker); }
        catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException) { return false; }
    }

    static bool HasCertificate()
    {
        using var store = new X509Store(StoreName.Root, StoreLocation.LocalMachine);
        store.Open(OpenFlags.ReadOnly | OpenFlags.OpenExistingOnly);
        var certificates = store.Certificates;
        try { return certificates.Any(cert => cert.Subject.Equals(CaptureAccess.CertificateSubject, StringComparison.Ordinal)); }
        finally { foreach (var cert in certificates) cert.Dispose(); }
    }

    public static string? Restore(InstallLayout install)
    {
        try
        {
            return Restore(Pending, () =>
            {
                if (InventorySync.FindCaptureProxy(install.Root) is not { } proxy)
                    return "The sync cleanup program is missing. Repair HellForge first.";
                var logs = Path.Combine(install.Logs, "sync-cleanup-" + DateTime.UtcNow.ToString("yyyyMMdd-HHmmss"));
                using var process = InventorySync.StartCleanup(proxy, logs);
                if (process == null) return "Windows must allow the administrator prompt for cleanup.";
                process.WaitForExit();
                if (process.ExitCode == CaptureStart.ExitCode(CaptureProblem.LeftoverCapture))
                    return "Another sync or cleanup is still running. Wait for it to finish and try again.";
                return process.ExitCode == 0 ? null : CaptureHosts.ReadFailure(logs) ?? "Check " + Path.Combine(logs, "proxy.log") + ".";
            });
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or CryptographicException
            or System.ComponentModel.Win32Exception or InvalidOperationException or System.Security.SecurityException)
        {
            return error.Message;
        }
    }

    internal static string? Restore(Func<bool> pending, Func<string?> cleanup)
    {
        if (!pending()) return null;
        return cleanup() ?? (pending() ? "The sync redirect or certificate is still present. Try Clean up again." : null);
    }
}
