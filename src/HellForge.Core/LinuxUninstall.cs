using System.Security.Cryptography;
using System.Text;

namespace HellForge.Core;

public enum LinuxUninstallKind { File, Directory, EmptyDirectory }

// One path from an uninstall plan: what it is, whether it is a file or a folder, and for files whose content proves they
// belong to this installation, the SHA-256 they had when the confirmation was shown.
public sealed record LinuxUninstallItem(string Path, LinuxUninstallKind Kind, string Description,
    string? Root = null, string? Sha256 = null);

public sealed record LinuxUninstallSteam(SupportedBuild Build, string Root,
    IReadOnlyList<LinuxUninstallItem> Depots, IReadOnlyList<LinuxUninstallItem> AppFolders,
    IReadOnlyList<LinuxUninstallItem> Patches);

// What Settings > Uninstall removes outside the installation now, and what stays for the player to remove or keep. Steam's
// leftovers when its box is ticked, and the removed shell installer's files, are removed before the launcher exits; the
// installation root and the desktop shortcut are left to the helper that runs afterwards, and AppArmor is only ever removed
// by the player with sudo.
public sealed record LinuxUninstallPlan(
    string Root, string? Prefix, LinuxUninstallSteam? Steam,
    IReadOnlyList<LinuxUninstallItem> OldScript, IReadOnlyList<string> Left,
    IReadOnlyList<string> AppArmorPaths, IReadOnlyList<string> AppArmorCommands, string LogPath)
{
    public string? Shortcut { get; init; }
    public string? ShortcutExec { get; init; }
    public bool ShortcutRemovable { get; init; }
    // The current installer's app-menu entry (~/.local/share/applications/hellforge.desktop) and the icon it names, when
    // they are this installation's. They are removed before the launcher exits, unlike the Desktop file, which the
    // helper removes after it.
    public IReadOnlyList<LinuxUninstallItem> LauncherFiles { get; init; } = [];
    public LinuxUninstallItem? LauncherIcon { get; init; }
    // Steam's depot download and its state files are removed only when the player ticks the separate Steam box. The plan
    // still scans them when it is off, so the confirmation can show the exact paths ticking the box would delete.
    public bool RemoveSteam { get; init; }
    // The prefix deletion offer: only a prefix this installer made, still containing this installation, that is not
    // itself a link, not in use, and not in a forbidden place is offered. A link above the prefix is resolved first.
    public LinuxPrefixOffer? PrefixDeletion { get; init; }
}

public sealed record LinuxUninstallResult(IReadOnlyList<string> Removed, IReadOnlyList<string> Failed, IReadOnlyList<string> Left);

public sealed record LinuxUninstallLocations(string Home, string? ConfigHome = null, string? DataHome = null);

// What the disk says about a prefix before uninstall: whether it is there, what its marker is and says, whether it is
// itself a link, and whether a process is using it.
public sealed record LinuxPrefixObservation(bool Exists, bool MarkerExists, bool MarkerPlainFile, string? MarkerText,
    bool PrefixLink, bool InUse);

// Whether uninstall may offer to delete a prefix, and why not. Only a prefix this installer made (its marker names it) and
// that still contains this installation is offered; home, /, Steam's folder, Steam's compatibility data, a prefix that is
// itself a link, a marker that is a link or not a plain file, and a prefix in use are refused.
public sealed record LinuxPrefixOffer(string Prefix, bool Offered, string Reason);

// The paths HellForge and the removed shell installer put outside an installation on Linux, and the decisions that say
// whether they belong to this installation. The path checks work on paths that do not exist (links are resolved only where
// they do), so they can be tested without a real Steam or prefix; the plan and Remove read the disk and report every
// failure without stopping the other removals.
public static class LinuxUninstall
{
    public const string AppArmorProfile = "/etc/apparmor.d/hellforge-unshare";
    public const string AppArmorUnshare = "/usr/local/lib/hellforge/unshare";
    public const string AppArmorDirectory = "/usr/local/lib/hellforge";
    public const string OldConfigHeader = "# written by hellforge-linux-install.sh";
    public const string OldScriptHeader =
        "# hellforge-linux-install.sh: guided HellForge setup on Linux (Proton). Experimental helper.";
    public const string LauncherMenuEntryFile = "hellforge.desktop";
    public const string LauncherIconName = "hellforge";

