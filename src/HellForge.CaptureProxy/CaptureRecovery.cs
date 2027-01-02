using System.Diagnostics;
using System.Runtime.Versioning;

namespace HellForge.CaptureProxy;

// TerminateProcess skips finally and ProcessExit. A second copy watches the process handle, so cleanup needs
// neither the launcher nor another administrator prompt. It holds no files open in the installation after exit.
[SupportedOSPlatform("windows")]
internal static class CaptureRecovery
{
    const string Prefix = "HellForge.CaptureCleanup.";

    public static EventWaitHandle Arm(string folder)
    {
        var id = Guid.NewGuid().ToString("N");
        var ready = new EventWaitHandle(false, EventResetMode.ManualReset, Prefix + id);
        try
        {
            var start = new ProcessStartInfo(Environment.ProcessPath!)
            {
                UseShellExecute = false, CreateNoWindow = true,
                ArgumentList = { "--recover", Environment.ProcessId.ToString(), id, folder }
            };
            using var child = Process.Start(start) ?? throw new IOException("The cleanup process did not start.");
            if (!ready.WaitOne(TimeSpan.FromSeconds(10)) || child.HasExited)
                throw new IOException("The cleanup process did not answer.");
            return ready;
        }
        catch
        {
            ready.Dispose();
            throw;
        }
    }

    // The parent clears the signal only after both changes have been undone. Holding the process handle before
    // signalling readiness also prevents a reused PID from extending the wait.
    public static bool NeedsCleanup(int pid, Guid id)
    {
        using var parent = Process.GetProcessById(pid);
        if (!string.Equals(parent.MainModule?.FileName, Environment.ProcessPath, StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("The capture process does not match.");
        _ = parent.Handle;
        using var ready = EventWaitHandle.OpenExisting(Prefix + id.ToString("N"));
        ready.Set();
        parent.WaitForExit();
        return ready.WaitOne(0);
    }
}
