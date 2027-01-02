# Crash guards in the renderer

<!-- diataxis: explanation -->

The game's renderer crashes in two places on build 25480438. Both happen most on a slow PC under Direct3D 11
(`--use-d3d11`). The loader guards both from the start of the session (`native/mod-loader/render_guards.c`). Each
guard sends the crashing case to the path the game already has, so it adds no new drawing or skipping.

| Crash | What the game does | The guard |
|---|---|---|
| `helldivers2.exe+0x732040` | A material still binds a resource that has been freed. Its slot reads `0xFFFFFFFF`, and the binding reads entry -1 | A freed slot takes the path of the null handle: the slot is bound empty, or nothing is bound |
| `helldivers2.exe+0x626296` | The job pool (8192 jobs) is full for a moment. Its allocator gives up after 33 spins without writing the new job's handle, and the caller reads the handle anyway | The thread waits 1 ms at a time while workers finish jobs. It gives up as the game did when no job finishes for 0.5 s (the game quitting, or stuck) or after 10 s. When the game was told to quit with exit code 0, it ends the game there with exit code 0 instead |

## What is guarded

Every lookup of a handle read from a material's data that has a null-handle path: eight in all.

- the material binding loop: textures, other views, buffers, and buffers and UAVs;
- the view lookup;
- the compute binding: buffers, views and structured buffers.

The guard acts only on `0xFFFFFFFF`. A slot that was freed and then reused would bind another resource; it would not
crash.

## What is not guarded

- **Constant buffers of a material** (`0x73197D`, `0x730701`). Their null path reads data inside the material, which
  is not a safe stand-in for a resource that was freed.
- **Copy, update and command lookups.** They take handles from the command the game is issuing, not from a material,
  and no crash report shows them.
- **The cause.** Why a resource is freed while a material still binds it is unknown.

## In the log

`modloader.log` says what the guards caught, at most every 10 s:

- `render guards: ... bound as empty in the ...`: a freed resource was caught.
- `the job pool ran full`: how often, and the longest wait.
- `saw no job finish`: the wait stopped because nothing finished, and the game crashes next.
- `the game is quitting and a full job pool saw no job finish`: the game was quitting after a mission and its job
  workers had stopped, where it used to crash. HellForge ended it with exit code 0, as a normal quit (#332).
- `still full after 10 s`: the wait ran out during play. The game crashes next: please attach the crash report.

The analysis behind each guard is in the comments of `render_guards.c`. Its test,
`native/mod-loader/test/render_guards_test.c`, runs every guard on a synthetic image.

## Outside the renderer: `game.dll` across a 4 GB boundary

Windows picks where `game.dll` is mapped, and the image can lie across a 4 GB boundary, such as `0x7FFB00000000`. In
every known crash, the boundary was at or below `game.dll+0x3740000`. Two starts with one further up went fine
(#291, #563).

In the crashes, the copy protection leaves the pointers inside the image unmoved. They still point into its preferred
place, from `0x180000000` on, where nothing is mapped. The game then dies seconds after the start, either in `ntdll.dll`
as it reads `0x182113AD8`, or in no module, at `0x18210EE10`.

`native/steam-cloud/game_room.c` prevents it. Before the game loads `game.dll`, it holds 64 KB below each boundary, so
Windows maps the image elsewhere. The memory is let go once `game.dll` is mapped. `near game.dll: the image at ...` in
`modloader.log` gives its place.
