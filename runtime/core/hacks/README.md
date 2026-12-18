# runtime/core/hacks

Shortcuts the console does not have, for playing and above all for developing faster. All off by default, each with
its `MTF_*` and its row in the "Hacks" tab (`ui/menu/settings_tabs.cpp`), but the pause key, which does nothing until
it is pressed.

| File | What it is |
|---|---|
| `hacks.h` | The hacks' interface |
| `turbo.c` | Turbo (`MTF_TURBO` off/hold/toggle/on/until, `MTF_TURBO_SPEED`, F2 key or Minus + ZR on the controller, `MTF_HACK_PAD`): the pacer, the vsync thread and the guest clock (`rt_ticks`) run N times faster; the window shows at most 60 frames per second |
| `seed.c` | Same randomness (`MTF_SEED=<number>`): the system entropy (svc `GetInfo 11`) and the 21 clock seedings of sead's generator (patch set `seed`) come from that seed: the title screen always shows the same course |
| `freeze.c` | Freeze (`MTF_FREEZE_KEYS`, F3/F4 or Minus + ZL/R on the controller; `ctl.sh NAME pause`, `step [N]`, `resume`): the game thread waits in its present |
| `pause.c` | Pause (F5, always on): the console's HOME button to the game (`gfx_present.c` `gfx_window_pause`, `ov_system.c` `oe_hold_focus`), suspended in its present through `freeze.c` with the audio renderer stopped (`audio/audren.c`); online, where the game asks to be only notified, it runs on out of focus and silent |
| `lock.c` | The hacks' lock (plugin API 6 `hacks_lock`): while a plugin holds it, turbo, freeze (keys and controller pairs) and the input script's playback are ignored where each is read, whatever `mtf.ini` or the environment says, and the Hacks tab greys Turbo, Turbo speed, Same randomness and Freeze out; from API 7 the frame rate is Automatic too, whatever it is set to (`core/boot/game.c` `fps_setting`; the Screen tab greys Frame rate out), as a fixed rate the PC does not hold runs the race slower than real time; it tells the plugin when the seed, a logic rate other than 60 or (API 7) mods' `exefs/` code changes built into the game's code (`core/boot/gamelib.c` `rt_game_code_mods`), which apply at start only, are on |
