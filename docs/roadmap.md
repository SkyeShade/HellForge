# HellForge roadmap

<!-- diataxis: explanation -->

What HellForge can do today, what is being tested, and what comes after. Updated 2026-11-18 for HellForge 0.5.0-beta.
Nothing here has a date, and stability comes first. What each release changed is in the
[changelog](../CHANGELOG.md).

## At a glance

| Area | Status | Where it stands |
|---|---|---|
| Local game copy | Done | Shipped in 0.2.0 |
| Co-op with friends | Done | Shipped in 0.2.0 |
| [Mod SDK](sdk-roadmap.md) | Done | SDK 20; some events and registries left |
| The supported build from Steam's servers | Testing | Replaces the build patches; nothing to publish per Steam build |
| Open source | Done | GPL-3 |
| In-game editor | Mostly done | Player's kit mostly ported; enemies, their combat and spawning, and enemy limits built; missions left |
| Difficulty 11 (Hell Forge) | Mostly done | Needs its own enemy mix |
| About 1,000 enemies at once | Testing | New in 0.5: room for about 1,000 live enemies, faster with many, and editable enemy limits |
| Linux | Experimental | Native launcher and setup, the game under Proton; co-op and Steam Deck untested |
| Change mods without restarting | Experimental | New in 0.4, off by default (Settings > Experimental) |
| Public lobbies, privacy, invites, kicking | Testing | Built for 0.3.0; needs two-PC tests |
| Faster mod sync | Testing | Built for 0.3.0 |
| Lockdown: strangers off by default, narrowed network block, mods held read-only | Testing | Built for 0.3.0-dev.5 (PR 24); needs in-game tests |
| Sandbox (the game at low integrity, Steam through a broker) | Testing | On by default since the 0.3.0 beta (Settings > Sandbox), Windows only; old installations get the WFP block on their first sandboxed session |
| Host-leaves fix | Next | Planned |
| Co-op tools for mods | Mostly done | SDK 16's `is_authority` and mod channel; the countdown laser and turret target still move onto them |
| Cyberstan, Meridia and 5 more planets | Testing | Built for 0.3.0-dev.4 (All planets open); the six planets without missions and difficulty 11 on Cyberstan added, untested |
| Super Earth missions | Testing | Built: All planets open and Custom planets attack Super Earth's mega cities; tested with the Illuminate |
| Subfactions | Testing | Built for 0.3.0-dev.4, with a seed in the launcher; not fully working yet |
| Custom missions | Later | Planned in steps |
| Progression system | Later | Design not decided |
| Launcher updates | Later | New in 0.5: the launcher says when a newer release is out; installing it is planned |
| Custom models | Testing | New in 0.5: weapons from glTF models, with textures, animations and sounds of their own; vehicles of their own in progress |
| 1.0 release | Later | No date yet |

Not planned: a way onto the live servers, play with people outside HellForge, support for the EAC builds, or getting
around an active anti-cheat. See also [known issues](#known-issues), and the [README](../README.md) for what HellForge
is.

Much of this is mod SDK work underneath: the in-game editor, co-op tools for mods, difficulty 11's enemy mix,
subfactions, custom missions, and mod content in progression. The [SDK roadmap](sdk-roadmap.md) tracks that side.

## The details

The rest of this page goes through each item. Contributors will find more detail in
[engine-roadmap.md](engine-roadmap.md) (session runner, local backend, mod loader, stand-ins) and
[sdk-roadmap.md](sdk-roadmap.md) (the mod SDK).

Versions: HellForge 0.5.0-beta, engine 0.1.58, mod SDK 20.

## Done in 0.2.0-beta

- The local game copy, the local backend, and the WFP network block, which setup installs for you.
- The first step of the network census: the game logs every connection it tries to make.
- Mod content syncs in co-op. Added stratagems, entities, behaviours and abilities get the same numbers on every PC,
  and new behaviours and abilities sync the way the game's own versions do.
- The mod SDK's foundations: fields by name instead of raw offsets, looking content up by name, and the mod kit (a
  template, the CLI, and mods built from source).
