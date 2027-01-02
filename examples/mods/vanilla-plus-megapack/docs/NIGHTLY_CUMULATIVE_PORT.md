# Bundled Megapack 0.2.8 cumulative port

## Source

The baseline is HellForge nightly `0.6.0-nightly.20261127` (`a6ddbdf`, Steam build 25480438, SDK 20).
The earlier [safety-port record](NIGHTLY_SAFETY_PORT.md) records the released archive, equivalent test source and
observational crash evidence. It describes the smaller safety-only increment, not this whole port.

The overflow binding behavior goes back to Megapack 0.2.1. Its original source tree was unavailable.
The released **Megapack** DLL was decompiled as a reference for its behavior. This was not the game DLL.
The submitted code uses licensed 0.2.8 standalone Megapack source and changes for the HellForge bundle.
The [0BSD licence](../LICENSE) remains with the Megapack and the optional Lua clients.
The patch does not include the recovered decompilation, a previously compiled DLL or game assets.
The older behavior was a reference; matching the 0.2.1 panel's appearance is not part of the port.

## Behavior

- The 36 native binding actions and their current assignments remain. The keyboard-only overflow adds 352 slots
  when its screen is available. The opener defaults to F4. Backspace in that panel changes the opener to another
  function key; restart the game to use it. The previous opener still closes this session's panel.
- The MODS title is refreshed when the game reopens a retained page whose tabs the pack owns. A foreign fourth
  or fifth tab is not rebuilt. Binding IDs the settings reader would interpret as comments are refused.
- Better Stratagem Bounce changes eligible added rows only when their flags still match the original row they
  inherit. Different or owned flags are left alone.
- Know Your Constellation can draw through the game's built-in GUI. If no renderer attaches, it still computes
  and logs each forecast.
- The two Lua menu clients are in a separate optional ZIP. The native Megapack does not depend on Bingus Shared
  Loader; the optional client does, and is not installed by default.

## Verification limits

Portable synthetic tests cover the added-row checks, binding IDs, retained-title relabel call, Forecast dispatcher
ownership, overflow key save and reload, and the Lua menu interfaces. They do not verify rendered text or the
gameplay path. The original reported crashes were not reproduced. Full Windows runtime fixtures, actual packaged
launcher installation, and in-game use of the combined candidate are separate checks.