    // XDG requires an absolute XDG_DATA_HOME; a relative one is ignored as if it were unset. The removed shell
    // installer's entry honored it, but the current app menu stays at ~/.local/share: docs and uninstall name that path.
    public static string DataHome(LinuxUninstallLocations locations) =>
        !string.IsNullOrWhiteSpace(locations.DataHome) && Path.IsPathRooted(locations.DataHome)
            ? locations.DataHome
            : Path.Combine(locations.Home, ".local", "share");

    public static string OldConfigPath(LinuxUninstallLocations locations) =>
        Path.Combine(string.IsNullOrWhiteSpace(locations.ConfigHome)
            ? Path.Combine(locations.Home, ".config") : locations.ConfigHome, "hellforge-linux", "config");

    public static string OldCommandPath(LinuxUninstallLocations locations) =>
        Path.Combine(locations.Home, ".local", "bin", "hellforge-linux");

    public static string OldMenuEntryPath(LinuxUninstallLocations locations) =>
        Path.Combine(DataHome(locations), "applications", "hellforge-linux.desktop");

    // The app-menu entry this installer writes, its icon, and the Exec= line both it and the Desktop file start the
    // launcher with. Both paths stay under the home even when XDG_DATA_HOME names another data folder.
    public static string LauncherMenuEntryPath(LinuxUninstallLocations locations) =>
        Path.Combine(locations.Home, ".local", "share", "applications", LauncherMenuEntryFile);

    public static string LauncherIconThemePath(LinuxUninstallLocations locations) =>
        Path.Combine(locations.Home, ".local", "share", "icons", "hicolor");

    public static string LauncherIconPath(LinuxUninstallLocations locations) =>
        Path.Combine(LauncherIconThemePath(locations), "512x512", "apps", LauncherIconName + ".png");

    public static string LauncherExecLine(string launcher)
    {
        static string Argument(string value) =>
            "\"" + value.Replace("\\", "\\\\").Replace("\"", "\\\"").Replace("$", "\\$").Replace("`", "\\`").Replace("%", "%%") + "\"";
        return "Exec=" + Argument(launcher);
    }

    // The .desktop file's content. The icon is the theme name setup installs to ~/.local/share/icons, so the menu finds it
    // without an installation path; no icon argument leaves the key out for an install whose icon is missing.
    public static string LauncherMenuEntry(string execLine, string? icon)
    {
        var entry = new StringBuilder("[Desktop Entry]\nType=Application\nName=HellForge\n")
            .Append("Comment=HellForge native Linux launcher\n").Append(execLine).Append('\n');
        if (icon != null) entry.Append("Icon=").Append(DesktopEntryValue(icon)).Append('\n');
        return entry.Append("Terminal=false\nCategories=Game;\n").ToString();
    }

    static string DesktopEntryValue(string value) => value
        .Replace("\\", "\\\\").Replace("\n", "\\n").Replace("\r", "\\r").Replace("\t", "\\t");

    // Which entry is this installation's: the same exact Exec= line uninstall removes, as the Desktop shortcut does.
    public static bool LauncherMenuEntryBelongs(string text, string execLine) =>
        Normalize(text).Split('\n').Any(line => line.TrimEnd() == execLine);

    // Setup writes only an absent entry or its own: another installation's entry is left, so a second setup cannot take
    // over the first installation's menu entry and uninstall it later. A link or unreadable file is also left.
    public static bool LauncherMenuEntryForeign(string path, string execLine)
    {
        if (!Exists(path)) return false;
        try
        {
            if (IsLink(path) || !File.Exists(path)) return true;
            return !LauncherMenuEntryBelongs(File.ReadAllText(path), execLine);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return true; }
    }