- Live editing of game values, with the host's values used for everyone in co-op.
- The in-game editor, a port of the HD2R Editor that is mostly finished.
- Hook chains, so several mods can hook the same game function, and most of the game events (SDK 13).
- Mod groups, modlist codes, cosmetic packs, and a CLI for mod managers.
- Difficulty 11, "Hell Forge", as a mod: bigger maps, more objectives and outposts, a 72-minute timer, more patrols,
  two missions in one, and fortresses and mega nests in the mega cities.
- Build patches: setup turned a newer Steam build into the build HellForge runs (since replaced by
  [the Steam download](steam-download.md)).
- Linux under Proton, experimental, from the community's work in issue 1 ([linux.md](linux.md)).
- The source code, released under GPL-3.

## 0.3.0-beta (released 2026-10-26)

Released 2026-10-26; what changed is in the [changelog](../CHANGELOG.md).

Other HellForge players' public lobbies now show up on the Galactic Map. HellForge lists them on Steam's lobby service,
and only HellForge players can see them (CowboyBingus, PR #17). If you'd rather not appear there, a switch in the
launcher keeps your Public lobbies off the map.

When you join someone, mod sync downloads the host's mods for that session. You can trust code mods after reading a
warning, a stranger's only while your game is sandboxed, and a mod you trusted downloads without asking from then on.
Downloads run at several MB/s: 38 MB takes about 10 seconds now, where it took about 3 minutes before commit 5fb79fe.
Mods can also list a web address, which MOD SYNC shows as a GET IT button.

Your lobby's privacy setting decides who can join: Public lets in any HellForge player, Friends only lets in your Steam
friends, and Invite only lets in the people you invite. In-game invites and kicking both work. Multiplayer now requires
Local PlayFab.

In co-op, every player keeps their own in-game editor changes, and joiners can edit too. HellForge loads what each
player's changes need on every machine, so a friend's swapped vehicle weapon or hellpod payload shows up instead of a
purple question mark. A host can still have everyone play with their changes, with a switch on the Mods page.

A player's projectile swaps fire as theirs on every screen, and everyone else's guns keep their own
([Co-op in game, shots in co-op](multiplayer-in-game.md#shots-in-co-op)). That covers:

- hand-held weapons;
- the ones whose round comes from their ammunition or rounds feed (the Liberator, the shotguns);
- underbarrels (the One-Two's grenade);
- programmable rounds.

Every hand-held weapon's round can be swapped in the editor now: ammunition options, charge and heat levels and
magazine patterns included.

Fixed: issue #5 (the F8 editor didn't show with RivaTuner or Afterburner running), plus #6, #13, #18 and #20. Resets in
Local Stats are no longer lost.

Before release we still need two-PC tests:

- privacy with a friend, a stranger and an invited player;
- invites;
- kicking;
- mod sync with its restart and rejoin;
- a public lobby on the map;
- each player's own editor changes in co-op
  ([the co-op build log, step 10](https://github.com/SkyeShade/HellForge/blob/8960d58f03787264e3ce88aa68cffaaf8af0d8ff/docs/multiplayer.md#step-10-every-players-own-stats-and-the-lobbys-assets-2026-10-23)).

The editor's overlay test also needs one run with RivaTuner closed.

## 0.4.0-beta (released 2026-11-05)

Released 2026-11-05; what changed is in the [changelog](../CHANGELOG.md). Mods can change while the game runs
(experimental), Linux has a native launcher and setup, public lobbies open up to the mods you trust, and weapons level
up.

## 0.5.0-beta (release candidate)

What changed is in the [changelog](../CHANGELOG.md), under 0.5.0-beta. The release candidate is tested in game by the
maintainer and the admins before it goes out (the checklist in `.github/PULL_REQUEST_TEMPLATE/release.md`).

The big parts: room for about 1,000 enemies, with each difficulty's enemy limits in the editor, and missions that run
faster with many enemies and on large maps. Mods can add enemies, explosions, sprays, attachments, patterns, warbonds,
screens in the game's UI, and weapons from models, textures, animations and sounds of their own. They can also listen
to and send the game's network messages.

## Next: stability and co-op

Vehicle weapons' projectile swaps are next: in co-op they should fire as their shooter's on every screen, as hand-held
weapons' do since 0.3.0-beta.

When the host goes back to the ship in the middle of a mission, everyone else gets dropped to the main menu. The fix
will keep the lobby and network alive and hand ownership to another player. If the host quits HellForge entirely, the
session will still end, because fixing that means handing the session over to another player's backend.

Mods can tell which machine is in charge of an entity (`is_authority`) and send messages between players (`send`)
since SDK 16. That covers state the game itself has nowhere to keep, such as the point a laser has marked or the
target a custom turret has picked. The Pelican's facing and aim height will move onto it
([SDK roadmap, phase 6](sdk-roadmap.md#co-op-sync-phase-6)).

More events for mods: a player joining or leaving, an objective being completed, and a level being generated
([SDK roadmap, phase 5b](sdk-roadmap.md#events-hooks-and-registries-phase-5b)).

The network census has two more steps. Step 2 names every destination the game copy tries to reach. Step 3 answers or
refuses each one and makes a test fail whenever a new destination shows up. We re-run it for every game build HellForge
pins.

CowboyBingus is hardening security with the Steamworks SDK. Public lobbies are being reviewed with hostile players in
mind: checking what they send, kicking them, and rate limits.

## War and missions

The local backend can serve the war two ways. It can follow the live war read-only through the community API mirror, or
it can run "All planets open" (`OpenWar.cs`), where every planet except Super Earth gets a liberation campaign. There
the Illuminate attack Super Earth. Some of
the game's content only appears when the war sets it up, and "All planets open" doesn't set any of it up yet.

### A HellForge galactic war

Status: step 1 built (war scripts); step 3's client side built (the backend follows a war server, reports missions;
[hellforge-war.md](hellforge-war.md)), not yet tried in game. The research is in HD2Mods `research/galactic-war`.

The goal is a galactic war HellForge runs, which players join and staff steer from the website. It has planets,
liberation and defense, major orders, dispatches, subfactions, planet modifiers (an extra stratagem on a planet, cooldowns) and rewards
everyone can claim, including HellForge's own stratagems and cosmetics. The game simulates none of the war itself; it
shows what the backend serves and reports each mission. The steps:

1. War scripts ([war-script.md](war-script.md)): major orders, dispatches, reward mail, effects and war additions from a
   file each player has. Built; the in-game tests are next.
2. The war moving on its own in the backend: planet health and regeneration, defense timers, planets changing hands,
   and missions counting towards planets and major orders.
3. A HellForge war server running that state for everyone, and each backend following it the way it follows the live
   war. The backend side is built: `--war hellforge`, the default war, fetches the server's snapshot every minute,
   caches it per server, and reports mission starts, heartbeats and ends. The server is its own service, at
   `https://war.hf-mod.com`. Still to do: signed snapshots (like the verified list), reports from Linux sessions
   (through the launcher), and showing a mission's impact in game.
4. Staff tools on the website: planets, effects, events, the major order and dispatch editors, reward mail.
5. Engine support for what the war data can't do: banning or changing a stratagem on one planet, task text of our own,
   weather hazards.

### Super Earth missions

Status: built (`SuperEarthBattle.cs`). Tested in game with All planets open: Super Earth offered 77 city operations
against the Illuminate (7 cities at difficulties 1 to 10, plus level 11). A difficulty 1 "Free the City" mission
dropped into a mega city and came back. Still to test: Custom planets with the Terminids or Automatons, and co-op.

Super Earth (planet 0) has seven regions in the war data, which are its mega cities. With the live war their missions
show up only while the live war has them. "All planets open" now attacks them with the Illuminate, and Custom planets
can give Super Earth any enemy. What the game needs, from game.dll (HD2Mods research/cyberstan, trackB):

- Super Earth's map has no drop points of its own: 0x12D88FB strips them from the `super_earth` and `cyberstan` maps.
  So a campaign or event there makes no operations by itself.
- Its operations come from its regions. The region builder (0x11E44D0) makes one per difficulty (all ten for Super
  Earth's cities) for a Status region row that is available, on a planet with a campaign. A city Super Earth holds is
  fought against the planet's attacker: its owner, else an event's race, else its campaign's race (0x174C2A0).
- A city region (kind 1) Super Earth holds gives operations of type 8, one an enemy holds type 9 (0x174AB50). Every
  enemy has a type 8 operation.

So Super Earth stays Super Earth's. It gets one campaign of type 3, which the game titles "BATTLE FOR SUPER EARTH",
with the enemy's race and no event. Each city gets a row: Super Earth's, at full health, available. Still open: a
launcher setting to turn them off in All planets open.

### Cyberstan missions

Status: built for 0.3.0-dev.4, needs testing in game.

Cyberstan (planet 260, the Automatons' home world) has missions of its own, but not from its campaign. The game strips
its map's drop points (game.dll 0x12D88FB). It builds its operations from its 8 Megafactory regions instead ("LIBERATE
CYBERSTAN", difficulties 4 to 10). The war never served those regions, so it offered none. "All planets open" now serves
each of an enemy home world's regions as the enemy's, at full health and available (HD2Mods research/cyberstan). To
test: each region at difficulty 4 and 10, the map and biome loading, the campaign panel, and a friend joining.

Difficulty 11 (Hell Forge): the war table keeps level 11 in a part of the mission board that belongs to region 7. So a
planet with a region 7 got no level 11, and Cyberstan is the only one. Each Cyberstan region's level 11 now takes that
region's level 1 slot, which stays empty because its regions start at difficulty 4 (`difficulty.c`, the mission board).
To test: a region at difficulty 11.

### Meridia and the other planets without missions

Status: built, needs testing in game.

Six planets had a campaign in "All planets open" but no missions: the frozen war keeps a mission modifier on each with
which the campaign builder offers none (HD2Mods research/cyberstan). They are Meridia (1229, the Supercolony biome),
Ivis and Moradesh (1252), Calypso (1418), Penta (1352) and Angel's Venture (1241). "All planets open" now leaves those
effects out, so each has missions at every level, 11 included, against its sector's enemy (Meridia the Terminids'). To
test, on Meridia first: the map loads, a mission at 1 and at 11, extraction.

### Subfactions

Status: built (steps 1 and 2); the war table's flags show since 0.3.0-dev.8. Co-op still needs the host's war on every
machine.

A mission's subfactions come from its planet's galactic war effects of type 40. Each adds an enemy tag:

- Terminids: Predator Strain, Spore Burst, Rupture, Dragonroach, Hive Lord;
- Automatons: Jet Brigade, Incineration Corps, Cyborgs;
- the Illuminate's four.

The spawn director only picks roster rows and squads whose tags are there (0x953150). The game builds its effect table
from /WarSeason/GalacticWarEffects, which HellForge served empty, so no planet effect worked. The backend now serves the
13 subfaction effects and their war-table flags (type 71), so the frozen and live wars get their own subfactions.

"All planets open" deals them planet by planet from the launcher's seed (HD2Mods research/subfactions):

- Half of each enemy's planets get none, and the others one of that enemy's.
- Every Illuminate planet gets one.
- SEAF allies go to about one planet in eight.
- Key planets keep their own and are never dealt others: Cyberstan its Cyborgs, and Oshaune, the Terminid hive world,
  its Rupture Strain, Dragonroach and Hive Lord.
- Each deal has a switch in the launcher; off, the frozen war's stay.

In co-op the host's war decides. Whether a joiner with another seed loads the host's subfaction enemies is to be tested.

1. Find out what decides a mission's subfaction. Done.
2. Have "All planets open" give each planet subfactions that fit its enemy. Done.
3. Let players choose subfactions per session or per planet, in the launcher or the editor, and let mods set them
   through the SDK ([SDK roadmap, phase 5b](sdk-roadmap.md#events-hooks-and-registries-phase-5b)). A subfaction is
   set up with the mission and never swapped in per spawn.

### Difficulty 11 and custom missions

Difficulty 11 ("Hell Forge") is done apart from its enemy mix. Every enemy's chance of spawning at level 11 starts as
a copy of its chance at level 10, so the mix is Super Helldive's with bigger budgets. Since 0.3.0-beta the
in-game editor's Spawn Rosters can set each enemy's weight at level 11, and Spawn Compositions which squads are drawn
up to it. Since 0.5.0-beta mods can add enemies and squads of their own to the rosters (`add_enemy`,
[new enemies](modding/enemies.md)). Next: a default mix shipped with the mod.

Custom missions would come in steps. First, a Missions category in the editor for timers and per-difficulty settings.
Second, remixed missions through a mission registry like the stratagem one, once we've studied the mission definition
record. New objective logic would be the third step, and it's probably out of reach.

We also want objectives, mission rows, operations, outposts and stamps as SDK registries. Those registries and the enemy
weights are in the [SDK roadmap, phase 5b](sdk-roadmap.md#events-hooks-and-registries-phase-5b).

## Progression

Status: planned. The design isn't decided yet.

A new profile starts from a template. `live-like` is the default: a starter profile until Sync Inventory, then your live
account, with the premium warbonds you own open. `starter` is a fresh player just out of basic training, who buys owned
premium warbonds with Forge Credits. `unlock-all` has everything, at the top level.

On difficulties 1 through 10, the local backend prices reported mission badges using the same rules it sends to the
client for the tally. Objectives, outposts, extraction, remaining time and difficulty affect XP and requisition.
Civilian deaths reduce requisition. The order of wins in the operation determines medals. Reports without a badge
list and mod difficulties keep the flat schedule. Your primary earns mission XP.

What a profile earns can be spent (`Purchases.cs`), each checked against the game's prices and the profile's balance:

- medals on warbond pages;
- requisition on stratagems and the store;
- samples on ship modules;
- requisition on weapon attachments.

We want playing up from `starter` to be fun, without turning into a grind or giving everything away. The plan:

1. Make the whole loop work. Everything a profile earns should be spendable on what the game sells for it (stratagems,
   ship modules, warbond pages, the store), and every way of earning should pay out (medals, super credits, operation
   rewards). The first job is listing which of the game's progression requests the backend answers today.
2. Tune the rewards. That means how fast a profile levels up and unlocks things, per difficulty and across a whole
   operation. The numbers live in one data file, so players and mods can change the pace: faster, slower, or hardcore.
3. Bring HellForge's own content in. Mods' warbonds are started: a `hellforge-warbonds.json` sells game items and the
   mod's weapons and stratagems in a currency it chooses ([warbonds](modding/warbonds.md)). They have their own name, look,
   art and price icons. Left: an SDK call, and a level requirement or a price outside
   a warbond ([SDK roadmap, phase 5b](sdk-roadmap.md#events-hooks-and-registries-phase-5b)). Difficulty 11 is to unlock
   through progress.
4. Add more start templates between `starter` and `unlock-all`.

In co-op, every player keeps their own profile and earns rewards on their own machine.

## Modding

This section covers what players will notice. The [SDK roadmap](sdk-roadmap.md) lists everything left in the mod SDK,
phase by phase.

HD2Runtime runs on HellForge through the Lua bridge, and its edits rank between the editors' and code mods'
([lua-bridge.md](lua-bridge.md)). Some of the bridge's events and actions still have no engine call behind them.

The in-game editor should eventually edit every field the HD2R Editor does
([SDK roadmap, phase 5a](sdk-roadmap.md#the-in-game-editor-phase-5a)). That happens in three steps:

1. Weapons and the rest of the player's kit. Weapons, stratagems, backpacks, vehicles, boosters, the Helldiver and
   armor are mostly ported. The GL-15 Evictor, M90A, P-11, P-4, P-69, R-6 and SG-97, blocked before, now have their
   Projectile row, and so do the One-Two's and Arbitrator's underbarrels. Still to do: beam conversion, the HD2R rows
   that have no HellForge field yet (a coverage count will show which), and checking in game when each field takes
   effect.
2. Enemies: their stats, damage zones and attacks, spawn rosters and compositions. Built in 0.3.0-beta: the in-game
   editor has the HD2R Editor's Enemies pages (Terminids, Automatons, Illuminate, Structures, Other Entities). They
   cover about 1,170 entities and about 38,800 fields, every one the HD2R Editor lets you edit there. The fields are
   health, armor, damage zones, attacks, the bug hives' director multipliers, unit size, spawners, drop-ship transports,
   stratagem jammers, bug holes and gore. Spawn rosters and compositions are built too. The Helldiver's main health and
   size and the Solo Silo's health come with it.
3. Demolition templates, destruction models and mission settings (the other Spawning & Destruction pages).

For custom models, a weapon can be built from a glTF model with PNG textures, animations and sounds of its own since
0.5.0-beta ([models](modding/models.md)). Copied units still need working physics and AI (the blue sentry has neither
yet). Vehicles of their own come in stages: copies of vanilla vehicles shipped in 0.5.0-beta, and a model of a
vehicle's own is next.

The launcher should show which mods hook what and where mods conflict
([SDK roadmap, phase 5b](sdk-roadmap.md#events-hooks-and-registries-phase-5b)).

## Platform and install

Linux support shipped in 0.2.0 as experimental ([linux.md](linux.md)). Testers in issue 1 have run the game under
Proton, but co-op on Linux, the Steam ownership check under Proton, and Steam as a Flatpak or on the Steam Deck are
still untested.

Setup downloads the supported build from Steam's servers for the player's account (a QR code sign-in that keeps
nothing), copying what Steam's install shares with it. With no phone, Valve's SteamCMD downloads it, the password typed
into SteamCMD's window. Steam's console download is the third way, with no sign-in in HellForge, and the fallback. A new
Steam build of HD2 needs nothing published. It replaced the build patches, which carried game data from
files.hf-mod.com; it still needs a full run with a real account.

Setup still needs a full run through its GUI on a fresh PC.

### Launcher updates

Status: first step done in 0.5; installing is planned.

On start the launcher asks GitHub for HellForge's releases. When one is newer than the version it runs, the sidebar
says "HellForge X is out" above the version, and pressing it opens that release's page. The nightly build is not
offered, and nothing is downloaded: the new version is still installed by hand. A launcher with no internet, or one
GitHub doesn't answer within 10 seconds, shows no notice and works as before, as does one that gets an answer it
can't read.

The request is one read of `api.github.com/repos/SkyeShade/HellForge/releases` with the User-Agent
`HellForge-Launcher`: no account, no token and nothing about the PC or the version it runs. Settings, UPDATES,
"Check for a newer HellForge when the launcher opens" turns it off (`updateCheck` in `launcher-settings.json`); then
the launcher asks nothing.

Next, the launcher should install it for you: download the release, check it, swap the files and restart.
Pre-releases would then only show to players who opt in; today every HellForge release is a pre-release, so all of
them are offered.

## Known issues

| Issue | Workaround |
|---|---|
| Smart App Control blocks HellForge's unsigned programs and DLLs ("An Application Control policy has blocked this file"). Setup and the launcher warn, and name the blocked file; signing is being decided ([code-signing.md](code-signing.md)) | Turn Smart App Control off. Windows may not let you turn it back on without a reset ([troubleshooting.md](troubleshooting.md#smart-app-control)) |
| HellForge's editor and the HD2R Editor clash | Use one at a time |
| Antivirus programs can quarantine HellForge's files | Add an exclusion for the install folder ([troubleshooting.md](troubleshooting.md#antivirus)) |
| A crash at `helldivers2.exe+0x626296` | When the game closes it's the game's own crash on quitting, nothing to fix. During play it is the job pool running full, which HellForge now waits out ([crash guards](crash-guards.md)). If `modloader.log` says the pool was `still full after 10 s`, please attach the crash report |
