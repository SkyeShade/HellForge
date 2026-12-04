using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace HellForge.Core;

// Removes only the redundant D3D pipeline library the completed Windows sandbox just copied back.
// It must not clean up any other run data or convert a path from the sandbox into a deletion request.
public static class SandboxShaderCache
{
    internal const string FileName = "pipeline_library.cache";

    // Null leaves the session file alone. The receipt comes from the existing bounded copy, not a
    // same-size or same-name guess. Keep the install handle open until the transient handle has closed.
    public static long? RemoveRedundantCopy(InstallLayout install, string run,
        SandboxFolders.Copied userData, SandboxFolders.Copied environment)
    {
        if (!OperatingSystem.IsWindows() || userData.Skipped != 0 || environment.Skipped != 0 ||
            userData.PipelineLibrary is not { } copied) return null;

        try
        {
            run = LocalInstall.FullPath(run);
            if (!Guid.TryParseExact(Path.GetFileName(run), "N", out _) ||
                !SamePath(Path.GetDirectoryName(run), LocalInstall.FullPath(install.Sessions))) return null;

            var source = Path.Combine(run, "game", "userdata", ShaderCache.Folder, FileName);
            var target = Path.Combine(install.UserData, ShaderCache.Folder, FileName);
            if (!SamePath(LocalInstall.FullPath(copied.Source), source) ||
                !SamePath(LocalInstall.FullPath(copied.Target), target)) return null;
            LocalInstall.NoLinks(source);
            LocalInstall.NoLinks(target);

            using var saved = Open(target, GenericRead | GenericWrite);
            if (!SafeFile(saved, target)) return null;
            using var durable = new FileStream(saved, FileAccess.ReadWrite);

            using var session = Open(source, GenericRead | DeleteAccess);
            if (!SafeFile(session, source)) return null;
            using var transient = new FileStream(session, FileAccess.Read);
            var bytes = transient.Length;
            if (bytes <= 0 || bytes > SandboxFolders.MaxBytes || bytes != durable.Length ||
                !EqualBytes(transient, durable, bytes)) return null;
            durable.Flush(flushToDisk: true);

            // The original names must still identify these exact locked, singly linked handles.
            // Never close and re-open the source for deletion or issue a path-based File.Delete.
            LocalInstall.NoLinks(source);
            LocalInstall.NoLinks(target);
            if (!SafeFile(session, source) || !SafeFile(saved, target)) return null;
            return SetFileInformationByHandle(session, FileDispositionInfo, in DeleteFile, sizeof(byte)) ? bytes : null;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException or
                                      InvalidDataException or NotSupportedException or EntryPointNotFoundException or DllNotFoundException)
        {
            return null; // optional compaction: keep the copy closed, locked, or uncertain
        }
    }

    static bool SamePath(string? first, string second) => string.Equals(first, second, StringComparison.OrdinalIgnoreCase);

    static bool EqualBytes(Stream source, Stream target, long length)
    {
        var left = new byte[64 * 1024];
        var right = new byte[left.Length];
        while (length > 0)
        {
            var take = (int)Math.Min(length, left.Length);
            var a = left.AsSpan(0, take);
            var b = right.AsSpan(0, take);
            source.ReadExactly(a);
            target.ReadExactly(b);
            if (!a.SequenceEqual(b)) return false;
            length -= take;
        }
        return true;
    }

    static SafeFileHandle Open(string path, uint access) =>
        CreateFileW(FileLinks.Extended(path), access, 0, IntPtr.Zero, OpenExisting, OpenReparsePoint, IntPtr.Zero);

    static bool SafeFile(SafeFileHandle handle, string path)
    {
        if (handle.IsInvalid || !FileLinks.IsSingleRegularWindowsFile(handle)) return false;
        var expected = FileLinks.Extended(path);
        var final = new StringBuilder(expected.Length + 1);
        // FILENAME_NORMALIZED | VOLUME_NAME_DOS (both defaults).
        var count = GetFinalPathNameByHandleW(handle, final, (uint)final.Capacity, 0);
        return count == (uint)expected.Length && SamePath(final.ToString(), expected);
    }

    const uint GenericRead = 0x80000000, GenericWrite = 0x40000000, DeleteAccess = 0x00010000;
    const uint OpenExisting = 3, OpenReparsePoint = 0x00200000;
    const int FileDispositionInfo = 4;
    static readonly byte DeleteFile = 1; // Win32 FILE_DISPOSITION_INFO contains one BOOLEAN (byte).

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    static extern SafeFileHandle CreateFileW(string name, uint access, uint share, IntPtr security,
        uint creation, uint flags, IntPtr template);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    static extern uint GetFinalPathNameByHandleW(SafeFileHandle file, StringBuilder name, uint capacity, uint flags);

    [DllImport("kernel32.dll", ExactSpelling = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool SetFileInformationByHandle(SafeFileHandle file, int kind, in byte information, uint size);
}
