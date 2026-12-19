# runtime/core/boot

Boot: the program entry point, the game code tables, module loading, patches and the game clock.

On 1.8.0, regenerated game tables with `uiproj` fit each DrawInfo at its projection writer using its rendering
viewport (#197). Two-player halves at 32:9 are already 16:9; shared UI and four-player quarters use their own
aspects. All projection readers see the same fit. Older tables keep the existing draw-time hooks.
The pannable `Map_00` layers keep that fitted projection even when larger than the canvas: expanding them as
backdrops makes the terrain slide faster than the location illustrations. Two-player character-selection footer
bands fill their player halves, with Sort prompts at the outer edges. The character-list mask blending remains separate work.

| File | What it is |
|---|---|
| `main.c`, `boot.c` | Program entry (`MTF_ALLOW_PTRACE=1` lets gdb attach; before it, the first constructor tells a CPU without AVX2 so in a box) and boot sequence; `--boot` stops at MKW's first NVN call (1.0.0 `main+0xcf3a5c`, 1.8.0 `main+0xdd07c8`). `main.c` also runs the start screen and then the game in a new process, and takes the player back from the game to the start screen (the native overlay's Close game): on Windows the start screen's process waits, and runs the start screen again when the game ends with the exit code that asks for it; on Linux the game replaces itself with the start screen. A crash or the window's close button ends everything |
| `gamelib.c`, `gamelib.h` | Game code tables (modules, functions, ExeFS hashes, patches): linked into `build/mtf`, or loaded from `mtfgame.so`/`mtfgame.dll` in the selected installation folder in the player's build (`build.py --dist`), with its header id |
| `loader.c` | Loads the modules at their addresses, relocations, import binding, constructor flag (with Switch 2's `PACIBSP`); `--probe-loader` compares against 327680's numbers (another version's are printed only) |
| `game.c` | The game clock (`frame_step_*`: each present adds its interval in 60 Hz ticks); the world clock of A/B runs (`MTF_AB`) counts from the first present, or from the `MTF_SEQ_UNTIL` event; the game's frame for NVIDIA Reflex and AMD Anti-Lag 2: it starts when the game's present returns (`frame_update_presented`) |
| `power_hold.c` | `MTF_POWER_PROFILE` (Settings > Graphics, Linux, on by default, live): the system's "performance" power profile held while the game runs, on a thread of its own (`plat_power_hold`; #1081); `ab` holds it in the B blocks |
| `frame_jit.c` | `MTF_LOW_LATENCY`: the game's acquire waits until the next display slot minus the frame's measured work (acquire to GPU done, 90th percentile, plus a margin), so the frame and its controller read are younger on screen |
| `version.c`, `version.h` | The fixed guest addresses of each game version (the base game, 327680), chosen by `RtGame.version`: the NVN2 proc table, the boot checkpoint, the engine module and `init_array` sizes; a field at 0 turns its feature off |
| `patches.c` | The code patch sets of the game code's tables (`recomp/patches.py`): each set's switch at start and live (`rt_patch_switch`), and the patch page after `main`'s image for their host functions. Tennis's tables have no sets yet, only spin waits |
