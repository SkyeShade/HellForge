# Bundled Vanilla Plus Megapack 0.2.8 safety port

This records the original safety-only increment. See the [cumulative port](NIGHTLY_CUMULATIVE_PORT.md) for the later work.

This uses the bundled Megapack in [HellForge 0.6.0-nightly.20261127][nightly] as its base:
commit `a6ddbdf293881336881bc7420aa979833983bdb7`, Steam build 25480438, SDK 20.
The bundled mod identifies as `0.2.8+hf-bundle.1`. Its mod ID, component settings keys, minimum SDK,
and cooperation metadata are unchanged.

## Source provenance

- The [standalone release][standalone] is 0.2.8. The verified release ZIP has SHA-256
  `bc184feccfc085bae544ad5a3407a992a4cb3f97978564aa32f17e0fb72f5b9f`.
- The 0.2.7-test.6-memory-safety ZIP has SHA-256
  `1cebf702eec81049b42c6a13f7c4f9594e1349472ecadc8407a21f75bc8d3d78`.
  Both contain the same 261 files. All 245 product source files, data and build scripts match byte for byte.
  The ZIP, DLL, manifest, build identity and three documents differ. The shared source-set digest is
  `49a5ba78176383fbc9a059d22e4bb1485e353b8290e21b5f219d5011ba8ac2a5`.
  It hashes sorted lines of each source file's SHA-256, two spaces, and its repository-relative path.
- The standalone 0.2.7 reference ZIP has SHA-256
  `23ad665f31a19bd3be13c14bfd6237d9bd4b667a25caa4ea435ddd6b42958812`.
  The 0.2.7 to 0.2.8 source comparison found 50 changed paths across 24 existing components and core.
  Of those target files, 29 match the standalone 0.2.7 source exactly. Three files required a manual merge.
- The Megapack's existing [0BSD licence][license] stays with the code. No shipped DLL, game content,
  proprietary asset, standalone Lua companion or data archive is copied into this branch.

## Changes by area

| Area | Source evidence carried into the bundle | Limit of that evidence |
| --- | --- | --- |
| Deployment and gameplay | Recheck current owner, record and writable state for Hellpod Drop Hold, Hellpod Steering Unlocked, Enemy Collision Synchronized, Controllable Hover Pack, Consistent Vaulting, Shallow Water Diving, Sentry Aim Retention, Arc Thrower Revamped, Holster Your Shield and Reinforcement Beacons Fixed. | A check can refuse a stale operation. It does not identify the cause of a prior crash. |
| Menus and controls | Mod Bindings, Mod Options, Clickable Scrollbars, Ship Station Hotkeys and Better Lobby Management recheck live UI or input targets before using them. Stratagem Hero Expanded validates retained selection data before updating it. | The bundle keeps its existing native tabs. These changes do not import the standalone F4 panel, Lua options or Lua bindings. |
| Effects and cleanup | Armory Preview Cache, Flame Damage Fixed, Laser Sentry Cooldown, Foliage Pass-Through, Sticky Grenade Handles and Match Your Colors recheck records or owned values before editing or restoring them. | Correctly refusing a changed Armory widget is distinct from item catalogue bounds. There is no conclusion about the cause of any crash. |
| Forecast, sound and core | Forecast verifies its current screen or dispatcher; Sound Systems Rebalanced refreshes the sound target/functions; core rejects a hash-table lookup if its header changed while it was being read. | Forecast computes and logs as before. The bundled copy does not add a renderer or require Bingus Shared Loader. |

## Bundle-specific adaptations

- Hover Pack keeps HellForge's current entity-record resolver rather than switching to the standalone
  descriptor route. The cached avatar's player, owner and registry roots are checked before reuse.
- Forecast refuses a second dispatcher while the first owns handles. It still uses the bundle's original
  interface and has no added standalone renderer or companion files.
- Native Mod Bindings checks live label and title ownership before editing a binding page, and verifies
  them again after the game rebuilds it. A foreign fourth tab is left untouched. A foreign fifth is
  left in place when MODS owns the fourth. If the label pool is full, MODS stays usable without MORE
  MODS; adding the optional fifth is retried no sooner than 60 frames.
- HellForge's relocated entity records and item catalogue stay supported. The bundle keeps F9 for
  unassigned Hellpod Deployment and does not replace F8 or overwrite a player's saved bindings.

## Crash records and circumstantial signals

**Post-change field reports.** The project owner relays that users reported their crashes stopped after
installing the standalone build with these safety changes. We could not reproduce the original crashes
under comparable conditions. The post-change reports are observational evidence that the overall
update helped those users. They do not identify the cause, isolate which change helped, or establish
that the nightly bundle port itself has been tested in-game.

- **Solo deployment, two anonymized 0.2.7 session archives dated 28 November 2026.** The minidump summaries
  show an invalid memory read in one session and integer division by zero in the other, both in the stock
  game executable about 3.6 seconds after mission start. Megapack addresses found among raw stack words
  are not confirmed call-stack frames. The two recorded failures do not establish a shared cause.
- **Co-op host, separate anonymized 0.2.7 session, 29 November 2026 at 08:57 UTC.** HellForge recorded a
  fail-fast (`0xC0000409`) in `game.dll` about 35 seconds after another player joined. The recorded stack
  contains `game.dll` and `helldivers2.exe` entries, no Megapack frame. A minidump was not available
  for this case, so the engine's reason and a full stack could not be verified.
- **Timing lead in that co-op session.** Match Your Colors logged a remote weapon inventory row moving
  160 ms before the fail-fast, even though its local colour option was off. Transmog logged that it
  left worn materials untouched 158 ms before. The timing puts those paths on the investigation list;
  neither message demonstrates a write to the faulting data or proves which code caused the failure.
- **Separate warning in the co-op archive.** Armory Preview Cache repeatedly rejected catalogue bounds.
  That is a recorded cache problem, not a demonstrated link to the fail-fast. The 0.2.8 widget cleanup
  guard checks a different operation and is not evidence that either problem is fixed.

## Verification and the remaining gate

- Compiled and linked the Windows x64 bundle with the pinned Zig 0.17.0, SDK 20 and the same compiler
  flags as HellForge's bundle build. The compiled version string and all four original DLL exports were checked.
- All 26 synthetic C fixture executables linked. Strict portable tests using the actual lookup,
  Forecast dispatcher and native binding ownership routines passed with UBSan. The stock routines
  failed the corresponding synthetic checks before the port. These checks did not reproduce the reported game crashes.
- The pack lint reports no new warnings against its pinned baseline. The 74 remaining warnings are
  pre-existing long comments; the pinned bundle reports 75.
- **Not run:** the Windows runtime fixtures, LuaJIT fixtures, launcher packaging smoke test or the game.
  The existing fixtures' exact read-budget assertions still need checking against the extra validations.
  Neither fixes to any deployment crash nor compatibility with an unmodified co-op client are established.

[nightly]: https://github.com/SkyeShade/HellForge/releases/tag/nightly
[standalone]: https://ayakamods.com/mods/vanilla-plus-megapack.6234/
[license]: ../LICENSE