    // The old script's settings name the prefix it served; they are this installation's only when that is its prefix.
    // The prefix may have been saved as chosen, with a link above it (Fedora Atomic's /home -> /var/home), so both paths
    // are resolved before they are compared.
    public static bool OldConfigBelongs(string text, string prefix)
    {
        var config = Normalize(text);
        if (!config.Equals(OldConfigHeader, StringComparison.Ordinal) &&
            !config.StartsWith(OldConfigHeader + "\n", StringComparison.Ordinal)) return false;
        var line = config.Split('\n').FirstOrDefault(value => value.StartsWith("PFX=", StringComparison.Ordinal));
        if (line == null) return false;
        try
        {
            return LocalInstall.ResolveLinks(LocalInstall.FullPath(Unquote(line[4..])))
                .Equals(LocalInstall.ResolveLinks(LocalInstall.FullPath(prefix)), StringComparison.Ordinal);
        }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException) { return false; }
    }

    // The ~/.local/bin/hellforge-linux copy is the old script itself: its first two lines identify it.
    public static bool OldCommandBelongs(string text) =>
        Normalize(text).StartsWith("#!/usr/bin/env bash\n" + OldScriptHeader + "\n", StringComparison.Ordinal);

    // The old app-menu entry starts that command and carries the old script's name.
    public static bool OldMenuEntryBelongs(string text, string commandPath)
    {
        var menu = Normalize(text);
        var exec = "Exec=\"" + commandPath + "\" run";
        return menu.Contains("Name=HellForge (Linux)", StringComparison.Ordinal) &&
            menu.Split('\n').Any(line => line.TrimEnd() == exec);
    }

    public static IReadOnlyList<string> AppArmorPaths(bool profile, bool copy) =>
        [.. new[] { profile ? AppArmorProfile : null, copy ? AppArmorUnshare : null }.OfType<string>()];

    // Plain commands the player can paste after the installation is gone. The launcher cannot run sudo.
    public static IReadOnlyList<string> AppArmorCommands(bool profile, bool copy)
    {
        var commands = new List<string>();
        if (profile) commands.Add("sudo apparmor_parser -R " + AppArmorProfile + " 2>/dev/null || true");
        var paths = AppArmorPaths(profile, copy);
        if (paths.Count > 0) commands.Add("sudo rm -f -- " + string.Join(' ', paths));
        if (copy) commands.Add("sudo rmdir " + AppArmorDirectory + " 2>/dev/null || true");
        return commands;
    }

    // A prefix gets this marker only when the native installer made the folder (it did not exist, or was empty, before
    // InitializePrefix). The marker holds the prefix's full path, so uninstall can tell it is the same prefix and not one
    // HELLDIVERS 2 or the player chose.
    public const string PrefixMarkerFile = ".hellforge-created";

    public static bool PrefixWasCreated(bool existed, bool empty) => !existed || empty;

    public static string PrefixMarkerPath(string prefix) => Path.Combine(LocalInstall.FullPath(prefix), PrefixMarkerFile);

    public static string PrefixMarkerText(string prefix) => LocalInstall.FullPath(prefix);

    // A marker may name the prefix as it was chosen, with a link above it (Fedora Atomic's /home -> /var/home), so both
    // paths are resolved before they are compared.
    public static bool PrefixMarkerBelongs(string text, string prefix)
    {
        try
        {
            return LocalInstall.ResolveLinks(LocalInstall.FullPath(text.TrimEnd('\r', '\n')))
                .Equals(LocalInstall.ResolveLinks(LocalInstall.FullPath(prefix)), StringComparison.Ordinal);
        }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException) { return false; }
    }

    // The installation must be under <prefix>/pfx/drive_c: a marker alone must not let uninstall delete a prefix that no
    // longer holds the installation it was made for. Both paths are resolved because either may have been named through
    // a link above the prefix.
    public static bool PrefixContainsInstall(string prefix, string installRoot)
    {
        try
        {
            var driveC = Path.Combine(LocalInstall.ResolveLinks(LocalInstall.FullPath(prefix)), "pfx", "drive_c");
            return LocalInstall.Within(LocalInstall.ResolveLinks(LocalInstall.FullPath(installRoot)), driveC);
        }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException) { return false; }
    }

    // Paths that are never offered, even with a matching marker: the player's home, the filesystem root, Steam's folder and
    // Steam's compatibility data, where HELLDIVERS 2's own prefix lives. The compatdata check is by path component so it
    // also covers Steam libraries other than the one SteamLocator found. The paths are resolved so a link above them
    // (/home -> /var/home) does not hide a forbidden place.
    public static bool PrefixForbidden(string prefix, string home, string? steamRoot)
    {
        try
        {
            var path = LocalInstall.ResolveLinks(LocalInstall.FullPath(prefix));
            var pathRoot = Path.GetPathRoot(path);
            if (pathRoot != null && path.Equals(LocalInstall.FullPath(pathRoot), StringComparison.Ordinal)) return true;
            if (!string.IsNullOrWhiteSpace(home) &&
                path.Equals(LocalInstall.ResolveLinks(LocalInstall.FullPath(home)), StringComparison.Ordinal)) return true;
            if (UnderCompatData(path)) return true;
            if (string.IsNullOrWhiteSpace(steamRoot)) return false;
            return path.Equals(LocalInstall.ResolveLinks(LocalInstall.FullPath(steamRoot)), StringComparison.Ordinal);
        }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException) { return true; }
    }

    static bool UnderCompatData(string path)
    {
        var parts = path.Split(Path.DirectorySeparatorChar, StringSplitOptions.RemoveEmptyEntries);
        for (var index = 0; index + 1 < parts.Length; index++)
            if (parts[index].Equals("steamapps", StringComparison.OrdinalIgnoreCase) &&
                parts[index + 1].Equals("compatdata", StringComparison.OrdinalIgnoreCase)) return true;
        return false;
    }

    // The decision works from an observation record, so tests can build one directly; the path checks resolve links on
    // disk where a path exists. A link anywhere inside the prefix does not refuse it: the uninstall helper deletes the
    // prefix with rm -rf --one-file-system, which removes a link without following it. A link above the prefix is
    // resolved before the offer (Fedora Atomic's /home -> /var/home), so only the prefix's own last component may not be
    // a link.
    public static LinuxPrefixOffer DecidePrefixOffer(string prefix, string installRoot, string home, string? steamRoot,
        LinuxPrefixObservation observation)
    {
        if (PrefixForbidden(prefix, home, steamRoot))
            return new(prefix, false, "it is the home folder, the filesystem root, Steam's folder or under Steam's compatibility data");
        if (!observation.Exists) return new(prefix, false, "the prefix folder does not exist");
        if (observation.PrefixLink) return new(prefix, false, "it is a link");
        if (!observation.MarkerExists)
            return new(prefix, false, "it has no HellForge marker (prefixes made by earlier HellForge versions have none)");
        if (!observation.MarkerPlainFile) return new(prefix, false, "its HellForge marker is not a plain file");
        if (observation.MarkerText == null) return new(prefix, false, "its HellForge marker could not be read");
        if (!PrefixMarkerBelongs(observation.MarkerText, prefix))
            return new(prefix, false, "its HellForge marker names another prefix");
        if (!PrefixContainsInstall(prefix, installRoot))
            return new(prefix, false, "it does not contain this installation");
        if (observation.InUse)
            return new(prefix, false, "a process is using it (WINEPREFIX points at its pfx folder, or its executable or working folder is inside it)");
        return new(prefix, true, "");
    }

    // Reads the disk and decides whether the confirmation may offer the prefix. The caller repeats this after the player
    // confirms, because a process can start or the marker can change in between.
    public static LinuxPrefixOffer CheckPrefixDeletion(InstallLayout install, string prefix,
        LinuxUninstallLocations locations, string? steamRoot)
    {
        // The prefix is protected: a link above it is resolved, but the prefix itself may not be a link.
        var configured = LocalInstall.FullPath(prefix);
        prefix = LocalInstall.ResolveParentLinks(configured);
        var markerPath = PrefixMarkerPath(prefix);
        var exists = Directory.Exists(prefix) || File.Exists(prefix);
        var prefixLink = IsLink(configured);
        var markerExists = Exists(markerPath);
        var markerPlain = false;
        string? markerText = null;
        if (markerExists && !IsLink(markerPath))
        {
            try
            {
                var marker = LocalInstall.NoLinks(markerPath, prefix);
                if (File.Exists(marker)) { markerText = File.ReadAllText(marker); markerPlain = true; }
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { }
        }
        var candidate = exists && !prefixLink && markerExists && markerPlain && markerText != null &&
            PrefixMarkerBelongs(markerText, prefix) && PrefixContainsInstall(prefix, install.Root) &&
            !PrefixForbidden(prefix, locations.Home, steamRoot);
        // Check both names: WINEPREFIX may hold the path as chosen, while /proc reports the resolved executable and folder.
        var inUse = candidate && (LinuxInstallProcesses.RunningInPrefix(configured).Count > 0 ||
            (!configured.Equals(prefix, StringComparison.Ordinal) &&
             LinuxInstallProcesses.RunningInPrefix(prefix).Count > 0));
        return DecidePrefixOffer(prefix, install.Root, locations.Home, steamRoot,
            new(exists, markerExists, markerPlain, markerText, prefixLink, inUse));
    }

    // Writes the marker only for a prefix this installer made; an existing non-empty folder (a shared or HELLDIVERS 2
    // prefix) never gets one.
    public static bool WritePrefixMarker(string prefix, bool existed, bool empty)
    {
        if (!PrefixWasCreated(existed, empty)) return false;
        File.WriteAllText(PrefixMarkerPath(prefix), PrefixMarkerText(prefix) + "\n");
        return true;
    }

    // Steam's state files are named state_<app>_<something>.patch (the old script's state_553850_*.patch).
    public static bool StatePatchName(string path, string appId)
    {
        var name = Path.GetFileName(path);
        return name.StartsWith("state_" + appId + "_", StringComparison.Ordinal) &&
            name.EndsWith(".patch", StringComparison.Ordinal);
    }

    // A removal stays inside the Steam folder it was found in.
    public static bool Within(string root, string path)
    {
        try { return LocalInstall.Within(path, root); }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or IOException) { return false; }
    }

    public static bool Exists(string path)
    {
        try { File.GetAttributes(path); return true; }
        catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException or IOException or UnauthorizedAccessException) { return false; }
    }

    // Builds the list the confirmation shows and the removal uses. A path that is a link, is outside its folder, or cannot
    // be read is left and named, not followed. Steam is searched only in its five content folders and its steamapps trees.
    // Its download and state files are removed only when removeSteam is set, the separate box on the confirmation.
    public static LinuxUninstallPlan Plan(InstallLayout install, SupportedBuild build, LinuxUninstallLocations locations,
        string? steamRoot, string logPath, bool removeSteam = false)
    {
        var left = new List<string>();
        var prefix = Prefix(install.Root, left);
        var oldScript = OldScriptFiles(prefix, locations, left);
        var launcherFiles = LauncherMenuFiles(install, locations, left);
        var launcherIcon = LauncherIconFile(install, locations, launcherFiles.Count > 0, left);
        var steam = SteamFiles(steamRoot, build, left);
        var profile = Exists(AppArmorProfile);
        var copy = Exists(AppArmorUnshare);
        return new(install.Root, prefix, steam, oldScript, left, AppArmorPaths(profile, copy),
            AppArmorCommands(profile, copy), logPath)
        {
            RemoveSteam = removeSteam,
            LauncherFiles = launcherFiles,
            LauncherIcon = launcherIcon,
            PrefixDeletion = prefix == null ? null : CheckPrefixDeletion(install, prefix, locations, steamRoot)
        };
    }

    // The app-menu entry belongs to this installation only when it still has the same exact Exec= line as the Desktop
    // shortcut. A changed entry, a link or a file that cannot be read is left and named.
    static IReadOnlyList<LinuxUninstallItem> LauncherMenuFiles(InstallLayout install, LinuxUninstallLocations locations,
        List<string> left)
    {
        var path = LauncherMenuEntryPath(locations);
        var entry = ReadOldFile(path, left);
        if (entry == null) return [];
        var launcher = LocalInstall.FullPath(Path.Combine(install.App, "launcher-linux", "HellForge.Launcher"));
        if (!LauncherMenuEntryBelongs(entry.Text, LauncherExecLine(launcher)))
        {
            left.Add($"{path} (changed; left)");
            return [];
        }
        return [FileItem(entry, "app-menu entry")];
    }

    // The icon is removed only by the installation whose entry is removed, so a second installation's uninstall cannot
    // take away the icon the first one's menu entry uses. Its bytes must still match the installation's copy.
    static LinuxUninstallItem? LauncherIconFile(InstallLayout install, LinuxUninstallLocations locations, bool ownEntry,
        List<string> left)
    {
        if (!ownEntry) return null;
        var path = LauncherIconPath(locations);
        if (!Exists(path)) return null;
        try
        {
            path = LocalInstall.NoLinks(path, path);
            if (!File.Exists(path)) { left.Add($"{path} (not a regular file)"); return null; }
            var source = Path.Combine(install.App, "launcher-linux", "hellforge-icon.png");
            if (!File.Exists(source))
            {
                left.Add($"{path} (left: the installation's icon is missing)");
                return null;
            }
            var bytes = File.ReadAllBytes(path);
            if (!bytes.AsSpan().SequenceEqual(File.ReadAllBytes(source)))
            {
                left.Add($"{path} (changed; left)");
                return null;
            }
            return new(path, LinuxUninstallKind.File, "app-menu icon", null, Convert.ToHexString(SHA256.HashData(bytes)));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            left.Add($"{path} ({error.Message})");
            return null;
        }
    }

    // Removes the plan's state patches, old-script files and the current app-menu entry and icon, then Steam's depot
    // folders through SteamDepotDownload when the Steam box was ticked. Every item is attempted: a failure is added to
    // Failed and the rest still run.
    public static LinuxUninstallResult Remove(LinuxUninstallPlan plan)
    {
        var removed = new List<string>();
        var failed = new List<string>();
        var left = new List<string>();
        if (plan.Steam is { } steam)
        {
            if (plan.RemoveSteam) RemoveSteamFiles(steam, removed, failed, left);
            else NoteSteamLeft(steam, left);
        }
        foreach (var item in plan.OldScript) RemoveItem(item, removed, failed, left);
        foreach (var item in plan.LauncherFiles) RemoveItem(item, removed, failed, left);
        if (plan.LauncherIcon is { } icon) RemoveItem(icon, removed, failed, left);
        return new(removed, failed, left);
    }

    // The Steam box was ticked: patches first so the app folder can become empty and SteamDepotDownload.Delete can remove
    // it too.
    static void RemoveSteamFiles(LinuxUninstallSteam steam, List<string> removed, List<string> failed, List<string> left)
    {
        foreach (var patch in steam.Patches) RemoveItem(patch, removed, failed, left);
        try
        {
            SteamDepotDownload.Delete(steam.Root, steam.Build,
                (path, error) => failed.Add($"{path}: {error.Message}"), removed.Add);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            failed.Add($"{steam.Root}: {error.Message}");
        }
        foreach (var folder in steam.AppFolders)
            if (Directory.Exists(folder.Path)) left.Add($"{folder.Path} (not removed: it is not empty)");
    }

    // The Steam box was off, so its exact paths stay. The removal log names them rather than claiming they were removed.
    static void NoteSteamLeft(LinuxUninstallSteam steam, List<string> left)
    {
        foreach (var item in steam.Depots.Concat(steam.AppFolders).Concat(steam.Patches))
            left.Add($"{item.Path} (left: the Steam download box is not ticked)");
    }

    static string? Prefix(string root, List<string> left)
    {
        try { return WinePath.PrefixFromInstallRoot(root); }
        catch (Exception error) when (error is InvalidOperationException or ArgumentException or NotSupportedException or IOException)
        {
            left.Add($"{root} ({error.Message})");
            return null;
        }
    }

    static IReadOnlyList<LinuxUninstallItem> OldScriptFiles(string? prefix, LinuxUninstallLocations locations, List<string> left)
    {
        var items = new List<LinuxUninstallItem>();
        var configPath = OldConfigPath(locations);
        var config = ReadOldFile(configPath, left);
        var configMatches = config != null && prefix != null && OldConfigBelongs(config.Text, prefix);
        var configReason = configMatches ? null
            : config != null ? "saved settings name another prefix"
            : Exists(configPath) ? "saved settings could not be read"
            : "no saved settings prove they belong to this installation";
        if (configMatches) items.Add(FileItem(config!, "saved settings"));
        else if (config != null) left.Add($"{configPath} (saved settings name another prefix)");
        AddOldCommand(locations, configReason, items, left);
        AddOldMenu(locations, configReason, items, left);
        return items;
    }

    static void AddOldCommand(LinuxUninstallLocations locations, string? configReason,
        List<LinuxUninstallItem> items, List<string> left)
    {
        var commandPath = OldCommandPath(locations);
        var command = ReadOldFile(commandPath, left);
        if (command == null) return;
        if (!OldCommandBelongs(command.Text)) left.Add($"{commandPath} (not the removed installer's command)");
        else if (configReason != null) left.Add($"{commandPath} (left: {configReason})");
        else items.Add(FileItem(command, "command"));
    }

    static void AddOldMenu(LinuxUninstallLocations locations, string? configReason,
        List<LinuxUninstallItem> items, List<string> left)
    {
        var commandPath = OldCommandPath(locations);
        var menuPath = OldMenuEntryPath(locations);
        var menu = ReadOldFile(menuPath, left);
        if (menu == null) return;
        if (!OldMenuEntryBelongs(menu.Text, commandPath)) left.Add($"{menuPath} (not the removed installer's app-menu entry)");
        else if (configReason != null) left.Add($"{menuPath} (left: {configReason})");
        else items.Add(FileItem(menu, "app-menu entry"));
    }

    sealed record SteamScan(SupportedBuild Build, string Root, List<LinuxUninstallItem> Depots,
        List<LinuxUninstallItem> AppFolders, List<LinuxUninstallItem> Patches, HashSet<string> Seen, List<string> Left);

    static LinuxUninstallSteam? SteamFiles(string? steamRoot, SupportedBuild build, List<string> left)
    {
        if (steamRoot == null) return null;
        if (!TryReadable(steamRoot, left, out steamRoot)) return new(build, steamRoot, [], [], []);
        var scan = new SteamScan(build, steamRoot, [], [], [], new(StringComparer.Ordinal), left);

        var apps = SteamDepotDownload.ContentFolders(steamRoot, build);
        // Only the depot download's own place: the state files in content/app_<app> and directly next to it. Steam's own
        // update/download state elsewhere under steamapps belongs to the installed game and is left alone.
        foreach (var app in apps)
            if (ScanApp(app, scan)) AddPatches(Path.GetDirectoryName(app)!, scan);
        return new(build, steamRoot, scan.Depots, scan.AppFolders, scan.Patches);
    }

    static bool ScanApp(string app, SteamScan scan)
    {
        if (!Exists(app)) return false;
        if (!Within(scan.Root, app) || IsLink(app))
        {
            scan.Left.Add($"{app} (link or outside Steam; not followed)");
            return false;
        }
        var planned = new HashSet<string>(StringComparer.Ordinal);
        foreach (var depot in scan.Build.Depots)
        {
            var folder = Path.Combine(app, "depot_" + depot.Id);
            if (!Directory.Exists(folder)) continue;
            if (!Within(scan.Root, folder) || IsLink(folder))
            {
                scan.Left.Add($"{folder} (link or outside Steam; not followed)");
                continue;
            }
            scan.Depots.Add(new(folder, LinuxUninstallKind.Directory, "depot download", scan.Root));
            planned.Add(LocalInstall.FullPath(folder));
        }
        AddPatches(app, scan);
        planned.UnionWith(scan.Patches.Where(patch => Within(app, patch.Path))
            .Select(patch => LocalInstall.FullPath(patch.Path)));
        try
        {
            if (!Directory.EnumerateFileSystemEntries(app).Any(entry => !planned.Contains(LocalInstall.FullPath(entry))))
                scan.AppFolders.Add(new(app, LinuxUninstallKind.EmptyDirectory, "empty download folder", scan.Root));
            else
                scan.Left.Add($"{app} (other files; only the supported build's download is removed)");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            scan.Left.Add($"{app} (could not read: {error.Message})");
        }
        return true;
    }

    static void AddPatches(string folder, SteamScan scan)
    {
        try
        {
            foreach (var path in Directory.EnumerateFiles(folder, "state_*.patch", SearchOption.TopDirectoryOnly))
                AddPatch(path, scan);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            scan.Left.Add($"{folder} (could not read: {error.Message})");
        }
    }

    static void AddPatch(string path, SteamScan scan)
    {
        if (!StatePatchName(path, scan.Build.AppId)) return;
        if (!Within(scan.Root, path) || IsLink(path))
        {
            scan.Left.Add($"{path} (link or outside Steam; not followed)");
            return;
        }
        if (scan.Seen.Add(LocalInstall.FullPath(path)))
            scan.Patches.Add(new(path, LinuxUninstallKind.File, "download state file", scan.Root));
    }

    static bool TryReadable(string path, List<string> left, out string resolved)
    {
        resolved = path;
        try
        {
            resolved = LocalInstall.ResolveLinks(path);
            LocalInstall.NoLinks(resolved, resolved);
            return true;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            left.Add($"{path} ({error.Message})");
            return false;
        }
    }

    public static bool IsLink(string path)
    {
        try { return (File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0; }
        catch (Exception error) when (error is FileNotFoundException or DirectoryNotFoundException or IOException or UnauthorizedAccessException) { return false; }
    }

    static LinuxUninstallItem FileItem(OldFile file, string description) =>
        new(file.Path, LinuxUninstallKind.File, description, null, Convert.ToHexString(SHA256.HashData(file.Bytes)));

    // A file whose content was identified and whose bytes are hashed; removal refuses it if it changed since the plan.
    sealed record OldFile(string Path, byte[] Bytes, string Text);

    static OldFile? ReadOldFile(string path, List<string> left)
    {
        if (!Exists(path)) return null;
        try
        {
            path = LocalInstall.NoLinks(path, path);
            if (!File.Exists(path)) { left.Add($"{path} (not a regular file)"); return null; }
            var bytes = File.ReadAllBytes(path);
            return new(path, bytes, Encoding.UTF8.GetString(bytes));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            left.Add($"{path} ({error.Message})");
            return null;
        }
    }

    static void RemoveItem(LinuxUninstallItem item, List<string> removed, List<string> failed, List<string> left)
    {
        try
        {
            if (item.Root != null && !Within(item.Root, item.Path))
                throw new InvalidDataException("It is outside " + item.Root + ".");
            var path = LocalInstall.NoLinks(item.Path, item.Root ?? item.Path);
            if (!Exists(path)) return;
            if (item.Sha256 is { } expected &&
                !Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).Equals(expected, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("It changed since the confirmation.");
            switch (item.Kind)
            {
                case LinuxUninstallKind.File:
                    File.Delete(path);
                    if (Exists(path)) throw new IOException("The file is still there.");
                    removed.Add(path);
                    break;
                case LinuxUninstallKind.Directory:
                    // Only the folder's own path is checked: the folder is deleted, not copied or read through, and
                    // Directory.Delete(recursive: true) on Linux unlinks a link inside it without following it.
                    Directory.Delete(path, recursive: true);
                    if (Directory.Exists(path)) throw new IOException("The folder is still there.");
                    removed.Add(path);
                    break;
                case LinuxUninstallKind.EmptyDirectory:
                    if (Directory.EnumerateFileSystemEntries(path).Any()) { left.Add($"{path} (not empty)"); return; }
                    Directory.Delete(path);
                    removed.Add(path);
                    break;
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException or NotSupportedException)
        {
            failed.Add($"{item.Path}: {error.Message}");
        }
    }

    static string Normalize(string text) => text.Replace("\r\n", "\n", StringComparison.Ordinal);

    // Bash printf %q writes a bare word, '...' or $'...'; paths are ordinary text, so these escapes cover them.
    static string Unquote(string value)
    {
        value = value.Trim();
        if (value.Length >= 2 && value[0] == '\'' && value[^1] == '\'') return value[1..^1];
        if (value.StartsWith("$'", StringComparison.Ordinal) && value.EndsWith('\'')) return Unescape(value[2..^1]);
        if (value.Length >= 2 && value[0] == '"' && value[^1] == '"') return Unescape(value[1..^1]);
        return Unescape(value);
    }

    static string Unescape(string text)
    {
        var result = new StringBuilder(text.Length);
        for (var i = 0; i < text.Length; i++)
        {
            if (text[i] != '\\' || i + 1 >= text.Length) { result.Append(text[i]); continue; }
            i++;
            result.Append(text[i] switch
            {
                'n' => '\n',
                'r' => '\r',
                't' => '\t',
                '\\' => '\\',
                '\'' => '\'',
                '"' => '"',
                ' ' => ' ',
                _ => '\\'
            });
            if (text[i] is not ('n' or 'r' or 't' or '\\' or '\'' or '"' or ' ')) result.Append(text[i]);
        }
        return result.ToString();
    }
}
