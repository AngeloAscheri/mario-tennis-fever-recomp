# runtime/input

| File | What it is |
|---|---|
| `input.c`, `input.h`, `input_map.*` | Controller state and remapping; one gamepad per player for local multiplayer (`MTF_VIRTUAL_PADS=N` adds N virtual SDL gamepads to try it without controllers); the last device used (keyboard or controller, for the button icons). The gamepads are read by a thread of their own (`MTF_INPUT_THREAD`, on): the scan, `SDL_UpdateGamepads` and every gamepad's state under the SDL lock, published as a sample; the game's polls ask for one and wait 4 ms at most, so SDL listing devices again when a gamepad connects or goes to sleep (hundreds of ms under its joystick lock) no longer stops the game, and rumble is sent from that thread. A racing wheel's slot is still read on the caller's thread. `MTF_INPUT_STALL_LOG=1` times the steps |
| `input_power.c` | Each player's controller battery (discussion #516): SDL's power state, a Switch 2 controller's voltage band from `switch2.c`, or on Linux an xone Xbox pad's sysfs level band (`linux_power.c`); the text the menu and the start screen show, and a thread that puts up a notice once when a battery drops to 15 %. Test: `MTF_BATTERY_TEST=<percent>` puts every gamepad on battery at that level (with `MTF_VIRTUAL_PADS=N`) |
| `linux_power.*` | Linux only (not built on Windows): Xbox pads on the xone driver, whose battery SDL leaves UNKNOWN, read from `/sys/class/power_supply` (level band only, shown as High/Medium/Low; matched by Xbox order, other makes in earlier slots shift no index); checked by `tests/runtime/input/test_linux_power.py` |
| `input.c`, `input.h`, `input_map.*` | Controller state and remapping; one gamepad per player for local multiplayer (`MTF_JOYCON_COMBINE=0` keeps a left and a right Joy-Con as two mini-gamepads (SDL joins them by default; set before SDL starts); `MTF_PAD_P2=1` assigns the first gamepad to player 2 for keyboard + controller play (the Controls row "Keyboard + one controller"; turned on or off live, the open gamepad moves at the next scan, `pad_p2_follow`); a row per controller in the Controls tab trades places with the player before, live, `input_pad_swap`; `MTF_VIRTUAL_PADS=N` adds N virtual SDL gamepads to try it without controllers); the last device used (keyboard or controller, for the button icons); the hacks' controller pairs (`MTF_HACK_PAD`: Minus + ZR, ZL, R are F2, F3, F4 while turbo or the freeze keys are on, `input_hack_gate`; read by `input_pad_hack` when a frozen game stops polling) |
| `input_script.*` | Button script (`MTF_INPUT_SCRIPT`; a `p<N> ` prefix presses for player N, also through `ctl press`; paused while an `MTF_SEQ_HOLD` phase lasts; a `<phase>+<ticks> BUTTON` line counts from the start of that phase, with `MTF_SEQ_WATCH=1`); the A button of `MTF_SKIP_MOVIES` (`core/hacks/skip.c`) and `MTF_CTL` presses |
| `input_sdl.*`, `input_wsys.h` | SDL3 back end; the screen held on only while there is input, for the game's window and the start screen (`input_sdl_screen_keep`: five minutes without a key, the mouse, a touch, a button or a stick past a third of its travel let it sleep) |
| `input_touch.*` | The touch screen as `nn::hid`'s `TouchScreenState` (`MTF_TOUCH`, on): the window's fingers, and the left mouse button with `MTF_MOUSE_TOUCH` (off; the mouse camera is off then), mapped from the picture's rectangle (`gfx_picture_rect`) to the 1280x720 panel; a finger reported once with Start and once more with End after the lift, so a tap between two of the game's reads is not lost (from mtf-neo, MIT) |
| `motion_fusion.c` | Gyro and accelerometer, and the Shake Controller action's motion (`motion_shake`, `MTF_BIND_SHAKE`, discussion #1203: while its key or button is held, `ov_input.c` adds a 6 Hz shake to what the sensor reads, or to a controller at rest). Under Steam Input (#882) player 1's come from the controller Steam hides behind its virtual gamepad, which has none: `input.c` (`steam_reveal`, `motion_source`) clears `SDL_GAMECONTROLLER_IGNORE_DEVICES` and opens that controller for its sensors only, never as a player (`--probe-pads` checks both) |
| `dsu.c`, `dsu.h` | Cemuhook / DSU (DualShock UDP) motion client (`MTF_DSU`, off by default; `MTF_DSU_SERVER`, `MTF_DSU_SLOT`): a DSU server's gyro and accelerometer for a gamepad whose driver gives none, such as an XInput pad (#435) |
| `switch2_proto.h` | The Switch 2 controllers' Bluetooth LE protocol (Pro Controller 2, Joy-Con 2: GATT ids, handshake, reports, stick calibration, rumble, pairing), from seedds/mtf-neo (MIT) with our button bits; checked by `tests/runtime/input/test_switch2_proto.py` |
| `switch2.h`, `switch2.c` | Switch 2 controllers over Bluetooth LE (`MTF_SWITCH2`, off by default; SDL has them over USB only): the session on top of a transport (identity, pairing, calibration, features, player lights, rumble), each pad a virtual SDL gamepad with its gyro, so players, layout and rumble work as for any gamepad |
| `renhdrum_host.h`, `renhdrum_host_win.c` | RenHDrum (`MTF_RENHDRUM=1`, off by default, Windows only): the game's own vibration values (amplitude and frequency of two bands per side) played as HD haptics on player 1's DualSense (USB: speaker and trigger kick; Bluetooth: 0x36 report), Pro Controller, Xbox One S or Steam Controller, through `renhdrum.dll` beside the exe (RenHDrum 0.5.0's release asset, which the launcher or the in-game menu downloads when the option is turned on, `tools/prepare/libs.py`; absent or of another version: nothing changes and the log says why). The host side of the bridge below; the SDL motors stay silent while it plays the gamepad. Test: `tests/runtime/input/test_renhdrum_host_win.py` (no controller) |
| `renhdrum_recomp_bridge_win.c`, `renhdrum_recomp_bridge.h`, `renhdrum.h`, `renhdrum_LICENSE-MIT` | trzz1214/RenHDrum's C bridge and DLL header, unchanged (09f44ee, MIT or Apache-2.0, `docs/project/research.md`): loads `renhdrum.dll` and SDL3's functions by name at run time, attaches the gamepads and routes each vibration value to the controller it belongs to |
| `linux_switch2.c` | Its Linux transport: BlueZ over the system D-Bus, libdbus-1 loaded at run time; `MTF_SWITCH2=2` logs each advertising device once |
| `switch2_win.c` | Its Windows transport: WinRT through its C ABI (advertisement watcher, `BluetoothLEDevice`, GATT), its events queued for the transport's thread; `MTF_SWITCH2=2` as on Linux |

Default keyboard (`input_map.c`, changeable in the `.ini`):

| Key | Button | In MKW |
|---|---|---|
| WASD | left stick | steering, menus |
| Mouse, arrows | right stick | camera; world map zoom |
| Space, Enter, E | A | accelerate, accept |
| Left Shift, Backspace | B | brake, back |
| F, X | ZR | drift |
| R | R | drift |
| Q | L | item |
| Z, right click | ZL | item |
| Left click | Y | |
| V | X | |
| 1-4 | D-pad | |
| Tab | + | pause |
| M | − | |
| \ | (none: the port's Mute Toggle) | sound on and off |
| P | (none: the port's First-Person Camera) | race camera from the driver's seat (`core/boot/fpcam.c`) |

The two port rows (Mute Toggle, First-Person Camera) also take a controller or wheel button, in the Controls tab or
as `bind_fpcam = pad:back`: player 1's press does the action (`menu_host_press`) and `input.c` takes it from the game.
