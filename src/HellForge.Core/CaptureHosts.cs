using System.Net;
using System.Net.Sockets;

namespace HellForge.Core;

// Remove only a marker and its adjacent mapping. Preserve the player's bytes, even in a legacy code page, and the
// absence of a final newline when the capture had to add one.
// A hosts file the player made read-only has the attribute cleared for each write and set again straight after, so it is
// read-only for the whole sync. The marker line records that (and a hosts file Add had to create), so a cleanup after a
// crash, even a crash between the write and the attribute, leaves the file as it was. A file another program holds open is
// retried for a few seconds; what still fails is a HostsFileException with a plain reason (HostsFailure) for the player.
// The capture (HellForge.CaptureProxy) compiles this file in as well, so it uses nothing else from HellForge.Core.
public static class CaptureHosts
{
    public const string Marker = "# HellForge-CaptureProxy";
    // Words after the marker: what Remove restores.
    public const string ReadOnlyFlag = "was-read-only", CreatedFlag = "was-missing", NoNewlineFlag = "no-final-newline";
    // The capture's reason a hosts write failed, in its sync folder, for the launcher's message.
    public const string FailureFile = "hosts-failure.txt";

    // How long a hosts file another program holds open is retried.
    public static TimeSpan LockedRetry { get; set; } = TimeSpan.FromSeconds(6);

