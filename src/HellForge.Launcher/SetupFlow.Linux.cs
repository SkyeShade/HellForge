using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.Versioning;
using Avalonia.Platform.Storage;
using HellForge.Core;

namespace HellForge.Launcher;

// The Linux setup page's first decision: restore a force-ended session's stand-ins, then choose between ready, a repair
// with the first bad file, and first setup.
public partial class MainWindow
{
    void InitializeLinuxSetup(InstallLayout install)
    {
        InstallCard.IsVisible = true;
        string? recoveryError = null;
        try { SdkShimRecovery.Recover(install); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException) { recoveryError = error.Message; }
        var problem = SupportedBuild.Current.FirstCompletenessProblem(install.Game);
        var complete = problem == null;
        InstallText.Text = complete
            ? $"{Privacy.Scrub(install.Root)}  ·  HELLDIVERS 2 build {SupportedBuild.Current.BuildId}. Native setup and repair are available."
            : $"{Privacy.Scrub(install.Root)}  ·  Complete setup natively with Steam for Linux.";
        UninstallButton.IsVisible = true;
        UninstallConfirmButton.Content = "Uninstall this installation";
        UninstallDescription.Text = "Uninstall removes this HellForge installation, its desktop and app-menu shortcuts and the removed shell installer's leftovers when they are found, after the launcher closes. The Proton prefix is left unless this installer made it, in which case the confirmation also offers to delete it. Steam's depot download is a separate choice, off by default. Steam, your game and your Proton versions are left intact.";
        DesktopShortcutBox.IsVisible = StartMenuShortcutBox.IsVisible = ImportBox.IsVisible = false;
        SetupIntro.Text = "Choose a Proton version first. Setup finds the supported game files, confirms Steam ownership, then copies the game if needed and checks the Linux network namespace.";
        if (!complete) EnterSetupFor(install, problem!, recoveryError);
    }

    // The Proton chooser's Other... entry: ProtonPicker asks for and validates the script, adds it to the list and shows
    // it; this records the setup page's selection and puts the previous one back when the picker is cancelled or refused.
    async Task ProtonChoiceChanged()
    {
        if (applyingProtons || ProtonCombo.SelectedItem is not ProtonVersion selected) return;
        if (selected.ScriptPath.Length > 0)
        {
            lastProton = selected;
            return;
        }
        applyingProtons = true;
        try
        {
            var picked = await ProtonPicker.PickAndShow(this, ProtonCombo, protonVersions, proton => proton,
                problem => ProtonChoiceHint.Text = problem);
            if (picked is not { } result)
            {
                ProtonCombo.SelectedItem = lastProton;
                return;
            }
            protonVersions = result.Versions;
            var proton = protonVersions[result.Selected];
            lastProton = proton;
            ProtonChoiceHint.Text = ProtonPicker.Using(proton);
            SetupStartButton.IsEnabled = protonVersions.Count > 0;
        }
        finally { applyingProtons = false; }
    }

    // Steam was not found in its usual folders: ask for the folder that holds steamapps, check it and save it in the
    // installation so sessions and external launches use it too. Null when the player closes the picker.
    async Task<string?> ChooseSteamFolder(InstallLayout install)
    {
        var folders = await StorageProvider.OpenFolderPickerAsync(new FolderPickerOpenOptions
        {
            Title = Translation.T("Choose Steam's folder (the one that holds steamapps)"),
            AllowMultiple = false
        });
        var chosen = folders.Select(folder => folder.Path.LocalPath).FirstOrDefault();
        if (chosen == null) return null;
        if (SteamLocator.SteamFolderProblem(chosen) is { } problem) throw new SetupStopped(problem);
        var steamRoot = SteamLocator.SteamFolder(chosen);
        SteamLocator.SaveSteamSelection(install, steamRoot);
        return steamRoot;
    }

    // Setup is done: the highlighted button on the right always moves forward, which here is Continue. Checking again
    // stays available under Settings > Installation.
    void ReadyToPlay(InstallLayout install)
    {
        SetupReceipt.Write(install);
        SetupTitle.Text = "Ready to play";
        SetupStartButton.IsVisible = false;
        SetupBackButton.Content = "Continue";
        SetBackButtonPrimary(true);
        SetupBackButton.IsVisible = true;
        Nav.IsVisible = true;
    }

    // The Desktop shortcut, then the same entry in ~/.local/share/applications for the desktop's app menu, with its
    // icon installed to ~/.local/share/icons. A failure is logged and setup still finishes: the Desktop file alone is
    // enough to start HellForge.
    void CreateLinuxDesktopShortcut(InstallLayout install)
    {
        if (!OperatingSystem.IsLinux()) throw new PlatformNotSupportedException("Linux desktop shortcuts are only supported on Linux.");
        var launcher = Path.Combine(install.App, "launcher-linux", "HellForge.Launcher");
        if (!File.Exists(launcher)) throw new SetupStopped("The native Linux launcher is missing: " + launcher);
        var executable = LocalInstall.FullPath(launcher);
        if (executable.Contains('\n') || executable.Contains('\r'))
        {
            Append("Could not create the desktop shortcut: the launcher path cannot be represented.", Red);
            SetRow(SetupStep.Shortcuts, false, "Desktop shortcut skipped; see the log.");
            return;
        }
        var icon = Path.Combine(install.App, "launcher-linux", "hellforge-icon.png");
        var hasIcon = File.Exists(icon);
        var execLine = LinuxUninstall.LauncherExecLine(executable);
        var entry = LinuxUninstall.LauncherMenuEntry(execLine, hasIcon ? LinuxUninstall.LauncherIconName : null);
        var made = CreateLinuxDesktopEntry(entry);
        CreateLinuxAppMenuEntry(install, entry, execLine, hasIcon);
        SetRow(SetupStep.Shortcuts, made, made
            ? "Desktop shortcut created. Your desktop may ask you to allow launching it."
            : "Desktop shortcut skipped; see the log.");
    }

