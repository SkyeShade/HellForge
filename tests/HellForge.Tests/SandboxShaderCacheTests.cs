using HellForge.Core;

// Synthetic data, actual on-disk copies and the Windows sharing/link checks. Never starts the game.
static class SandboxShaderCacheTests
{
    const string Pipeline = "pipeline_library.cache";
    static readonly byte[] Cache = [0, 1, 13, 0, 129, 255];

    static string UserData(string run) => Path.Combine(run, "game", "userdata");
    static string CacheFile(string userData) => Path.Combine(userData, "shader_cache", Pipeline);
    static string Run(InstallLayout install) => Path.Combine(install.Sessions, Guid.NewGuid().ToString("N"));

    static void Write(string file, byte[] bytes)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        File.WriteAllBytes(file, bytes);
    }

    static (InstallLayout Install, string Run, string Source, string Target) Fixture(string root, string name)
    {
        var install = new InstallLayout(Path.Combine(root, name));
        var run = Run(install);
        var source = CacheFile(UserData(run));
        var target = CacheFile(install.UserData);
        Write(source, Cache);
        return (install, run, source, target);
    }

    static SandboxFolders.Copied Copy(InstallLayout install, string run, long limit = SandboxFolders.MaxBytes) =>
        SandboxFolders.Copy(UserData(run), install.UserData, ["shader_cache"], maxBytes: limit, fromSession: true);

    static SandboxFolders.Copied CopyEnvironment(InstallLayout install, string run, long limit = SandboxFolders.MaxBytes) =>
        SandboxFolders.Copy(Path.Combine(run, "game"), install.UserData, ["environment"], maxBytes: limit, fromSession: true);

    public static void Register(Action<string, Action> test, Action<bool, string> check, string root)
    {
        if (!OperatingSystem.IsWindows())
        {
            test("Sandbox pipeline retention does not change Linux copy-back or remove the transient copy", () =>
            {
                var (install, run, source, target) = Fixture(root, "pipeline-not-windows");
                Write(target, Cache);
                var accepted = new SandboxFolders.Copied(1, Cache.Length, 0);
                check(SandboxShaderCache.RemoveRedundantCopy(install, run, accepted, new(0, 0, 0)) == null,
                    "A non-Windows cleanup accepted a Windows receipt.");
                check(File.Exists(source) && File.ReadAllBytes(target).SequenceEqual(Cache), "A cache changed off Windows.");
            });
            return;
        }

        test("Windows sandbox retains the durable cache and removes only the exact current copied payload", () =>
        {
            var (install, run, source, target) = Fixture(root, "pipeline-exact");
            var old = CacheFile(UserData(Run(install)));
            var neighbor = Path.Combine(Path.GetDirectoryName(source)!, "other.cache");
            var evidence = Path.Combine(run, "game", "log.txt");
            Write(old, [45]);
            Write(neighbor, [73]);
            Write(evidence, [91]);
            Write(target, [100]); // the old durable cache is replaced by the real copy-back
            var back = Copy(install, run);
            check(back is { Files: 2, Skipped: 0 }, "The fixture did not copy the two current files.");
            check(SandboxShaderCache.RemoveRedundantCopy(install, run, back, CopyEnvironment(install, run)) == Cache.Length,
                "The exact redundant cached bytes were not removed.");
            check(!File.Exists(source) && File.ReadAllBytes(target).SequenceEqual(Cache), "Wrong cache copy removed or changed.");
            check(File.ReadAllBytes(old).SequenceEqual(new byte[] { 45 }) && File.ReadAllBytes(neighbor).SequenceEqual(new byte[] { 73 }) &&
                File.ReadAllBytes(evidence).SequenceEqual(new byte[] { 91 }), "An old run, adjacent cache, or log was modified.");
        });

        test("Windows sandbox keeps an equal cache without an exact unskipped copy-back receipt", () =>
        {
            var (install, run, source, target) = Fixture(root, "pipeline-skipped");
            Write(target, Cache);
            var skipped = Copy(install, run, 0);
            check(skipped is { Files: 0, Skipped: 1 }, "The fixture did not skip the source.");
            check(SandboxShaderCache.RemoveRedundantCopy(install, run, skipped, CopyEnvironment(install, run)) == null,
                "Matching durable bytes were treated as a successful copy receipt.");
            Write(Path.Combine(UserData(run), "dearimgui.ini"), [1]);
            var other = SandboxFolders.Copy(UserData(run), install.UserData, ["dearimgui.ini"], fromSession: true);
            check(other is { Files: 1, Skipped: 0 }, "The fixture did not copy the separate file.");
            check(SandboxShaderCache.RemoveRedundantCopy(install, run, other, CopyEnvironment(install, run)) == null,
                "An unrelated receipt let the transient cache be removed.");
            Write(Path.Combine(run, "game", "environment", "file"), [1]);
            var envSkipped = CopyEnvironment(install, run, 0);
            check(envSkipped.Skipped == 1, "The fixture did not skip environment copy-back.");
            check(SandboxShaderCache.RemoveRedundantCopy(install, run, Copy(install, run), envSkipped) == null &&
                File.Exists(source), "Incomplete environment copy-back removed the original.");
        });

        test("Windows sandbox keeps cache if verified destination is missing, different or locked", () =>
        {
            var (install, run, source, target) = Fixture(root, "pipeline-mismatch");
            var back = Copy(install, run);
            var env = CopyEnvironment(install, run);
            Write(target, [0, 1, 13, 0, 128, 255]); // same length is not evidence of equal bytes
            check(SandboxShaderCache.RemoveRedundantCopy(install, run, back, env) == null && File.Exists(source),
                "A same-size different destination lost the original.");
            File.Delete(target); // synthetic fixture only
            check(SandboxShaderCache.RemoveRedundantCopy(install, run, back, env) == null && File.Exists(source),
                "A missing destination lost the original.");
            Write(target, Cache);
            using (File.Open(target, FileMode.Open, FileAccess.Read, FileShare.None))
                check(SandboxShaderCache.RemoveRedundantCopy(install, run, back, env) == null && File.Exists(source),
                    "A locked target lost the original.");
            using (File.Open(source, FileMode.Open, FileAccess.Read, FileShare.None))
                check(SandboxShaderCache.RemoveRedundantCopy(install, run, back, env) == null && File.Exists(source),
                    "A locked source was removed.");
            File.SetAttributes(source, File.GetAttributes(source) | FileAttributes.ReadOnly);
            try
            {
                check(SandboxShaderCache.RemoveRedundantCopy(install, run, back, env) == null && File.Exists(source),
                    "Refused delete lost a read-only source.");
            }
            finally { File.SetAttributes(source, FileAttributes.Normal); }
        });

        test("Windows sandbox cleanup cannot be pointed at a sibling, bad run id or hard-linked cache", () =>
        {
            var (install, run, source, target) = Fixture(root, "pipeline-scope");
            var back = Copy(install, run);
            var env = CopyEnvironment(install, run);
            var sibling = Path.Combine(install.Logs, "sessions-sibling", Guid.NewGuid().ToString("N"));
            var wrongId = Path.Combine(install.Sessions, "not-a-run");
            foreach (var candidate in new[] { sibling, wrongId, Run(install) })
            {
                var same = CacheFile(UserData(candidate));
                Write(same, Cache);
                check(SandboxShaderCache.RemoveRedundantCopy(install, candidate, back, env) == null && File.Exists(same),
                    "A byte-identical cache outside the exact recorded run shape was removed.");
            }
            var other = Path.Combine(install.Root, "ordinary.bin");
            Write(other, Cache);
            var stale = source + ".old";
            File.Move(source, stale);
            if (!FileLinks.TryLink(other, source))
            {
                File.Move(stale, source);
                Console.WriteLine("  (skipped: fixture volume does not support hard links)");
                return;
            }
            check(SandboxShaderCache.RemoveRedundantCopy(install, run, back, env) == null && File.Exists(source) &&
                File.ReadAllBytes(other).SequenceEqual(Cache), "The singly linked source requirement failed.");
            File.Delete(source); // remove our synthetic alias without touching the file
            File.Move(stale, source);
            File.Delete(target); // our fixture replaces the destination with an alias too
            check(FileLinks.TryLink(other, target), "Could not create a hard-linked target disqualifier.");
            check(SandboxShaderCache.RemoveRedundantCopy(install, run, back, env) == null && File.Exists(source) &&
                File.ReadAllBytes(other).SequenceEqual(Cache), "The private durable file requirement failed.");
        });

        test("Windows sandbox cleanup refuses a substituted reparse ancestor", () =>
        {
            var (install, run, source, target) = Fixture(root, "pipeline-reparse");
            var back = Copy(install, run);
            var env = CopyEnvironment(install, run);
            var original = UserData(run);
            var moved = Path.Combine(install.Root, "outside-userdata");
            Directory.Move(original, moved);
            try { Directory.CreateSymbolicLink(original, moved); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or PlatformNotSupportedException)
            {
                Directory.Move(moved, original);
                Console.WriteLine("  (skipped: creating a directory link was refused on this host)");
                return;
            }
            try
            {
                check(File.Exists(source) && SandboxShaderCache.RemoveRedundantCopy(install, run, back, env) == null &&
                    File.ReadAllBytes(CacheFile(moved)).SequenceEqual(Cache) && File.ReadAllBytes(target).SequenceEqual(Cache),
                    "An aliased ancestor let a different directory's copy be removed.");
            }
            finally { Directory.Delete(original); } // deletes just the test link, never the directory it names
        });
    }
}