    public static void Add(string hostsPath, string host)
    {
        var existed = File.Exists(hostsPath);
        var readOnly = existed && File.GetAttributes(hostsPath).HasFlag(FileAttributes.ReadOnly);
        var midLine = existed && Retry(hostsPath, "read", () => EndsMidLine(hostsPath));
        var marker = Marker + (readOnly ? " " + ReadOnlyFlag : "") + (existed ? "" : " " + CreatedFlag) + (midLine ? " " + NoNewlineFlag : "");
        var text = marker + Environment.NewLine + Mapping(host) + Environment.NewLine;
        if (!existed) Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(hostsPath))!);
        Write(hostsPath, "add the capture's line", () => File.AppendAllText(hostsPath, midLine ? Environment.NewLine + text : text));
        // Security software that undoes the change at once leaves nothing to redirect the game.
        if (!Retry(hostsPath, "read", () => File.ReadAllLines(hostsPath)).Any(line => line.Trim().Equals(Mapping(host), StringComparison.OrdinalIgnoreCase)))
            throw new HostsFileException(HostsFailure.Reverted, hostsPath, null);
    }

    public static bool IsMarker(string line)
    {
        if (!line.Contains("HellForge-CaptureProxy", StringComparison.OrdinalIgnoreCase)) return false;
        var words = line.Trim().Split([' ', '\t'], StringSplitOptions.RemoveEmptyEntries);
        return words.Length >= 2 && words[0] == "#" && words[1].Equals("HellForge-CaptureProxy", StringComparison.OrdinalIgnoreCase)
            && words.Skip(2).All(word => word is CreatedFlag or ReadOnlyFlag or NoNewlineFlag);
    }

    // Latin1 round-trips every byte. The marker and mapping are ASCII, and any BOM belongs to the player.
    public static bool Remove(string hostsPath, string host)
    {
        return Retry(hostsPath, "read", () =>
        {
            try { return RemoveExisting(hostsPath, host); }
            catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException) { return false; }
        });
    }

    static bool RemoveExisting(string path, string host)
    {
        var bytes = File.ReadAllBytes(path);
        var original = System.Text.Encoding.Latin1.GetString(bytes);
        var bom = original.StartsWith("\u00ef\u00bb\u00bf", StringComparison.Ordinal) ? original[..3] : "";
        var lines = original[bom.Length..].Split('\n').ToList();
        bool created = false, readOnly = false;
        for (var i = lines.Count - 1; i >= 0; i--)
        {
            var marker = lines[i];
            if (!IsMarker(marker)) continue;
            created |= HasFlag(marker, CreatedFlag);
            readOnly |= HasFlag(marker, ReadOnlyFlag);
            var pair = i + 1 < lines.Count && IsMapping(lines[i + 1], host);
            lines.RemoveRange(i, pair ? 2 : 1);
            if (HasFlag(marker, NoNewlineFlag)) UndoSeparator(lines, i);
        }
        var rest = bom + string.Join('\n', lines);
        if (rest == original) return false;
        Write(path, "remove the capture's line", () =>
        {
            // A sharing violation can send us back here after somebody else has edited the file.
            using var file = new FileStream(path, FileMode.Open, FileAccess.ReadWrite, FileShare.Read);
            var current = new byte[bytes.Length];
            if (file.Length != bytes.Length || file.ReadAtLeast(current, current.Length, false) != current.Length ||
                !bytes.AsSpan().SequenceEqual(current)) throw new IOException("The hosts file changed during cleanup. Try Clean up again.");
            // The common case is a suffix. Truncate it without rewriting a single player byte.
            if (!original.StartsWith(rest, StringComparison.Ordinal))
            {
                file.Position = 0;
                file.Write(System.Text.Encoding.Latin1.GetBytes(rest));
            }
            file.SetLength(rest.Length);
        });
        if (created && rest.Length == 0) Write(path, "remove the hosts file it created", () => File.Delete(path));
        else if (readOnly) File.SetAttributes(path, File.GetAttributes(path) | FileAttributes.ReadOnly);
        return true;
    }

    // Only undo Add's separator at EOF. Another program may have appended entries during the sync.
    static void UndoSeparator(List<string> lines, int index)
    {
        if (index == 0 || index != lines.Count - 1 || lines[index].Length != 0) return;
        lines.RemoveAt(index);
        if (Environment.NewLine == "\r\n" && lines[^1].EndsWith('\r')) lines[^1] = lines[^1][..^1];
    }

    static bool IsMapping(string line, string host) =>
        line.Split([' ', '\t', '\r'], StringSplitOptions.RemoveEmptyEntries) is ["127.0.0.1", var name]
            && name.Equals(host, StringComparison.OrdinalIgnoreCase);

    // Whether the system resolver follows the capture's line: every IPv4 answer is loopback. One real address among them
    // and the game may take it, past the capture (a VPN's or DNS tool's own resolver, a hosts file Windows does not read).
    public static bool Redirects(IEnumerable<IPAddress> addresses)
    {
        var ipv4 = addresses.Where(address => address.AddressFamily == AddressFamily.InterNetwork).ToArray();
        return ipv4.Length > 0 && ipv4.All(IPAddress.IsLoopback);
    }

    // Windows reads its hosts file from Tcpip\Parameters\DataBasePath (expanded), normally <system32>\drivers\etc. A
    // changed one means the line went into a file the resolver never reads; null when it is the usual folder or unset.
    public static string? MovedHostsFolder(string? dataBasePath, string systemDirectory)
    {
        if (string.IsNullOrWhiteSpace(dataBasePath)) return null;
        static string Folder(string path) => path.Trim().Replace('/', '\\').TrimEnd('\\');
        var actual = Folder(dataBasePath);
        return string.Equals(actual, Folder(systemDirectory) + @"\drivers\etc", StringComparison.OrdinalIgnoreCase) ? null : actual;
    }

    // The reason a capture in syncDir gave for a failed hosts write, or null.
    public static string? ReadFailure(string syncDir)
    {
        try
        {
            var text = File.ReadAllText(Path.Combine(syncDir, FailureFile)).Trim();
            return text.Length > 0 ? text : null;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    public static void WriteFailure(string syncDir, string message) =>
        File.WriteAllText(Path.Combine(syncDir, FailureFile), message + Environment.NewLine);

    static string Mapping(string host) => "127.0.0.1 " + host;

    static bool HasFlag(string markerLine, string flag) =>
        markerLine.Split([' ', '\t', '\r'], StringSplitOptions.RemoveEmptyEntries).Contains(flag, StringComparer.OrdinalIgnoreCase);

    static bool EndsMidLine(string path)
    {
        using var file = File.OpenRead(path);
        if (file.Length == 0) return false;
        file.Seek(-1, SeekOrigin.End);
        return file.ReadByte() != '\n';
    }

    // One write with the read-only attribute cleared for it and set again after (other attributes kept).
    static void Write(string hostsPath, string what, Action write)
    {
        var attributes = File.Exists(hostsPath) ? File.GetAttributes(hostsPath) : (FileAttributes?)null;
        var readOnly = attributes is { } a && a.HasFlag(FileAttributes.ReadOnly);
        try
        {
            if (readOnly) Denied(hostsPath, () => File.SetAttributes(hostsPath, attributes!.Value & ~FileAttributes.ReadOnly), HostsFailure.ReadOnly);
            Retry(hostsPath, what, () => { write(); return true; });
        }
        finally
        {
            if (readOnly && File.Exists(hostsPath)) File.SetAttributes(hostsPath, attributes!.Value);
        }
    }

    static T Retry<T>(string hostsPath, string what, Func<T> action)
    {
        var deadline = DateTime.UtcNow + LockedRetry;
        while (true)
        {
            try
            {
                return action();
            }
            catch (IOException error) when (IsLocked(error))
            {
                if (DateTime.UtcNow >= deadline) throw new HostsFileException(HostsFailure.InUse, hostsPath, error);
                Thread.Sleep(250);
            }
            catch (UnauthorizedAccessException error)
            {
                throw new HostsFileException(HostsFailure.Blocked, hostsPath, error);
            }
        }
    }

    static void Denied(string hostsPath, Action action, HostsFailure failure)
    {
        try { action(); }
        catch (UnauthorizedAccessException error) { throw new HostsFileException(failure, hostsPath, error); }
    }

    // ERROR_SHARING_VIOLATION and ERROR_LOCK_VIOLATION.
    static bool IsLocked(IOException error) => (error.HResult & 0xFFFF) is 32 or 33;
}

public enum HostsFailure { ReadOnly, InUse, Blocked, Reverted }

// A hosts write that failed for a reason the player can be told; Message is that plain reason.
public sealed class HostsFileException(HostsFailure failure, string path, Exception? inner)
    : IOException(Describe(failure, path), inner)
{
    public HostsFailure Failure { get; } = failure;

    public static string Describe(HostsFailure failure, string path) => failure switch
    {
        HostsFailure.ReadOnly => $"Windows would not let the sync clear the read-only setting on the hosts file ({path}). " +
            "Security software that protects the hosts file usually does this.",
        HostsFailure.InUse => $"Another program kept the hosts file ({path}) open, so the sync could not change it. " +
            "This is usually antivirus scanning it or a hosts editor; close that program, then sync again.",
        HostsFailure.Blocked => $"Windows refused the change to the hosts file ({path}) even with administrator rights. " +
            "Security software that protects the hosts file usually does this: Microsoft Defender reports it as " +
            "SettingsModifier:Win32/HostsFileHijack, other antivirus calls it hosts file protection.",
        _ => $"Something undid the sync's change to the hosts file ({path}) as soon as it was made. " +
            "Security software that protects the hosts file usually does this: Microsoft Defender reports it as " +
            "SettingsModifier:Win32/HostsFileHijack, other antivirus calls it hosts file protection.",
    };
}
