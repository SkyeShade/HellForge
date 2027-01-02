# Troubleshooting

<!-- diataxis: how-to -->

For players: problems people hit when setting up or playing HellForge, the message HellForge shows for each, and what
to do. The launcher's messages are quoted as it shows them. If your problem is not here, [collect the logs](#collecting-logs)
and [ask](#where-to-ask).

- [Steam](#steam)
- [Setup](#setup): the folder, the supported build, the Steam download, languages other than English, the network block
- [Antivirus](#antivirus)
- [Sessions that fail](#sessions-that-fail)
- [In the game](#in-the-game): blank Armory icons
- [Playing with friends](#playing-with-friends)
- [Collecting logs](#collecting-logs) · [Where to ask](#where-to-ask)

## Steam

### The normal game cannot connect after Sync Inventory on Windows

Close HELLDIVERS 2 and let any sync finish. In HellForge, choose **Play > Clean up** or **Profile > Account sync >
Clean up** and accept the Windows prompt. Then start the game from Steam.

If you see `Error:7, Status:-1`, check for an interrupted sync. The error alone does not identify the cause.
Sync Inventory temporarily points the game's server name at your PC. Installing HellForge or playing offline does
not add this entry. If the PC loses power during a sync, the entry can outlive the capture.

If you already deleted HellForge, you can remove its redirect without reinstalling.

1. With the game and sync closed, run Notepad as administrator. Open `%SystemRoot%\System32\drivers\etc\hosts`
   with **All files** selected. The file is called `hosts` with no extension.
2. Find the following pair. The comment may end in `was-read-only`, `was-missing` or `no-final-newline`.
   If the pair is absent, leave the file alone.

   ```text
   # HellForge-CaptureProxy
   127.0.0.1 api.live.prod.thehelldiversgame.com
   ```

3. Remove only those two lines. Save the file, run `ipconfig /flushdns` in an administrator terminal and
   reopen the game from Steam.

Editing the file only removes the redirect. HellForge's **Clean up** also removes the temporary sync certificate.
Windows uninstall checks for both before deleting HellForge. If cleanup fails, keep the installation and
[collect the logs](#collecting-logs).

### Steam must be running and signed in

Start Steam, sign in to the account that owns the game, and try again. The launcher's idle line is a reminder: "Ready.
Steam must be running and signed in."

When the check fails:

- setup says "The ownership check did not pass: ... Make sure Steam is running and signed in, then start setup again"
- a session fails with "Steam ownership was not confirmed: ..." followed by the reason

HellForge keeps the game's Steam ownership check. It runs at setup, and before a launch unless a check passed within the
last 7 days for all of these:

- the same installation
- the same Steam account (the one signed in now)
- the same game build

Another account, Steam signed out, a new game build or an older check runs it again. Either way Steam must be running
and signed in to an account that owns HELLDIVERS 2 or has it through Steam Family Sharing. A failed check is never
reused.

The last passed check is kept in the installation's `temp\steam-ownership.json`, sealed for your Windows account.
Deleting it, `HellForge.Cli play --full-ownership-check yes` or Settings > Installation's check and repair makes
HellForge ask Steam again.

### "Steam is not installed on this PC"

Setup found no Steam installation. Install Steam and HELLDIVERS 2, then start setup again.

## Setup

### Setup will not install into the folder

`HellForge-Setup.exe` checks the folder before it installs:

| Message | What to do |
|---|---|
| "Pick a folder outside Steam's steamapps folder." | Choose a folder that is not inside a Steam library. |
| "This folder is inside OneDrive or a linked folder, which HellForge cannot use (and OneDrive would upload about 24 GB of game files)." | Choose a folder outside OneDrive, such as `%USERPROFILE%\HellForge`. |
| "This folder is not empty. Pick a new or empty folder." | Choose a new or empty folder. A folder that already holds a HellForge installation is fine: setup updates it. |
| "Drive ... has ... GB free; the game copy needs about 25 GB." | A warning, not a refusal. Free up space or pick another drive. |
| "Close HellForge (launcher and any session) first." | Close the launcher and any running session, then press Install or Update again. |

Windows SmartScreen may warn that `HellForge-Setup.exe` is unrecognised. It is not code-signed; choose More info > Run
anyway.

On Linux, the graphical installer asks for a Proton prefix instead of an installation folder; see
[linux.md](linux.md#setting-it-up). It refuses a prefix inside a `steamapps` folder. A launcher that says "HellForge
cannot run from inside Steam's steamapps folder" was unpacked into one: run the installer again with a prefix folder
outside `steamapps`, then delete the copy the message names.

### Going back to an earlier version did not happen

The launcher says why under the version dropdown, and `logs\versions.log` has a line for each keep and switch:

| Message | What to do |
|---|---|
| "Close these first: ..." or "Close these to switch versions: ..." | Close the game, any session, and HellForge programs started from the installation ("another HellForge window", an external launcher's session). Then pick the version again. |
| "... can't be played from this launcher" | The launcher plays HellForge 0.3.0-beta, 0.4.0-beta and builds of its own version. Use an older version's own Setup for anything else. |
| "... plays HELLDIVERS 2 build ..." | That version was made for another game build than this installation's copy. |
| "... could not be swapped in (...). Nothing changed" | A file was in use, often by an antivirus scan or an Explorer window in `app\`. Close it and try again. |
| "... and putting ... back failed too" | Close every program that may hold the installation's files, then pick the version again or run `HellForge-Setup.exe` over the installation. Either finishes putting it back. |
| "The version before this update was not kept: only ... GB is free" | The update needed room it didn't have. Free space; the next update keeps the version it replaces. |

If `HellForge.exe` says the launcher is missing after a switch was cut short (the PC lost power), run
`HellForge-Setup.exe` over the installation: it puts the switch back before it updates.

With no launcher open, run the newest `HellForge-Setup.exe` (a copy is in the installation's `installer\` folder) and
press Switch to `<version>`. An installation an earlier HellForge left on an older version's launcher (the 0.5.0 test
builds switched the whole app) gets its newest launcher back that way, or at the next update.

### "This PC runs Windows 10 version ..." (Setup or the launcher closes as it starts)

Setup checks this first and names your Windows. Update to Windows 10 version 22H2 or Windows 11 in Settings > Update &
Security > Windows Update (on 22H2, install the latest updates), then run Setup again. Run `winver` to see your version
and build.

HellForge's programs are built on .NET 10, which uses the processor's hardware stack protection (Intel 11th generation
and AMD Ryzen 5000 and later). Windows 10 needs Microsoft's fixes for it from October 2024 or later. Without them every
HellForge program closes as soon as it starts, and the Application event log shows ".NET Runtime" and "Application
Error" entries with 0x80131506. Windows 10 2004, 20H2 and 21H1 never got those fixes.

### Setup cannot find the supported build

Each HellForge release runs one HELLDIVERS 2 build (Steam build 25480438). When Steam has another build, or no
HELLDIVERS 2, setup gets the supported build from Steam for your account.

The wizard shows a card headed Get the supported build from Steam. It opens on the QR code; Choose another way shows
all three ways, and every way has it:

- **Scan a QR code with your phone** (the default): scan the code with the Steam app on your phone (the Steam Guard
  shield, then the QR code scanner) and approve the sign-in in the app. Setup then downloads what your Steam install
  does not have and copies the rest from it. HellForge never sees your password.
- **No phone: sign in with SteamCMD:** type your Steam account name (the name you sign in with) and press Start SteamCMD.
  Setup gets SteamCMD, Valve's own command-line Steam tool, from Valve and opens it in a window of its own. Type your
  password in the SteamCMD window; it goes to Valve's own tool, not HellForge. If Steam asks for a Steam Guard code
  (by email, or from the Steam app), type it there too.

  SteamCMD then downloads the build; the progress shows under Game files. Setup checks every file and moves it into the
  installation, then removes SteamCMD and what it remembered of the sign-in. It needs about 24 GB free on the
  installation's drive.
- **Use the Steam app:** no sign-in in HellForge. The Steam app on your PC downloads the build through its console, and
  setup copies it (the steps below).

HellForge keeps nothing of a sign-in, so the next download asks again. Every file is checked against Steam's hashes,
and your Steam install is only read. Pause download stops the QR code's download; setup continues where it stopped the
next time, after you sign in again.

The card shows the Steam app's steps, with one `download_depot 553850 <depot> <manifest>` command per depot:

- when you choose the Steam app
- when Steam does not allow the download after a sign-in
- when SteamCMD cannot be set up (below)
- always in Linux's [Proton-only fallback](linux.md#proton-only-fallback), which cannot reach Steam itself

On Linux, SteamCMD opens in a terminal window (Konsole, for example). The card leaves SteamCMD out when it finds no
terminal window program.

To use them:

1. Press Open the Steam console, or open `steam://open/console` yourself.
2. Copy the first command (each has a Copy button), paste it into the console and press Enter. Do the same for each
   command, one at a time.
3. Watch the progress under Game files: Steam shows no progress in its library for this download. Steam puts it in
   `<Steam>/steamapps/content/app_553850/` (about 24 GB), or in the same folder of the Steam library that holds the
   game. The Linux Steam client often uses
   `ubuntu12_32/steamapps/content/app_553850/` under the Steam folder instead (or `ubuntu12_64` or `steamrt64`). Setup
   looks in each and names the folder it found under the progress.
   On Linux the bar stays empty, and setup reads the download directly from Steam's content folder; do not move it
   into the prefix: see [Steam's download of the supported build](linux.md#steams-download-of-the-supported-build).
4. Setup continues by itself when every depot is complete and copies the game from the download. "Delete Steam's
   download after copying" is ticked unless you untick it, and frees the space afterwards.

Near the end the wizard names the files it still waits for. A file listed as larger than this build's is another
build's file: delete it and run that depot's `download_depot` command again.

If the wizard says "HELLDIVERS 2 is in Steam, but setup cannot use it right now", Steam is updating the game or the game
is running. Let Steam finish, close the game, and press Try again.

### The Steam download did not work

| Message | What to do |
|---|---|
| "Steam sign-in did not work: the sign-in expired before it was approved; try again." | The QR code was not approved in time. The card shows a new code: scan it and approve the sign-in in the Steam app. |
| "Steam sign-in did not work: Steam has had too many sign-in attempts; wait a while and try again." | Wait a while, then sign in again on the card. |
| "Steam did not let this account download depot ... This happens when HELLDIVERS 2 is borrowed through Steam Family Sharing ..." | The account that signed in does not own the game. Sign in with the account that owns it (Choose another way), or use the Steam app's steps the card shows. |
| "The download from Steam stopped: ..." | A lost connection or Steam's servers refused. Use the Steam app's steps the card shows, or Choose another way to try again (the files already downloaded are kept). |
| "SteamCMD closed without downloading the build (exit code ...)." | The sign-in in SteamCMD's window did not work (a wrong password or Steam Guard code), or the window was closed. Press Start SteamCMD again and type them in its window. A game borrowed through Family Sharing cannot be downloaded this way: use the Steam app. |
| "SteamCMD closed before the download was complete (... of ... GB)." | Press Start SteamCMD again: it continues, and what it downloaded is kept. |
| "SteamCMD cannot be used: ..." | SteamCMD could not be fetched from Valve, was not signed by Valve, or did not start. The card shows the Steam app's steps instead. |
| "... did not come out as the supported build's file; it was not kept. Start setup again." | Start setup again. It is downloaded again, and the files already in place are kept. |

On a full drive, setup asks for space before it writes anything: "Not enough free space on D:\: ... more is needed".
Free that much on the drive HellForge is installed on and press Check again; the files already downloaded are kept.
SteamCMD needs the same room once (its download is moved, not copied); the Steam console's download would need the
same room and more.

### Pausing and interrupted copies

Pause copying stops the copy with "Paused. Start setup again to continue where it stopped." An interrupted copy also
continues where it stopped the next time you run setup.

### Microsoft Visual C++ runtimes

The game needs two Microsoft runtimes that do not come with it:

| Runtime | Used by | DLLs |
|---|---|---|
| Visual C++ 2012 Redistributable (x64) | the game's `lua51.dll` | MSVCR110.dll |
| Visual C++ 2015-2022 (v14) Redistributable (x64) | PartyWin, PlayFab, libcurl, XeSS, EOS and the upscalers | VCRUNTIME140.dll, VCRUNTIME140_1.dll, MSVCP140.dll |

Steam's own install of the game no longer adds the 2012 one, so a fresh PC often lacks it.

Setup installs a missing runtime. So does PLAY in an installation that lacks one (one set up with 0.2, or a runtime
removed since). They download Microsoft's installer, check it against the SHA-256 HellForge pins, and run it silently
after Windows asks for permission. PLAY shows INSTALLING meanwhile. The installer's log is in the installation's `temp`
folder.

A runtime counts as missing when its DLL is not in System32 as a 64-bit DLL. So one Windows lists as installed whose DLL
is gone is repaired, and a 32-bit copy put there by hand does not count.

Only when that fails (the permission prompt declined, no connection to Microsoft, another installation running) does
the message say why and give Microsoft's download link:

- 2012: <https://download.microsoft.com/download/1/6/B/16B06F60-3B20-4FF2-B699-5E9B7962F9AE/VSU_4/vcredist_x64.exe>
- 2015-2022 (v14): <https://aka.ms/vc14/vc_redist.x64.exe>

Install the one named, then start setup (or press PLAY) again. Both install side by side with any other versions you
have. On Linux, Proton's own builtin runtimes serve, and nothing is checked or installed.

### Playing in a language other than English

Every text language is in the copy setup makes. A voice other than English is a free DLC of its own, which Steam
installs beside the game, and a copy without it crashes when the game plays that voice. Before each session HellForge
checks the game's voice language: one whose pack is not in the copy is set back to English, and the session log says so.

Add a voice in **Settings > Languages**, then choose it in the game's options. HellForge pins German, French,
Italian, Spanish (Spain), Spanish (Latin America), Portuguese (Brazil), Japanese and Chinese.

The game's voice options list only the voices in the copy: HellForge answers the game's question to Steam from the copy.
A voice added while the game runs appears from the next session.

- **Steam's own download:** the card shows a `download_depot` command. Paste it into Steam's console
  (`steam://open/console`) and wait for "Depot download complete". Then press **Add**: it copies the pack, checks every
  file and deletes Steam's download.
- **HellForge's download (Windows):** press **Download through HellForge** and approve the sign-in in the Steam app.
  HellForge keeps that sign-in, as the Mods page does, so the next **Download** needs no code. **Sign out of Steam**
  deletes it.

**Remove** deletes a pack's files from the copy again; a game left in that language starts in English.

Both wait while a session runs. The command-line tool does the same: `HellForge.Cli.exe languages` lists the packs and
their commands, and `language-add --name japanese` adds one from Steam's download. Your live game is never touched.

### The network block

Setup places a network block so the copied game can only reach this PC. It lives in the Windows Filtering Platform;
Windows Firewall does not need to be on.

| Message | What to do |
|---|---|
| "Windows permission was declined. The network block is required; start setup again and allow it." | Start setup again and answer Yes to the Windows administrator prompt. Setup does not finish without the block. |
| "The Windows Base Filtering Engine (BFE) service is off. HellForge needs it to keep its copy of the game off the internet." | Turn it back on (Services > Base Filtering Engine, or run `net start BFE` as administrator), then start setup again. |
| "The network block was not installed: ..." | The reason follows the colon. Setup also writes `logs\setup-network-block.json`; include it when you ask for help. |

## Antivirus

Antivirus programs sometimes flag or quarantine HellForge's files. That is a false positive. Add an exclusion for the
HellForge installation folder in your antivirus, then restore anything it quarantined. Running `HellForge-Setup.exe`
again over the installation puts the app back and keeps your game copy, profiles and settings. On Linux, run the
graphical installer again over the same prefix instead; see [linux.md](linux.md#updating).

Cases HellForge already recognises:

- The network block's check program, `network-block\NetworkProbe.exe`, is missing. A session then fails with "The network
  block's check program is missing (...). Antivirus programs sometimes remove it: restore it from quarantine and exclude
  the HellForge folder, or run Settings > Installation again to put the block back."
- When the first source mod fetches the mod compiler, the antivirus scans the unpacked files and HellForge waits: "waiting
  for the antivirus to finish scanning the unpacked files...".
- The game exits with `0xC0000022` ("Windows or security software denied the game access") or `0xC0000428` ("Windows
  blocked an unsigned DLL the game loads ..."). See the exit codes under
  [the game could not be prepared](#the-game-could-not-be-prepared-or-connected), and
  [Smart App Control](#smart-app-control) for the second.
- Sync Inventory's capture, `app\capture\HellForge.CaptureProxy.exe`, does not start. It changes the hosts file and adds
  a certificate to Windows for the sync, which some security programs block. The launcher says which step was refused.
  When Windows Security Center lists a security program other than Microsoft Defender (Kaspersky, Avast, Norton and the
  like), the launcher also names it and the exact file to add to its exclusions. In Kaspersky, also tick "Do not
  restrict application activity" in that exclusion. Other reasons the launcher gives, and what to do:

  | Message | What to do |
  | --- | --- |
  | "Another program already uses port 443, which the capture needs (used by ...)" | Close the program it names (a VM host, a local web server), then sync again. |
  | "... kept the hosts file (...) open, so the sync could not change it" | The program it names keeps the hosts file open; it is usually a security program. Allow the capture in it. |
  | "The capture has not got ready after a minute; still waiting." | A security program is usually checking or holding the capture. It goes on if it is let through. |
  | "The capture could not reach HELLDIVERS 2's servers" | Check the internet connection. |
  | "Windows does not follow the sync's line in the hosts file (... still leads to ...)" | A VPN, DNS changer or ad blocker answers name lookups itself, so the game would go past the sync. Turn it off while you sync. |

  Once the game runs, the launcher reads the capture's `proxy.log` and says where the game's login stopped, without
  waiting out the ten minutes:

  | Message | What to do |
  | --- | --- |
  | "HELLDIVERS 2 never contacted the sync" | A VPN, DNS changer or ad blocker sent the game past the sync. Turn it off while you sync. |
  | "... the sync could not reach HELLDIVERS 2's servers (...)" | A firewall, VPN or network filter blocks the capture. Allow it, or turn the filter off while you sync. |
  | "Something on this PC stepped into the sync's connection ... and showed its own certificate" | An antivirus's HTTPS or web scanning. Turn it off while you sync. |
  | "HELLDIVERS 2 reached the sync but did not accept its certificate" | A security program guards Windows' trusted certificates. Allow `HellForge.CaptureProxy.exe` in it. |
  | "HELLDIVERS 2's servers refused the game's login (HTTP ...)" | The servers may be down: check that the normal game logs in, then sync again. |

  A capture is left running when the launcher closed during a sync. The next sync stops it itself, along with its hosts
  line and certificate: restarting the PC is not needed for that.

## Smart App Control

"An Application Control policy has blocked this file" is Windows 11's Smart App Control blocking one of HellForge's
files. Smart App Control lets a program or DLL run only when Microsoft's cloud service knows it, or a publisher Windows
trusts has signed it. HellForge's files are not signed yet, so while Smart App Control is on, HellForge cannot run, and
HellForge cannot add an exception for itself: Smart App Control has none.

Setup and the launcher warn when it is on. When Windows blocks a file, the launcher says which one ("Windows blocked
HellForge.Session.exe ...") and what you can do:

- Play HELLDIVERS 2 without HellForge for now.
- Or turn Smart App Control off: Windows Security > App & browser control > Smart App Control settings. **Windows may
  not let you turn it back on afterwards** without resetting or reinstalling Windows. Decide with that in mind.

Smart App Control in evaluation mode blocks nothing; Windows may turn it on by itself later. When a block still happens
with Smart App Control off, an App Control policy set by your organisation (a work or school PC) is blocking the file,
and only its administrator can change that.

Mods with code are blocked as well, even once HellForge is signed: the mod compiler builds them on your PC, unsigned.
The session's `modloader.log` then says the mod was "not loaded (... Windows error 4551, an Application Control policy
such as Smart App Control blocked it)".

When reporting it, add the CodeIntegrity entries that name the blocked file, along with
[the session's logs](#collecting-logs). They are in Event Viewer > Applications and Services Logs > Microsoft >
Windows > CodeIntegrity > Operational, events 3077, 3033 and 3089. Use right-click > Save Selected Events, or copy
their General tab.

## Sessions that fail

When a session fails, the launcher shows the step that failed in red and the reason under it. Open session logs (on the
Console page and in Settings) shows the session's folder; `session.log` there lists its steps.

### The game seems stuck in the cryo pod

The first launch of a new installation can stop in the cryo pod. The launcher notices and says "The game seems stuck in
the cryo pod." Press STOP, then PLAY again: the next launch goes through.

### The game does not close

If the game closes its window but keeps running, HellForge ends it 30 seconds later and finishes the session as STOP
does; the Play page says so when the session ends. If the window stays open but stops responding, press STOP in the
launcher: it ends the game and everything the session started.

Either way, the session's `result.json` records what the game was still doing (`stuckQuitting`, `gameHung` or
`gameAtStop`). Save logs to Desktop adds `processes-now.txt`, the session's programs that were still running when you
saved the logs. When you report it, send that zip; if you can, save it while the game is still stuck.

### A black screen for minutes when the game starts

Without a shader cache the game builds one before it shows anything, which can take several minutes with the window
black. The launcher says "Building the shader cache (first start only, this can take a few minutes)..." meanwhile. A new
installation starts from the normal game's shader cache when there is one. A sandboxed session takes a copy of the
installation's and brings it back at the end. So this should happen once.

If every start is slow, play one session and quit from the game's own menu. Then send Save logs to Desktop from the next
one. Its `result.json` says how big the shader cache was at the start and the end, whether the game wrote it, and how
long the game took to its first request.

The game saves its shader cache only when it closes by itself. STOP and closing the launcher ask it to close and wait
up to 30 seconds; a game that crashes, or that does not close in time, keeps the cache it started with.

### Messages before the game starts

| Message | What to do |
|---|---|
| "Existing game or GameGuard process." | HELLDIVERS 2 (or its GameGuard) is already running. Close it, then press PLAY. |
| "No Sync Inventory yet: this session plays with HellForge's built-in catalogue (0.4's)." | Until a sync an installation plays with the catalogue built into HellForge. Run Profile > Account sync > Sync Inventory once on any profile for your premium content and the game's own catalogue. |
| "This installation has no game catalogue yet. Run Sync Inventory once... (Without one HellForge could not make its own: ...)" | HellForge could not make its own catalogue either; the end of the message says why. Repair HellForge (Settings > Installation), or run Profile > Account sync > Sync Inventory once. |
| "The game catalogue from the last Sync Inventory could not be used: this session plays with HellForge's built-in catalogue (0.4's)." | The game still starts, with the catalogue built into HellForge. Run Profile > Account sync > Sync Inventory again for your premium content and the game's own catalogue. `logs/sync-*/launcher.log` says what was wrong with the last one. |
| "The game catalogue from the last Sync Inventory cannot be used (...): sync again. This installation has no game catalogue yet..." | HellForge could not use its built-in catalogue either; the end of the message says why. Repair HellForge (Settings > Installation), or run Sync Inventory again. |
| "HellForge's pinned catalogue (...) is missing: repair or reinstall HellForge." | Run `HellForge-Setup.exe` and pick the installation; Update keeps the game copy, profiles and settings. |
| "Another HellForge session is still running for this installation..." | Wait for it to end, or close `HellForge.Session.exe` in Task Manager (or restart the PC), then press PLAY again. |
| "The game copy is not the supported build (...); repair it from the launcher." | Run Settings > Installation > Check and repair. |
| "The game needs a Microsoft runtime this PC does not have..." | Install the runtime it names from the link it gives, then press PLAY again ([Visual C++ runtimes](#microsoft-visual-c-runtimes)). |
| A message ending in "reinstall HellForge" (stand-ins, mod loader or local backend missing or changed) | Run `HellForge-Setup.exe` and pick the installation; Update keeps the game copy, profiles and settings. If it comes back, check your antivirus ([above](#antivirus)). |
| "Windows administrator consent was not given for the network block." | Press PLAY again and answer Yes to the Windows prompt. |
| "The launch options cannot be used." | Fix or clear Settings > Launch options; the reason shows under the box. |
| "The session runner exited before starting." | The line under it is the session runner's own reason, from `logs\session-runner.log`; look that reason up in this table. On Linux, when the runner never ran, it is the Linux wrapper's reason from `logs/linux-session-wrapper.log`. Where the wrapper gave none, it is the last Bash or Proton line before the wrapper stopped, and the line says so: open that log for what led to it. With no line under it, open those logs. |
| "HellForge: Steam Linux Runtime: host mode: ..." | Information, not an error: Proton runs on the host for the reason shown (the Proton names no runtime, the runtime is not installed, or `HELLFORGE_STEAM_RUNTIME=off`). To use the runtime, start any game with that Proton once in Steam so Steam installs the runtime it names, and do not set `HELLFORGE_STEAM_RUNTIME=off`. See [linux.md](linux.md#proton-in-the-steam-linux-runtime). |
| "the Linux sandbox self-test was run in host mode, but this session uses the Steam Linux Runtime container" (or the reverse), or "... belongs to another Steam Linux Runtime" | The sandbox self-test must run in the mode the session uses, and again after Steam updates the runtime. Run Setup again (it runs the self-test), or start the session again: the wrapper refreshes the record. |
| "the Linux sandbox self-test could not identify the Steam Linux Runtime (VERSIONS.txt is missing or unreadable)" | The runtime's folder is damaged. In Steam, find the runtime under Library > Tools (for example Steam Linux Runtime 4.0), use Properties > Installed Files > Verify integrity, then run Setup again. |
| "HellForge was started inside the Flatpak application ...", "... the Snap ..." or "... Steam's runtime container ..." | Start HellForge on the host: from its own shortcut, or `app/launcher-linux/HellForge.Launcher`. For Steam's runtime container, untick **Force the use of a specific Steam Play compatibility tool** in the Steam entry's Properties > Compatibility. See [linux.md](linux.md#started-from-inside-a-container). |
| "Mod left out of this session: ..." (in the Console) | The session still runs without that mod. The Mods page shows why on the mod's row ([using mods](mods.md)). |
| "HellForge's file ... could not be held read-only for the session ..." | Another program has that file of the installation's `app` folder open for writing. Close it (or restart the PC), then press PLAY. |
| "Mod file ... could not be held read-only for the session ..." | Another program (an editor, an archive tool) has that file in `mods` open for writing. Close it, then press PLAY. |
| "WARNING: ... file(s) appeared in the mods folder during the session ..." (in the Console, after a session) | Something wrote into `mods` while the game ran. If you did not add them, delete the files it lists (in that session's `result.json`, `plantedMods`) and leave any switched-off mod off ([using mods](mods.md#the-mods-page)). |
| "Port ..., HellForge's backend port, is used by another program on this PC." | Close the program using it (or restart the PC). The network block lets the game reach only that port. |
| "The network block still lets the game reach every program on this PC: placing it again ..." | An installation from before 0.3.0: the session narrows the block to HellForge's backend, after one Windows prompt. Accept it. |
| "The network block could not be narrowed ..." | The prompt was declined or the install failed (the reason is in brackets). Run Settings > Installation once: setup narrows the block. |
| "A sandboxed session needs the network block narrowed ..." or "... needs the WFP network block ..." | A sandboxed game must not reach other programs on this PC. Run Settings > Installation once, or turn off Settings > Sandbox. |
| "Steam did not answer HellForge's Steam broker ..." | With the sandbox on, the game reaches Steam through HellForge's Steam broker, and Steam refused it. Make sure Steam is running and signed in. If Steam runs as administrator, close it and start it normally, then press PLAY again. |
| "HellForge's Steam broker was not ready after 60 s ..." | Something held up `app\sdk-shims\hellforge_steam_broker.exe`, usually an antivirus checking it ([above](#antivirus)). Allow it, then press PLAY again. |
| "HellForge's Steam broker could not load the game's steam_api64.dll ..." | Run Settings > Installation > Check and repair, then press PLAY again. |
| "Cleanup failed." | Check the session logs before playing again. |

On Linux, **Sync Inventory** can stop before the game opens with these messages. `logs/sync-*/launcher.log` now holds
`reg.exe`'s stdout and stderr separately, with Proton's OpenXR-Loader/xrizer/fsync/pfx-upgrade lines marked
`[known Proton noise]`:

| Message | What it means |
|---|---|
| "A Windows program is still running in HELLDIVERS 2's Proton prefix (...)" or "Cannot tell whether ..." | Steam's game or a tool still has that prefix's wineserver open, and the capture will not change the prefix under it. Close the game and any Steam tool using that prefix, then sync again. |
| "Wine reg import could not add the capture CA to HELLDIVERS 2's prefix (exit ..., see launcher.log)" | The import itself failed. Both streams are in `launcher.log`; `reg query` output is not used as proof. |
| "Wine could not confirm the capture CA ...: reg export holds the expected Blob; the key is not in system.reg: the import did not land" | The export file has the Blob but the prefix's `system.reg` does not. The import did not reach the store. |
| "Wine could not confirm the capture CA ...: ... the export file's Blob does not match the certificate ..." | The export succeeded but its Blob differs from the one written. Close Steam's game/tools in that prefix, then sync again; send `launcher.log`. |
| "The capture CA record names the Steam prefix ..., but the HELLDIVERS 2 library's prefix is ... (a second Steam library?)" | The sync recorded a CA for a different `steamapps/compatdata/553850`. Start the game once from the library Steam uses, then sync again. |
| "The prefix version changed from ... to ... during the import" | Evidence that a Proton upgraded the prefix while the CA was being imported. If the sync failed, close Steam's game/tools in that prefix and sync again. |
| "Wine reg import could not remove the capture CA (exit ..., see launcher.log)", "The capture CA removal is not proven: reg export ...", or "Wine reg export did not find the capture CA key, but the key is in system.reg after the flush; the key is not proven gone." | Cleanup kept the `capture-ca.json` record so the next launcher start retries. Empty `reg export` output alone is never "removed"; close the game/tools in that prefix, then use **Clean up** again. |
| "The Proton that opens HELLDIVERS 2's prefix could not be resolved..." | HellForge looked for Steam's `CompatToolMapping` for 553850 or its `0` default, then the prefix's `compatdata/553850/config_info` and `version`. Start HELLDIVERS 2 once through Steam: running it writes `config_info`, and the next sync can follow it. |
| "The Linux capture did not start within 45 seconds. It wrote no log." | The capture never told the launcher it was listening. HellForge 0.5.0 nightlies before the fix had this on every Linux PC: the helper kept the capture's files where only root can read them. Update HellForge, sync, and accept the helper install it offers. If it still happens, send `logs/sync-*` and the output of `journalctl -u hellforge-capture -b`. |
| "HELLDIVERS 2's Proton prefix could not be found in Steam's libraries: ..." | Steam's library list (`steamapps/libraryfolders.vdf`) could not be read, or is itself a link. Start Steam once so it writes the list, then sync again. |
| "The capture helper was not installed; nothing changed." | The password dialog was dismissed, the password was denied, or the launcher could not show one. Sync again to get the confirmation and dialog again. |
| "pkexec is not installed, so the launcher cannot show the desktop password dialog." or "No polkit authentication agent is running..." | The launcher could not show the desktop dialog. Its message includes the exact `sudo bash .../allow-capture.sh` command to run once from a terminal. |
| "SteamOS 3.x may have no password set: run passwd first, then sync again." | Set a password with `passwd`, then press Sync Inventory again; the launcher installs the helper through the polkit dialog. |
| "The helper and its sudoers rule were installed, but the helper's check still fails. sudo asks for a password..." | Another sudoers rule is read after `/etc/sudoers.d/zz-hellforge-capture` and asks for a password: a file in `/etc/sudoers.d` that sorts later, or a line in `/etc/sudoers` below its `@includedir`. Rename or move that rule so HellForge's is read last, then sync again. |
| "... No folder for the root-owned helper can be used: ..." | The installer found no folder that only root can change. The lines after it name each folder and the reason: read-only, not owned by root, or writable by other accounts. Make one of them root-owned and not writable by a group you are in (for example `sudo chown root:root /opt; sudo chmod 755 /opt`), then sync again ([the helper folder](linux-account-sync.md#the-root-owned-helper)). |
| "The helper installer finished, but the installed copies still do not match..." | The install ran but the helper/relay hashes still differ. The message includes the terminal installer command; run it, then sync again. |

On Linux, `hellforge-linux.sh` refuses before Steam and Proton when HellForge was started inside Flatpak, a Snap or
Steam's runtime container. The launcher shows the reason the wrapper wrote, and setup's "Check the Linux sandbox" row
records it as the reason the sandbox stays off, so Settings > Sandbox shows it too. See
[linux.md](linux.md#started-from-inside-a-container).

On Linux, a message ending in "reinstall HellForge" means running the graphical installer again over the same prefix;
see [linux.md](linux.md#updating).

### The game could not be prepared or connected

After the game starts, the session runner makes two memory-only edits to the running game: the first prepares it for
the local backend, the second connects it.

When the game closes before both are made, usually because it crashed while starting, the message says so:

- "The game closed while starting, before HellForge could prepare it for the local backend (...)."
- "The game closed while starting, before HellForge could connect it to the local backend (...)."

In brackets are the game's exit code, what it means (below) and, when Windows recorded the crash, the file the game
crashed in: "Windows recorded the crash in RTSSHooks64.dll+0x2f3c1". (0.3.0-beta said "The game could not be connected
to the local backend." for these too.)

- When that file is not part of the game, HellForge or Windows, another program put it into the game: an overlay, a
  recorder, RGB lighting or security software. The message names it: close that program, turn off its in-game overlay
  or add the HellForge folder to its exclusions, then press PLAY.
- Otherwise press PLAY again. If the game closes again, save the crash report the Play page offers and attach it to an
  issue: its `summary.txt` has Windows' record of the crash.

When the game is still running and an edit was not made:

- "The game could not be prepared for the local backend."
- "The game could not be connected to the local backend: ..." and why, one of these:
  - the game had not loaded its code (`game.dll`) after 45 seconds
  - its code in memory was not what HellForge expects
  - HellForge's change to its memory did not go through

Press PLAY once more. If it fails the same way again, [save the logs](#collecting-logs) and report it. The session's
`result.json` keeps how each edit ended (`prepare`, `connect`) and Windows' record of a crash (`windowsCrash`).

The game's exit codes in the messages, and what they mean:

| Exit code | Meaning |
|---|---|
| `0xC0000135` | a DLL the game needs could not be found |
| `0xC0000142` | a DLL the game loads failed to start |
| `0xC000007B` | a DLL the game loads is damaged or for the wrong architecture |
| `0xC0000005` | the game crashed (access violation) |
| `0xC0000409` | the game stopped itself after detecting a problem |
| `0xC0000022` | Windows or security software denied the game access |
| `0xC0000428` | Windows blocked an unsigned DLL the game loads, such as HellForge's mod loader or SDK stand-ins (Smart App Control or a code-integrity policy): see [Smart App Control](#smart-app-control) |
| `0xC0000361` | a Windows policy blocked a file the game loads |

For a damaged or missing DLL, check the [Visual C++ runtimes](#microsoft-visual-c-runtimes) first, then run Settings >
Installation > Check and repair. For the security codes, see
[antivirus](#antivirus).

### Other network block messages

"The network block is not holding" means the session's check of the network block did not pass. The check needs the
local backend to answer on this PC, and the block to refuse a connection to the outside. (Before 0.3.0 the message was
"Required loopback/egress controls failed.") The message says which part failed:

- **"not stopping the game's connections to the internet"**: the block's filters no longer apply to the game. The
  session places the block again by itself, with one Windows prompt. If it still does not hold, a VPN, a proxy or a
  security program is letting the game's traffic past it: turn it off or exclude the HellForge folder.

  The filters name each program by its drive's internal device path. For a drive other than Windows' own, that path can
  change after a restart (for example with a USB drive or another disk plugged in). The filters also stay behind when
  the HellForge folder is moved.
- **"stops the game reaching HellForge's own backend"**: usually an older HellForge started on an installation a newer
  one set up. Use the newer HellForge, or run Settings > Installation.
- **"the game cannot reach HellForge's own backend on this PC"**: another firewall or security program is blocking
  connections inside this PC (loopback). Allow HellForge's folder in it.
- **"this PC has no internet connection ... checked without one only once it is narrowed"**: the PC is offline, and
  its block is an older one that does not hold the game to HellForge's backend alone. The session places it again with
  one Windows prompt; if that does not work, connect to the internet and press Play, or run Settings > Installation.

Without an internet connection the check's TCP connection to the internet fails before the block can refuse it (error
10050, 10051 or 10065). The block still counts as proved in two cases:

- Windows has no route out, so nothing can leave the PC.
- The check's UDP datagram to the same address is refused by the block (`externalIpv4UdpError` 10013 in the report).
  The block judges it the same way as a connection, and it does not depend on the network answering. This is the case
  for Wi-Fi joined to a network with no way on.

The session then checks the block again every 10 seconds while the game runs, and at once when Windows starts sending
through another adapter. A failed check runs once more; if it fails again, HellForge stops the game ("The network
block's check failed while the game was running"). `network-probe-online.json` records the latest of those checks.

The session's `network-probe.json` (and `network-probe-again.json` after the block was placed again) records what the
check saw; include the logs when you ask.

"Network block was not installed: Linked target path: \<path> is a link or a special file" means a folder or file on
the way to the game copy is a link:

- a junction or symbolic link (a Documents folder moved to another drive is often one)
- a OneDrive or other cloud placeholder
- a file compressed with CompactGUI or `compact /exe`

Move HellForge to a plain folder (for example `C:\HellForge`), or undo the link or compression at the path the message
names, then run Settings > Installation. The block refuses a link because it could point its files or rules elsewhere.

## In the game

### Armory icons are blank

`--toaster_mode` in Settings > Launch options turns texture loading off, so the icons never appear: remove it (the
launcher warns about it under the box). If icons stay blank without it, wait ten seconds on the Armory. Then Save logs
to Desktop and send the zip: `modloader.log` then has an "armory thumbnails: no progress" line naming the items the
game is waiting on.

The game draws every Armory icon itself (weapons, helmets, armour, capes), a page at a time, and scrolling hands it the
next page. An icon stays blank until the game has drawn its page, and the game waits for the item's textures to load
first.

### Premium content is locked

Premium warbonds, Superstore items and DLC gear come from your last Sync Inventory. On Windows this PC's snapshot
signer seals it. On Linux a key bound to the machine id seals it, as in 0.4
([the snapshot seal](linux-account-sync.md#the-snapshot-seal)). The seal holds until your next sync replaces it.
Profile > Account sync says why a snapshot gives none:

| Message | What to do |
|---|---|
| "This snapshot was sealed by an older HellForge. Sync again." | Run Sync Inventory once after updating HellForge. |
| "Sync once more: Linux snapshots use the simpler seal again." (Linux) | Run Sync Inventory once: a 0.5 test build signed that snapshot. |
| "This PC has no snapshot signer yet. Sync again." (Windows) | Run Sync Inventory: the capture makes the signer, with administrator rights. |
| "This snapshot was sealed on another PC, or before this PC's snapshot signer changed. Sync again." (Windows) | The snapshot came from another PC, or the signer's key was removed. Run Sync Inventory on this PC. |
| "This snapshot was sealed on another PC, or before this PC's machine id changed. Sync again." (Linux) | The snapshot or `account-snapshot/seal.key` came from another PC, or `/etc/machine-id` changed. Run Sync Inventory on this PC. |
| "This PC has no snapshot seal key. Sync again." (Linux) | `account-snapshot/seal.key` is missing. Run Sync Inventory. |
| "The capture could not open this PC's snapshot signer..." (Windows) | Sync again. |
| "HellForge could not check ... syncing again does not help..." | The check failed on this PC's side, not the snapshot's. Send the message and the session's logs ([#500](https://github.com/SkyeShade/HellForge/issues/500)). |

An item the live game gave you on its own, without its premium warbond (a free reward, such as the Killzone weapons
some players got), is yours on every profile once synced. The rest of that warbond stays locked until you own it.

## Playing with friends

Friends need the same gameplay mods, versions and files, and the same HellForge version. When they differ, the join is
refused and the in-game editor shows both players which mods differ. [Using mods](mods.md#playing-with-friends) explains
the modlist code and the notices. With the in-game editor switched off, only the logs say why
(`backend\multiplayer.log` in each session's folder).

Settings > Multiplayer has two switches, Local PlayFab and Lobby and session through Steam friends. Co-op needs both;
they are on unless you switch them off.

## Controllers

With Settings > Sandbox on (the default), Steam Input can't reach the game yet. A Steam Controller, the Steam Deck's
controls and other controllers that work only through Steam Input do nothing in the game. Steam may send its desktop
keys to it instead (A presses Enter, which opens the chat). While the game runs, the launcher says "Steam Input
can't reach the sandboxed game" and names the controller. Xbox controllers work. With the sandbox off Steam Input works,
but the game runs without the sandbox's protection. [The Steam bridge](steam-bridge.md#controllers-and-steam-input)
explains why.

On Linux the sandbox passes the game the controllers connected when the session starts, wired or Bluetooth. Connect
the controller before pressing PLAY; one connected while the game runs needs the next session. Whether Steam Input's
virtual pad reaches a sandboxed game on Linux is untested. Keyboards and mice reach the game through the window as
always.

## Collecting logs

Every session keeps its logs in `logs\sessions\<session>\` in the installation; the newest ten sessions are kept, and
of the older ones the five newest that ended in a crash.

To send them to someone, open the Console page and press Save logs to Desktop. It zips the latest session's folder to
your Desktop as `HellForge-logs-<date>-<time>.zip`, with the game's console logs. If a session is still running, files in
use may be left out, and the launcher says how many.

The zip's `start` folder holds the logs of a start that stopped before it had a session folder: `session-runner.log`
and, on Linux, `linux-session-wrapper.log` and `linux-container-refusal.txt`. When no session has run yet, the zip
holds only that folder, so the button also works after a first PLAY that failed.

In the text files in the zip, your Windows user folder is written as `%USERPROFILE%` (a Linux home folder as `~`) and the
PC's name as `PC`. Paths stay readable. The zip still names Steam accounts by their id. Files that are not text, such
as a crash dump, go in as they are.

When a session ends in a crash, the Play page says so, with the game's exit code and what it means. It offers Save logs
to Desktop and Save crash report.

Save crash report saves one zip to your Desktop (`HellForge-crash-report-<date>-<time>.zip`), made to be attached to a
public GitHub issue. It holds the session's logs and a `summary.txt` with:

- HellForge's, the engine's and the game's versions
- your Windows version and graphics driver
- the session's settings
- where the game crashed and which mods ran

On top of the user folder and the PC's name, it leaves out Steam ids, IP addresses and the names of the other players
HellForge's logs give. The game's own logs can name players in ways HellForge does not know, so read `summary.txt`
before you post it. If the session wrote a crash dump, the launcher asks whether to add it, since a dump cannot be
scrubbed. Open a GitHub issue then opens the new-issue page; nothing is sent until you attach the zip yourself.

Settings > Troubleshooting has two switches for harder problems. Both apply to the next session.

- Engine log starts the game with its own log switched on (`--log-to-file`) and copies that log into the session's logs,
  so Save logs to Desktop includes it. It helps find why a join or connection fails. The game puts the PC's name in
  that log's file name, and a name with letters outside A-Z, 0-9 and "-" crashes it (`helldivers2.exe+0x5ce339`). On
  such a PC the session starts the game without its log and the session log says why. Rename the PC with plain letters
  to have the engine log.
- Crash dump writes a full memory dump of the game (about 1 GB) into the session's logs if it crashes. Without it, a
  crash still leaves a small dump (`crash-<process id>.dmp`: the game's threads and the memory they point to, not all
  of it). Either can hold what the game had in memory, your Steam account name for one, so only send a dump to people you
  trust. Save logs to Desktop includes it. Leave Crash dump off unless someone asks for the full dump.

## Where to ask

Open an issue on GitHub: [github.com/SkyeShade/HellForge/issues](https://github.com/SkyeShade/HellForge/issues). Say
what you did and what the launcher showed, and attach the logs zip. Text the launcher shows does not name your PC, so a
screenshot of it is safe to post. You can also ask on the [HellForge Discord](https://discord.gg/3Yye92xCzh), which the
launcher's Discord button opens too.

For Linux, see [linux.md](linux.md) first; for problems with a mod you are making, [debugging](modding/debugging.md).
