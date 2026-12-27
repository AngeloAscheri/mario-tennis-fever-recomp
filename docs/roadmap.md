# Roadmap

The open work, in order. Each item becomes one or more issues; the issue says who is on it. Findings go in
[research.md](research.md).

## F0 — CPU: lift the code

- [x] Lifter from mkw-recomp, adapted (`MTF_` marker and switches, `recomp/versions.py` with both known builds).
- [x] `main`, `basic` and `sdk` lift with 0 unsupported instructions (both versions).
- [x] Differential test of the lifter's ARMv8.1-8.3 classes against Unicorn (`tools/cpu/lift_diff.py`, 2000 of 2000, in CI).
- [x] The same over every instruction shape of the game's code (`tools/cpu/lift_game_diff.py`, local, needs the dump): 1,541 of 1,542 agree, the last is `stg`, which Unicorn does not run.
- [x] [#5](../../../issues/5) Spin waits: `tools/cpu/spin_waits.py` (mkw-recomp's) fills `recomp/patches-mtf-*.txt`: 24 in
      each version (main 6, the engine basic 13, sdk 5), lifted through `rt_spin_gate`.

## F0b — Unpack the engine (the first blocker)

- [x] [#1](../../../issues/1) How `nxboot` turns its payload into `basic.nrs` ([research.md](research.md#the-engine-payload-solved-24112026)).
- [x] `tools/unpack_engine.py`: rebuilds it from the user's own `main`; the SHA-256 matches the game's `.nrr`.
- [x] `basic` is a module of `recomp/layout.py` and lifts.

## F1 — OS: boot on the Horizon host

- [x] mkw-recomp's `runtime/` imported unchanged (dd30104), then adapted (the list: `runtime/MTF.md`).
- [x] Load `nxboot` + `basic` + `sdk`; `nn::ro::LoadModule` answers with the lifted `basic` and runs its constructors.
- [x] RomFS host serving `42` and `.nrr`; save data; the engine's entry runs; `build/mtf --boot` passes.
- [x] [#3](../../../issues/3) The engine's font set-up (the shared fonts are served decoded, as the console does), nn::oe's
      message queue and display resolution, the profile image: a 20 s run ends cleanly, presenting 60 fps.

## F2 — NVN2

- [x] The NVN2 entry points Tennis asks for that MKW never did: the 22 `nvnProgramBuilder*` procs are the driver's own
      accessors (2 to 11 instructions, no call), handed out through its proc table.
- [x] The NVN2 driver's proc table in Tennis's `sdk` (`version.c` `sdk_*`, `tools/gpu/nvn2_procs.py`: 726 procs), and
      its own `nvnDeviceGetInteger` answers (API 231.30; the base game had Mario Kart World 1.0.0's, 327680 its 1.8.0's).

## F3 — Shaders

- [x] mkw-recomp's `sm86/` translator and `tools/shaders/` imported unchanged; the programs a run meets
      (`MTF_SPIRV_DUMP=build/shader-dump`) translate with `tools/shaders/translate.py --dumped build/shader-dump`:
      27 of 27 valid SPIR-V. The first text is drawn. Through the tutorial's court: 438 of 438 (a shadow sampler with a
      bias needed `GL_EXT_texture_shadow_lod`, as textureLod already did).
- [x] [#11](../../../issues/11) Every program of the game, not only the ones a run met: all are in `42` (#2), in three
      NARC member wrappers `tools/cra.py` did not open (LZ4, Deflate, `MMMM` pieces). 35,045 programs, 35,044 translate;
      a free match draws everything from the setup's SPIR-V alone ([research.md](research.md#shader-programs-the-archive-does-not-hold-15122026-solved-21122026-it-holds-them-all)).
- [ ] The sea of clouds' TES (`shader/sea_of_clouds`): its tessellation parameters word is not understood yet, and no
      scene tried so far draws it ([research.md](research.md#shader-programs-the-archive-does-not-hold-15122026-solved-21122026-it-holds-them-all)).
- [x] The controller button icons came out as "?": the stand-in fonts lacked the Nintendo extension font's glyphs.
      They get icons of their own where the button is known, a blank button elsewhere, or the console's font with
      `--ext` ([research.md](research.md#the-button-icons-27112026)).
- [x] 631 of the 633 programs in the translator's switch form are structured (loops with a `break`, jumps into a
      sibling's else-part, `BRX` jump tables): RADV took seconds and gigabytes to compile the largest, and the setup's
      prewarm of every program pair ran out of memory. It now takes 7 s and 3.7 GB, and the setup runs it again
      ([research.md](research.md#the-switch-form-and-the-prewarms-memory-17122026), #16).
- [x] The last 2 programs in the switch form (36 KB fragment programs): a jump out of a loop past the instruction after
      it is a `break` with a flag. None of the archive's programs keeps the switch now
      ([research.md](research.md#the-switch-form-and-the-prewarms-memory-17122026)).
- [x] Which buttons U+E0AB ("Confirmar"), E0AD, E0AE, E0F1 and E0F2 are: A, X, Y by their place, plus and minus, from
      the engine's own table ([research.md](research.md#the-button-icons-27112026)). The stand-in fonts draw them all.
- [x] Programs with prepared SPIR-V that a run now and then did not find, losing an effect for the rest of the session:
      their length came from another program loaded at the same address before
      ([research.md](research.md#shader-programs-the-archive-does-not-hold-15122026-solved-21122026-it-holds-them-all)).

## F4 — First picture

- [x] The intro movie plays (VP9 through main's `movie::` library and the SDK's `nn::movie` extractor, decoded with
      libvpx) and the title screen draws on Vulkan.
- [x] The title screen's text samples its font (it read the movie's texture: two texture pools shared one slot table).
- [x] Only some characters of the title screen's text are drawn: the glyph staging texture was taken as written by
      the GPU ([research.md](research.md#the-texts-glyph-cache-27112026)).
- [x] Some movie frames showed blocks of an older picture, and the movie stood still for seconds: packets the decoder
      answered busy were dropped by the engine ([research.md](research.md#the-intro-movies-lost-packets-18122026)).
- [x] After the title screen (A): `CallCommands with a null handle` from `basic+0x11a6b38`. The control memory's usage
      saturated, so the engine took recordings as empty ([research.md](research.md#the-engines-cache-of-recorded-commands-26112026)).
      The run now reaches the court of the first-run tutorial in 3D (60 s, no stop).
- [x] The court's lighting drew a grid of dark triangles: indexed quads were drawn as a triangle list.
- [x] The court is covered by a blue haze: the fog volume's 64 slices were all drawn into its first one, which a
      passthrough geometry program selects per draw. Passthrough geometry programs are translated and drawn
      ([research.md](research.md#geometry-programs-27112026)), with every viewport and scissor; the shadow cascades
      come out with them.
- [x] The shadow cascades' viewports exceeded `maxViewportDimensions` (Vulkan validation), undefined on other drivers
      than RADV: drawn through legal ones, the last stage before the rasterizer applying the difference
      ([research.md](research.md#viewports-past-the-devices-limits-18122026)).
- [x] Tessellation: the free match (`tools/run/scripts/match.txt`) draws one program a frame with TCS, TES and a
      geometry stage that emits its own vertices: the grass blades around the players' feet. Translated and drawn
      ([research.md](research.md#tessellation-27112026)); 128 such programs are registered, the others not yet met.
- [x] An FS of the free match samples a 2D `R16G16_UNORM` texture with a depth compare (Vulkan validation
      VUID-vkCmdDrawIndexed-None-06479): colour textures in shadow slots read a depth twin drawn from their first
      channel ([research.md](research.md#colour-textures-in-shadow-slots-15122026)).
- [x] On an HDR display the colours were saturated: the SDR picture went to an HDR10 swapchain as PQ. HDR10 only for
      a game that asks nn::vi for HDR; Tennis never does ([research.md](research.md#hdr-output-and-an-sdr-game-15122026)).
- [x] The upper stands had no crowd: the billboards' rectangles come from a compute program whose texture handle is
      in a uniform register (`TEX.URC`, now translated), and their camera block from a view of a buffer that the engine
      makes by patching the NVNbuffer's offset field, at the NVN2 driver's +0x18 and not where the runtime had it
      ([research.md](research.md#the-crowd-in-the-stands-27112026)).
- [x] One frame of the main menu's transition into Historia was solid blue, and a cutscene of Historia's intro stayed
      half-way through a cross-fade for 20 s in one run: both play movies (the menu's tiles, the cutscenes), and that
      run's log has over 512 packets lost to a busy decoder, the intro movie's fault
      ([research.md](research.md#the-intro-movies-lost-packets-18122026)). Neither is seen since
      (`tools/run/scripts/historia.txt`, every frame of the transition).
- [x] The grass is speckled with black: an EXIT's own predicate operand was dropped, so the lanes under the
      court's alpha threshold that were not killed exited with 0 as albedo and normal
      ([research.md](research.md#exits-predicate-operand-27112026)).
- [x] The tutorial's message boxes show no text: the same glyph cache ([research.md](research.md#the-texts-glyph-cache-27112026)).
- [ ] Some runs skip the movie and show a black screen with a few glyphs instead: find what decides it. Not seen in 5
      runs of 18/12/2026 (each played the movie); the last one seen was on 15/12, which created no decoder at all.

## F5 — Playable

- [ ] Controllers, audio, movies, saves. Reached: the tutorial ends and saves, the menus, a free match plays to its end,
      saves and unlocks a character, and the next starts (`tools/run/scripts/matches.txt`,
      [research.md](research.md#a-match-to-its-end-27112026)). The intro movie's left channel was silent: fixed
      ([research.md](research.md#the-intro-movies-silent-left-channel-18122026)).
- [x] The game's button icons follow the controller or keyboard in use, in pictures and in texts, and its buttons keep
      their place on any controller ([research.md](research.md#the-button-icons-27112026)). Left: a text already on
      screen changes only when the game writes it again.
- [x] The main menu's network entries, offline (22/12/2026): Juego local and GameShare stopped the run (`nn::socket`'s
      `Initialize(Config)`, `nn::streamplay`). They answer as a console with nobody near: back to the menu, as Partido
      clasificatorio and Multijugador en línea already did.
- [ ] The modes past their first screens (22/12/2026, 327680, no stop and no program without SPIR-V so far): Historia
      through its prologue, the academy's halls, the director's office, its courtyard (saved and loaded
      there) and the training centre: two lessons and the trampolines' first level passed, the obstacle course played;
      the Mushroom Cup's first match, played to its end (lost, retried by the game); the first tower, lost and retried.
      23/12/2026, with `tools/run/autoplay.py` playing and its score helped along: the Mushroom Cup won, with its trophy,
      the unlocks and the next cup; the first tower won, its ten levels (singles, doubles, two and three against one,
      rings, the Piranha Plants, returns) on several courts, and the second one unlocked. One stop on the way, fixed: a
      thread's stack made from the memory of a texture still being uploaded.
      Historia's first match, the practical exam against Toad, won 3-0 the same way, and its sticker given. On the road
      to it: the lessons of the three basic shots and the serve, and the first level of the trampolines, the obstacle
      course (its points helped along), the disc throw and the hammer. Not reached: the rest of Historia (the infant
      class's last two stickers, then levels E to A), the other cups and towers.
      27/12/2026: the Flower Cup won, the Star Cup up to its final against Bowser (played, not won); Popurrí's special
      matches (galactic, Wonder, racket factory, pinball, forest, ring shot) and its score challenges (rings for two and
      four, Piranha Plants, Pasabolas); a doubles match with four controllers on one PC; the doubles Mushroom Cup's first
      two matches; the second tower's first two
      levels. One failure found, fixed: the Fire Bar racket's flames were not drawn
      ([research.md](research.md#attribute-components-a-program-does-not-write-27122026)). Not reached: the end of a
      doubles cup, the rest of the second tower and the third.
- [x] Reflections were black everywhere (22/12/2026): the reflection cubes are 2D arrays the runtime could not read as
      cubes. See [research.md](research.md), "Reflection probes".
- [x] The GPU ran hotter than the game needs on a discrete AMD card under Linux: its clock was held at the peak. It follows
      the load now, for half the power ([research.md](research.md#what-a-match-costs-the-gpu-22122026)).
- [x] The menu's internal resolution (`MTF_RESOLUTION`) did nothing in Tennis: it rewrote files of Mario Kart World's. It
      is 720, 1080 or the game's own now, live ([research.md](research.md#the-size-the-game-renders-at-24122026)).
- [ ] Above 1440 lines: the engine has a multiplier for its targets (`basic+0x17999d4`), not tried.
- [ ] Steam Deck: not measured. The shadow maps cost a third of what they did
      ([research.md](research.md#the-shadow-cascades-geometry-stage-24122026)).
- [x] `MTF_OPERATION_MODE=handheld`: the game opened the controller applet on every frame, as the handheld controller did
      not report its two sides connected (24/12/2026).
- [ ] `--probe-vkmem` with `MTF_SHADOW=0` (imported pools) stops at its write-watch count: 64 pages reported, 4 written.
      Likely the fast scan's one-time report, as in `--probe-gfx-abi` below; not confirmed.
- [x] `--probe-gfx-abi` failed 4 write-watch checks on Linux: the probe's fault. The fast resetting scan (`MTF_WW_FAST`)
      reports once each page nobody touched, by design, and the probe drained 8 of the heap's 512 before counting.
- The port is played with a traditional gamepad. Realista, the motion mode for single Joy-Con held upright, is not
  planned; a contribution is welcome. Where it stands (21/12/2026): `runtime/sdk/ov/ov_input.c` reports every player
  as a full-key controller (or handheld), so the game finds no Joy-Con and Realista goes back to the menu. Reporting
  player 1 as a right Joy-Con (style 0x10, handle style index 7) makes the title screen ask for L + R, which reaches
  the menu; the single Joy-Con's buttons, its sensors held upright and the swings are still to do.

## F6 and later

- Stability on more GPUs, performance, Windows build, a setup/launcher, translations of the start screen.
