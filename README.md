# HellForge

HellForge runs a separate copy of HELLDIVERS 2 against a local backend on your PC and loads mods into it: new
stratagems, weapons, stats and difficulties. It comes with an in-game editor (F8) and a C mod SDK with guides and
examples. On Windows you can play solo, or co-op through Steam with other HellForge players. Linux support is
experimental, co-op included.

> [!WARNING]
> **This is the `dev` branch: work in progress for the next release (0.6.0), experimental and possibly broken.** Players:
> install the latest numbered release from the [Releases page](https://github.com/SkyeShade/HellForge/releases) instead,
> not the Nightly. A build of this branch shows `-dev.<n>` or `-nightly.<date>` in its version.

HellForge 0.5.0-beta is a beta made for modders first. It runs one game build, Steam build 25480438, and doesn't follow
game updates. The launcher shows its version and that build in its bottom-left corner. What changed in each release is
in the [changelog](CHANGELOG.md).

## How HellForge uses your Steam copy

Setup copies the files of build 25480438 that your Steam library already has and downloads the rest from Steam for your
account. HELLDIVERS 2 doesn't need to be installed. Every file is checked against Steam's hashes, and your normal Steam
game is never changed. This repository and `HellForge-Setup.exe` contain no game files.

Setup checks with Steam that your account owns the game or has it through Steam Family Sharing. Each launch checks
again, unless a check passed within the last 7 days for the same installation, Steam account and game build. Keep Steam
running and signed in.

## What it connects to

- The game talks only to the local backend on your PC, never to Arrowhead's or Sony's servers. On Windows a block in the
  Windows Filtering Platform keeps it off the internet. On Linux it runs under Proton in a network namespace.
- Co-op goes through Steam, with other HellForge players only. HellForge lists public lobbies on Steam's lobby service.
- By default your backend fetches the shared HellForge war from HellForge's war server
  ([docs/hellforge-war.md](docs/hellforge-war.md)). Without the server, it serves the last saved war, or else the frozen
  war.
- On start, the launcher asks GitHub's releases API (`api.github.com`) whether a newer HellForge is out. The request
  carries nothing about you or your PC, though GitHub sees your IP address. You install updates yourself, and a switch
  in Settings turns the check off.
- The optional Sync Inventory opens the normal game through Steam. HellForge keeps only what the game receives when it
  logs in, and sends nothing of its own.

The launcher's GALACTIC WAR page offers other wars. You can follow the live war read-only from the community mirror
[api.helldivers2.dev](https://api.helldivers2.dev), use HellForge's frozen war or open every planet to liberation. With
Custom planets you choose each planet's enemy ([docs/planet-modifiers.md](docs/planet-modifiers.md)).

## Lobbies and mod sync

Public lobbies of other HellForge players show on the Galactic Map, each with its players' names and its host's Steam
account id. With Play with strangers off (Settings > MULTIPLAYER), the map shows only your Steam friends' public
lobbies. The game's Privacy setting (Friends only, Invite only) keeps strangers out of yours. A switch on the Mods page
keeps your Public lobbies off the map.

When the host shares their mods, joining offers to download the gameplay mods you're missing and restart with the
host's set:

- Mods that only change content download directly.
- Mods that run code (a DLL, sources or Lua) or carry data HellForge can't check (binary data patches, raw stats)
  download when HellForge has verified that exact content, or when you trust it. Trusting is one press per mod.
- You can trust a Steam friend's mod. A stranger's can be trusted only while your game is sandboxed, and it then runs
  only in the sandbox ([docs/mods.md](docs/mods.md)).

A blocklist hides lobbies that run mods you don't want. Lobbies whose host shares edited stats stay hidden unless you
show them on the Mods page.

## Profiles and paid items

Profiles are local. A new installation's first profile starts from the live-like template, a fresh player. New profiles
can pick another template, such as starter, to earn everything again.

Sync Inventory (Profile > Account sync) brings in your Steam account's inventory and progression, and the game's item
and warbond catalogues. Without a sync, HellForge plays with the catalogue built into it (0.4's).

Premium items (premium warbonds, Superstore items, Steam DLC gear) appear only once a sync finds them on the Steam
account signed in now. Super Credits never do. A list compiled into HellForge decides which items are paid, so editing a
catalogue or profile can't unlock them.

## Requirements

On Windows:

- Windows 11, or Windows 10 version 22H2 with current updates (64-bit).
- Steam running and signed in to an account that owns HELLDIVERS 2 or has it through Steam Family Sharing.
- The Microsoft Visual C++ 2012 and 2015-2022 Redistributables (x64), which the game needs. Setup checks for both and
  links Microsoft's downloads when one is missing ([troubleshooting](docs/troubleshooting.md#microsoft-visual-c-runtimes)).
- About 25 GB free on the drive you install to. If setup gets the build through the Steam app's console, that download
  needs about 24 GB more on the drive that holds Steam.
- Permission to approve one Windows administrator prompt, for the network block. It holds even when Windows Firewall is
  off.

Linux needs Steam for Linux with Proton and a few system programs: see [HellForge on Linux](docs/linux.md).

## Install

On Windows:

1. Download `HellForge-Setup.exe` from the [releases page](https://github.com/SkyeShade/HellForge/releases). Windows
   SmartScreen may warn that it is unrecognised because it is not code-signed: choose More info > Run anyway.
2. Run it and pick a folder: a new or empty one, or your HellForge folder to update it. Setup suggests
   `Documents\HellForge`, or `%USERPROFILE%\HellForge` when Documents is in OneDrive or a linked folder. It refuses
   OneDrive, linked folders and Steam's `steamapps` folder.
3. Setup unpacks HellForge and opens the launcher. Press Start setup.
4. The wizard checks your ownership with Steam, gets the game build (about 24 GB) and places the network block, which is
   the one administrator prompt. Then it creates shortcuts.

When your Steam library lacks the build, setup downloads it from Steam for your account. You approve a QR code in the
Steam app on your phone, use Valve's SteamCMD or use the Steam app's console. HellForge never sees your password and
keeps no sign-in ([how the download works](docs/steam-download.md)). HellForge hosts no game files.

On Linux, use the graphical Linux installer: [setting it up](docs/linux.md#setting-it-up).

[Installation folders, updates and uninstalling](docs/README.md#your-installation) has every step in detail. If setup
stops, see [troubleshooting](docs/troubleshooting.md).

## First steps

1. Start HellForge with Steam running and signed in. On Windows, open `HellForge.exe` at the top of the installation
   folder, or its shortcut. On Linux, open the desktop shortcut setup made.
2. Press PLAY. The launcher builds enabled source mods whose build is missing or out of date, verifies the game files,
   checks the network block and starts the game.
3. The first launch of a new installation can stop in the cryo pod, and the launcher tells you when it does. Press STOP,
   then PLAY again.
4. In game, press F8 to open the editor. Its SETTINGS tab can change the key.

To play with your own account's items and progression, run Sync Inventory once (Profile > Account sync). It opens the
normal game through Steam and copies your inventory after you log in.

Three mods come installed: the in-game editor, the Hell Forge difficulty (level 11) and CowboyBingus's Vanilla Plus
Megapack (25 small fixes and conveniences, each one switchable in game). Add more on the Mods page
([using mods](docs/mods.md)). A code mod runs inside the game with your permissions, so only enable code mods from
people you trust.

To play with friends, host or join from your Steam friends list ([co-op and public lobbies](docs/multiplayer.md)).
Friends need the same gameplay mods: the modlist code on the Mods page shows whether yours match.

## Updates and other PCs

On Windows, an update keeps the versions it replaced: two by default, or one to five as Settings > Installation
says. When no session runs, pick an earlier one in the version menu in the launcher's bottom-left corner. It switches
without a restart ([going back to an earlier version](docs/README.md#going-back-to-an-earlier-version)).

Each version has its own mod list. After an update only the bundled mods are on, and Import all mods on the Mods page
brings back your earlier list.

To install HellForge on a friend's PC or a laptop, use Settings > Installation > Copy the installer, if setup kept one.
Your friend still needs HELLDIVERS 2 on their own Steam account. Their setup copies a matching Steam install, downloads
the build or applies a downpatch file ([installing on another PC](docs/offline-kit.md)).

A friend with HellForge and the same Steam build as yours can make a downpatch file in Settings > Installation.
Setup can install from it if Steam's download stops working ([downpatch files](docs/local-downpatch.md)). Players
share these files themselves.

## Player and developer guides

- Players: [the docs map](docs/README.md), [troubleshoot setup and sessions](docs/troubleshooting.md) and
  [use mods](docs/mods.md). For help and news, join the [HellForge Discord](https://discord.gg/3Yye92xCzh).
- Modders: [make your first mod](docs/modding/first-mod.md), then the [modding guide](docs/modding/README.md). You can
  [change stats without code](docs/modding/stats-mods.md), write a native mod with the
  [C SDK](docs/sdk-reference.md), or run [Lua mods through the bridge](docs/lua-bridge.md).
- In an installation, the modding guide is in `app/sdk/docs/modding`, the template mod in `app/sdk/template-mod` and the
  examples in `app/sdk/examples/mods`.
- Mod managers and launchers: `app/cli/HellForge.Cli.exe` manages an installation's mods and profiles and starts and
  stops its sessions without HellForge.exe open ([use the launcher CLI](docs/external-launchers.md)).
- Contributors: [CONTRIBUTING.md](CONTRIBUTING.md) covers the rules, building and testing.

## How it's built

The programs around the game are C# (.NET 10). What runs inside it is C, and the in-game editor is C++. The session
runner, local backend, mod loader, stand-in DLLs and network block form the engine, built and versioned as one package
([how the engine works](docs/engine.md#the-parts)).

- The launcher (`src/HellForge.Launcher`), setup (`src/HellForge.Setup`) and command-line tool (`src/HellForge.Cli`)
  share `src/HellForge.Core`, which handles mods, staging, stats and game data.
- The session runner (`src/HellForge.Session`) runs each session: it starts the local backend, swaps in HellForge's
  stand-in DLLs and starts the game.
- The local backend (`src/HellForge.LocalBackend`) serves the game's online services on your PC, and co-op lobbies and
  relays between players.
- The `steam_api64.dll` stand-in starts the native mod loader (`native/mod-loader`, C with MinHook). It loads code mods
  and applies registrations, stats and live edits ([how mods are implemented](docs/internals.md)).
- Mods are written against the SDK headers in `native/mod-sdk`. Those are generated from `mappings/`: names, signatures
  and descriptions of game functions and fields for the pinned build, in HellForge's own words.
- Each player's HellForge builds C and C++ source mods with a pinned Zig compiler and the same flags. A mod can ship a
  prebuilt DLL instead, naming the game build it was made for ([how HellForge builds mods](docs/modding/tools.md)).

Two commands build HellForge and run its checks without the game: `./scripts/Test.ps1` on Windows and
`./scripts/test.sh` on Linux. CI runs their checks on every pull request. The engine's native and smoke tests run in
`./scripts/Build-Engine.ps1`, which needs the game ([building and testing](CONTRIBUTING.md#building-and-testing)).

## Credits

- [Dear ImGui](https://github.com/ocornut/imgui) (MIT) draws the in-game editor. The mod loader and the editor use
  [MinHook](https://github.com/TsudaKageyu/minhook) (BSD-2-Clause) for hooks. [Zig](https://ziglang.org) compiles
  native code and mods. The build downloads all three, pinned, and their licences ship with what uses them.
- The build reads the headers of Microsoft's public PlayFab Party and PlayFab Multiplayer SDK packages to generate the
  stand-ins. Nothing from them is committed or shipped.
- [SteamKit2](https://github.com/SteamRE/SteamKit) (LGPL-2.1-or-later) signs in to Steam and downloads the supported
  build. It uses [protobuf-net](https://github.com/protobuf-net/protobuf-net) (Apache-2.0),
  [ZstdSharp](https://github.com/oleg-st/ZstdSharp) (MIT, a port of Zstandard: BSD) and
  [System.IO.Hashing](https://github.com/dotnet/runtime) (MIT).
- [QRCoder](https://github.com/Shane32/QRCoder) (MIT) draws the Steam sign-in QR code.
- Each of these .NET libraries is its own unchanged DLL beside the launcher and the CLI. The `licences/` folder there
  has each one's licence and where to get its source.
- The bundled Vanilla Plus Megapack is [CowboyBingus's](https://github.com/CowboyBingus/VanillaPlusMegapack) (0BSD), kept
  in `examples/mods/vanilla-plus-megapack` with its licence, which also ships beside the bundled copy.
- The live war comes from the community [Helldivers 2 API](https://github.com/helldivers-2/api).
- Linux support was worked out by DreamyBranch and joshua-software-dev
  ([issue 1](https://github.com/SkyeShade/HellForge/issues/1)).

HellForge is an independent fan project, not affiliated with or endorsed by Arrowhead Game Studios or Sony Interactive
Entertainment. HELLDIVERS is a trademark of Sony Interactive Entertainment.

## Licence

HellForge is free software under the GNU General Public License, version 3 ([LICENSE](LICENSE)). If you share a build
of it, changed or not, the GPL requires you to provide its corresponding source.

The mod SDK, the mod template and the example mods (`native/mod-sdk/`, `templates/`, `examples/mods/`) are under the MIT
No Attribution License instead ([LICENSE-SDK](LICENSE-SDK)). You can copy from them with no notice. The Vanilla Plus Megapack
(`examples/mods/vanilla-plus-megapack`) is CowboyBingus's, under the Zero-Clause BSD licence in its folder, which asks
for no notice either.

An additional permission under the GPL's section 7 ([LICENSE-EXCEPTION](LICENSE-EXCEPTION)) lets a mod's author choose
its licence. That holds for a mod that contains no part of HellForge beyond those MIT-0 parts. Third-party code in a
mod keeps its own licence.

Copyright (c) 2026 SkyeShade and HellForge's contributors.