    [SupportedOSPlatform("linux")]
    bool CreateLinuxDesktopEntry(string entry)
    {
        try
        {
            var shortcut = LinuxDesktopShortcutPath();
            Directory.CreateDirectory(Path.GetDirectoryName(shortcut)!);
            WriteDesktopEntry(shortcut, entry);
            return true;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            // The installation works without a shortcut; the app-menu entry below may still be written.
            Append("Could not create the desktop shortcut: " + error.Message, Red);
            return false;
        }
    }

    [SupportedOSPlatform("linux")]
    void CreateLinuxAppMenuEntry(InstallLayout install, string entry, string execLine, bool hasIcon)
    {
        var locations = UninstallLocations();
        var path = LinuxUninstall.LauncherMenuEntryPath(locations);
        if (LinuxUninstall.LauncherMenuEntryForeign(path, execLine))
        {
            Append("Left the app-menu entry at " + path + " because it starts another installation.", Orange);
            return;
        }
        var applications = Path.GetDirectoryName(path)!;
        try
        {
            Directory.CreateDirectory(applications);
            WriteDesktopEntry(path, entry);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            Append("Could not add the app-menu entry: " + error.Message, Orange);
            return;
        }
        try { UpdateDesktopDatabase(applications); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or Win32Exception
            or InvalidOperationException or NotSupportedException)
        {
            // The entry was written; only the optional menu index could not be refreshed.
            Append("Could not update the desktop database: " + error.Message, Orange);
        }
        if (!hasIcon) return;
        try { InstallLinuxAppMenuIcon(install, LinuxUninstall.LauncherIconPath(locations)); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            Append("Could not install the app-menu icon: " + error.Message, Orange);
            return;
        }
        try { UpdateIconCache(LinuxUninstall.LauncherIconThemePath(locations)); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or Win32Exception
            or InvalidOperationException or NotSupportedException)
        {
            // The icon is in place; only the optional theme cache could not be refreshed.
            Append("Could not update the icon cache: " + error.Message, Orange);
        }
    }

    // The icon goes into the user's hicolor theme, where the entry's Icon=hellforge name resolves. Setup leaves the
    // installation's copy as the source, so uninstall can check the installed icon still matches it.
    [SupportedOSPlatform("linux")]
    static void InstallLinuxAppMenuIcon(InstallLayout install, string destination)
    {
        try
        {
            if ((File.GetAttributes(destination) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("The app-menu icon path is a link; remove it and run setup again.");
        }
        catch (FileNotFoundException) { }
        catch (DirectoryNotFoundException) { }
        Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
        File.Copy(Path.Combine(install.App, "launcher-linux", "hellforge-icon.png"), destination, overwrite: true);
        File.SetUnixFileMode(destination, UnixFileMode.UserRead | UnixFileMode.UserWrite |
            UnixFileMode.GroupRead | UnixFileMode.OtherRead);
    }

    [SupportedOSPlatform("linux")]
    static void WriteDesktopEntry(string path, string text)
    {
        try
        {
            if ((File.GetAttributes(path) & FileAttributes.ReparsePoint) != 0)
                throw new IOException("The desktop entry path is a link; remove it and run setup again.");
        }
        catch (FileNotFoundException) { }
        catch (DirectoryNotFoundException) { }
        File.WriteAllText(path, text);
        File.SetUnixFileMode(path, UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute |
            UnixFileMode.GroupRead | UnixFileMode.GroupExecute | UnixFileMode.OtherRead | UnixFileMode.OtherExecute);
    }

    // update-desktop-database is optional (desktop-file-utils); a missing program also leaves a usable entry.
    static void UpdateDesktopDatabase(string applications)
    {
        var start = new ProcessStartInfo("update-desktop-database")
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            WorkingDirectory = Path.GetTempPath()
        };
        start.ArgumentList.Add(applications);
        using var process = Process.Start(start) ?? throw new InvalidOperationException("update-desktop-database did not start.");
        if (!process.WaitForExit(5000)) process.Kill();
    }

    // gtk-update-icon-cache is optional too. The user's hicolor folder usually has no index.theme, so the cache is built
    // without one; a desktop without the program still reads the theme's folders directly.
    static void UpdateIconCache(string theme)
    {
        var start = new ProcessStartInfo("gtk-update-icon-cache")
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            WorkingDirectory = Path.GetTempPath()
        };
        start.ArgumentList.Add("--force");
        start.ArgumentList.Add("--ignore-theme-index");
        start.ArgumentList.Add("--quiet");
        start.ArgumentList.Add(theme);
        using var process = Process.Start(start) ?? throw new InvalidOperationException("gtk-update-icon-cache did not start.");
        if (!process.WaitForExit(5000)) process.Kill();
    }
}
