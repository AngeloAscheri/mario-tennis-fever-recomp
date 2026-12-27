# Changelog

Each version's section is the body of its GitHub release (`tools/build/notes.py`, with
`docs/project/release-template.md`): a summary paragraph, `### Changes`, `### Tested` and optionally `### Known issues`.

## 0.4.5

The buttons on screen are the ones in your hands: the game's icons follow the controller or keyboard in use.

### Changes

- The game's button icons, in its pictures and in its texts, show the labels of the controller in use (Xbox,
  PlayStation, Nintendo) or the keys of the keyboard. They follow your bindings and change when you change device; a
  text already on screen changes the next time the game writes it.
- Every controller keeps the game's buttons in their place: the serve is the right button of the four, whatever its
  letter. Before, A/B and X/Y were swapped on a controller without Nintendo labels. The Xbox layout can still be chosen
  in the settings.
- The fireballs of the Fire Bar racket are drawn; they were flat orange discs. Other effects may gain from the same fix.

### Tested

- The AppImage built as the release workflow builds it (Steam Runtime sysroot, glibc 2.31), unpacked and run as
  RecompLauncher runs it, on Fedora 45 with an RX 6700 XT (RADV), once for each version from a fresh folder and with no
  save:
  - update 327680: Easy Setup in 146 s; free matches for 6 minutes at 58.8-60.0 fps, but for one minute at 49.6 while
    other programs took most of the processor; no fatal error and no program without SPIR-V.
  - the base game: Easy Setup in 141 s; the tutorial and free matches for 6 minutes at 59.6-60.0 fps, no fatal error
    and no program without SPIR-V.
- From a development build, on update 327680: the modes below, with a script playing and its score helped along, no
  stop: all of Popurrí's (the Spanish menu's name) special matches and score challenges, a doubles match with four
  simulated controllers, the Flower Cup won, the Star Cup up to its final, the doubles Mushroom Cup's first two
  matches and the second tower's first two levels. The racket's fireballs were compared on the same captured frame
  before and after the fix.
- The icons were checked with simulated controllers and the keyboard, not with a real controller through Steam.
- `uv run pytest -q` (299 tests), the content guard and the runtime built with `--werror`.

### Known issues

- After an update, the setup has to prepare the shaders again for the racket's fix: press **Set up** if it does not
  start by itself.
- Story mode was played up to its first match, in the first class; the later classes have not been played. Neither have
  the last tower, the second one past its second level, or the end of the Star Cup and of a doubles cup.
- Not measured on a Steam Deck: if it is slow there, please open an issue with `logs/mtf.log`.
- A report of an RX 9070 XT at 100 % load is still open.

## 0.4.4

Lighter on the GPU, which should help a Steam Deck most: the internal resolution setting works, and shadows cost a third
of what they did.

### Changes

- The internal resolution is 720p, 1080p or the game's own (2560x1440): the setting did nothing before, so a Steam Deck
  drew four times the pixels its screen shows. On the Deck it is 720p unless you choose another one.
- Shadows take about a third of the GPU time they took, with the same picture: on an RX 6700 XT a match at 720p needs
  3.0-3.8 ms of GPU time a frame instead of 4.8-5.6.
- The list of pipelines the game saves while you play is used at the next start again: since 0.4.0 it was thrown away at
  every start, and they were put together again during play. A small gain: the setup's own list, which holds most of
  that work, was never affected. The lists already saved are kept.
- Handheld console mode no longer opens the controller applet over and over during play.
- The Quality presets no longer count two settings that did nothing in this game (detail distance and shadow size).

### Tested

- The AppImage built as the release workflow builds it (Steam Runtime sysroot, glibc 2.31), unpacked and run as
  RecompLauncher runs it, on Fedora 45 with an RX 6700 XT (RADV), once for each version from a fresh folder and with no
  save:
  - update 327680: Easy Setup in 185 s; free matches for 6 minutes at 57.9-59.7 fps, with another game running on the
    same graphics card for part of it, no fatal error and no program without SPIR-V.
  - the base game: Easy Setup in 184 s; the tutorial and free matches for 6 minutes at 59.0-60.0 fps, no fatal error
    and no program without SPIR-V.
- Both start with the Steam Deck's settings at 1280x720 in a 1280x800 window; this was on the same PC, not on a Deck.
  The pipelines saved in one session are loaded in the next one.
- From a development build, on both versions: the internal resolution changed during a match between 720p, 1080p and
  the game's own, and the picture fills the window at each. On update 327680, the same frames drawn with the shadows'
  old and new cost are equal to the pixel, and a match in handheld mode does not open the controller applet.
- `uv run pytest -q` (297 tests), ruff, the content guard and the runtime built with `--werror`.

### Known issues

- Not measured on a Steam Deck: if it is still slow there, please open an issue with `logs/mtf.log`.
- Story mode was played up to its first match, in the first class; the later classes, the cups after the first and the
  towers after the first have not been played.
- A report of an RX 9070 XT at 100 % load is still open.

## 0.4.3

One fix: the game could stop on leaving a match, with "page state 0, not trapped" in the log. It happened once, in the
first tower.

### Changes

- A new thread's stack can take memory a texture still has to be read from, as on the console: the GPU goes on reading
  it. The runtime closed that memory to everybody, and the picture's upload stopped the game.

### Tested

- The AppImage built as the release workflow builds it (Steam Runtime sysroot, glibc 2.31), unpacked and run as
  RecompLauncher runs it, on Fedora 45 with an RX 6700 XT (RADV), once for each version from a fresh folder and with no
  save:
  - update 327680: Easy Setup in 146 s; free matches for 6 minutes at 57.9-60.0 fps, no fatal error and no program
    without SPIR-V.
  - the base game: Easy Setup in 139 s; the tutorial and free matches for 6 minutes at 58.7-59.9 fps, no fatal error
    and no program without SPIR-V.
- The stop was not made to happen again on purpose: its cause was worked out from the log and the code. The runtime's
  self-test covers it, and it did not come back in the rest of the first tower and 37 minutes of story mode.
- From a development build: the Mushroom Cup, the first tower and story mode's first match were won, to see that each
  mode goes on past its end. Their scores were helped through the game's memory, so this says nothing of how hard they
  are.
- `uv run pytest -q` (297 tests), ruff, the content guard and the runtime built with `--werror`.

### Known issues

- The internal resolution setting has no effect in this game yet.
- Story mode was played up to its first match, in the first class; the later classes, the cups after the first and the
  towers after the first have not been played.
- A report of an RX 9070 XT at 100 % load is still open; this version changes nothing there.

## 0.4.2

Reflections work: metal and glossy surfaces were black, or missing what they should mirror, in every scene. On Linux
with an AMD graphics card, a match takes about half the GPU power it did, at the same frame rate.

### Changes

- Reflections are drawn: the game keeps its reflection cubes as arrays of six pictures, which the runtime could not
  read as cubes, so black was read instead. The golden ball of the Academy's fountain showed it most.
- A discrete AMD GPU on Linux is no longer held at its highest clock all the time: it goes up only while the game
  waits for it. On an RX 6700 XT a match went from 120 W to 62 W, still at 60 fps. `MTF_GPU_CLOCKS=peak` brings the
  old behaviour back.
- The GPU's clock is taken care of also when another program held it as the game started, such as the last run still
  closing: the game gave up on it, and that whole session ran at a low clock with the GPU twice as busy.
- The log says once a minute how busy the GPU was, its clock and its power, and how much of it was the game's own work
  (Linux, AMD): attach `logs/mtf.log` when the game asks too much of a card.
- Every button icon the game names is drawn; some came out blank. An installation gets them when the setup runs again.
- Local play and GameShare go back to the menu when offline: they stopped the game.
- Some effects that were missing are drawn: one shader program could take the length of another.

### Tested

- The AppImage built as the release workflow builds it (Steam Runtime sysroot, glibc 2.31), unpacked and run as
  RecompLauncher runs it, on Fedora 45 with an RX 6700 XT (RADV), once for each version. Easy Setup ran from a fresh
  folder with a build of the same day; the runtime alone was then replaced by the final one (the clock's wait and the
  log's GPU line), and the game started with no save:
  - update 327680: Easy Setup in 145 s; free matches for 6 minutes at 59.1-60.0 fps, no fatal error. Another program
    held the GPU's clock for the first five minutes, and the game took it over when it was let go.
  - the base game: Easy Setup in 140 s; the tutorial and free matches for 6 minutes at 59.4-60.0 fps, no fatal error,
    the GPU at about 59 W.
- With a second match running on the same GPU, its clock went up by itself and the first stayed at 59.8 fps.
- Not tested on an RX 9000 card: a report of one at 100 % load with 0.4.1 is still open.
- `uv run pytest -q` (293 tests), ruff, the content guard and the runtime built with `--werror`.

### Known issues

- The internal resolution setting has no effect in this game yet.
- Story mode was played up to its third training exercise; its matches, the end of a tournament and winning a tower
  have not been reached.

## 0.4.1

Every shader program of the game is translated now: 0.4.0's setup missed about 280, so free matches lacked half the
crowd, the TV cameras, some HUD badges and racket effects. Objects no longer vanish for a whole camera shot when the
game tests many of them for visibility at once.

### Changes

- The setup finds all 35,045 shader programs of update 327680 (33,050 of the base game), not 28,923: many sat in the
  game archive inside LZ4, Deflate and `MMMM` wrappers it did not open (#11). The grass programs found there take their
  tessellation stage from their own control. The setup translates the shaders again.
- Draws the game makes on the result of an occlusion test are decided by every test still in flight, not only the
  last 256: at the Academy the game tests about 330 a frame, and the courts behind the first ones were skipped and
  stayed skipped, drawn as sky. The ball that now and then went missing was likely the same.
- `MTF_SPIRV_DUMP` notes each program the game creates without prepared SPIR-V and saves the shader binary it comes
  from, for finding programs the setup misses.

### Tested

- The AppImage built as the release workflow builds it (Steam Runtime sysroot, glibc 2.31), unpacked and run as
  RecompLauncher runs it, on Fedora 45 with an RX 6700 XT (RADV), once for each version from a fresh folder:
  - update 327680: Easy Setup copied the dump, built the game code and translated and warmed all 35,045 shaders in
    143 s; the game, with the start screen skipped and no save, played free matches for 6 minutes at 58.3-60.0 fps,
    no fatal error and no program without SPIR-V.
  - the base game: Easy Setup in 140 s (33,050 shaders); with no save it played the tutorial and free matches for 6
    minutes at 59.0-60.0 fps, no fatal error and no program without SPIR-V.
- From a development build: the Academy's intro camera shots over several retries, Popurrí's special matches (forest,
  pinball, racket factory, hoop shot) and its Piranha Plant challenge, at about 60 fps.
- `uv run pytest -q` (293 tests), ruff, the content guard and the runtime built with `--werror`.

## 0.4.0

The base game, without update 327680, boots and plays now, and the port carries its own names: the `mtf` executable,
`mtf.ini` and `MTF_*` settings. The intro movie keeps all its frames and both speakers, and the menu shows every text
in every language.

### Changes

- The base game boots: its first NVN call stopped it ("expected basic+0"). With its own shaders, which the setup
  translates from its RomFS, it plays free matches at 60 fps.
- The port's own names instead of the kart game's: the executable, its settings file and settings, the game code
  library and the logs (`logs/mtf.log`). An installation of 0.3.0 keeps its settings and built game code: they are
  renamed once. The desktop's sound mixer shows "Mario Tennis Fever".
- The intro movie no longer stands still or shows blocks of an older picture: the runtime dropped packets the engine
  sent while the decoder was busy.
- The intro movie's sound comes out of both speakers, not only the right one.
- Viewports larger than the GPU allows (the shadow cascades and the grass) are drawn through legal ones, instead of
  relying on behaviour Vulkan leaves undefined. The setup translates the shaders again.
- The SDK calls of Tennis that reach a console service on an offline path are answered (directory entry counts, the
  RomFS mount without a cache, the VP9 decoder's one-size setup, the profanity filter, the network clock task).
- Reflex and Anti-Lag 2 start each frame at the present, and the 24 spin waits of each version are known to the
  lifter (#5).
- The menu texts Tennis changed are translated again in all 24 languages, and four that had no text get one.
- The last 2 shader programs in the slow switch form are structured too.
- The kart game's leftovers go: its title music, racing wheel support, camera, cups, save editor, race scripts, frame
  rate and HUD layouts.

### Tested

- The AppImage built as the release workflow builds it (Steam Runtime sysroot, glibc 2.31), unpacked and run as
  RecompLauncher runs it, on Fedora 45 with an RX 6700 XT (RADV), once for each version from a fresh folder:
  - update 327680: Easy Setup copied the dump, built the game code and translated and warmed the shaders in 127 s;
    the game, with the start screen skipped and no save, played free matches for 6 minutes at 59.5-60.0 fps, no fatal
    error.
  - the base game: Easy Setup in 119 s; with no save it played the tutorial and free matches for 6 minutes at
    59.6-60.0 fps, drawn in 3D, no fatal error.
- `uv run pytest -q` (290 tests), ruff, the content guard and the runtime built with `--werror`.

## 0.3.0

The setup warms the shaders again, so scenes no longer drop draws the first time they appear, and the start screen
takes in a round of mkw-recomp's work: FSR 3 on Linux, four more menu languages and an optional new start screen.

### Changes

- The setup prewarms every pair of shader programs again (#16): the translator now writes all but 2 of Tennis's
  programs as structured code instead of its slow switch form, which had run a 32 GB machine out of memory. The game
  then starts its pipelines from the caches in a fraction of a second.
- Shader programs the game dumps while it runs read their jump tables from their own code, so the 9 of them that fell
  back to the switch form are structured too.
- From mkw-recomp (MIT, up to its cab64b81, taken once): FSR 3 and its frame generation on Linux, Vietnamese,
  Indonesian, Arabic and Hindi menus, faster texture binding, and fixes to the setup and the update check.
- A new start screen, off by default (Settings, General: Interface, New (preview)): tiles and a dock, as on a
  console. Like the classic one it has no Mods page.
- The setup no longer loses the start of its log, nor writes a false "Timeout" stack dump into it: Python 3.14's
  multiprocessing reran its log opening in a helper process.
- The package carries a RecompLauncher setup file: Easy Setup builds the game from a dump folder of the base game or
  update 327680 into the launcher's own data folder.

### Tested

- The AppImage built as the release workflow builds it (Steam Runtime sysroot, glibc 2.31), unpacked and run as
  RecompLauncher runs it, on Fedora 45 with an RX 6700 XT (RADV): its Easy Setup step on the dump folder of update
  327680 copied the dump, built the game code and translated and warmed the shaders in 130 s; the game then started
  with the start screen skipped and played a free match, 60 fps on average with 0 shader programs missing.
- The new start screen's home and About pages in Spanish, with Mario Tennis Fever's names.
- `uv run pytest -q` (275 tests), ruff, the content guard and the runtime built with `--werror`.

## 0.2.0

The first release with a package to install: a Linux AppImage with the start screen and the setup, which builds the
game from your own dump of Mario Tennis Fever on your machine. Nothing of the game is in it.

### Changes

- The setup the start screen runs, from mkw-recomp and adapted to Tennis: it checks your dump (the base game or update
  327680), copies or links it, rebuilds the engine, builds the game code and translates the shaders (`tools/prepare/`).
- The shaders are read from the game's encrypted archive `42`, decrypted from your own dump: 28,923 programs, all
  translated (`tools/cra.py`; #2, #11).
- The start screen is Mario Tennis Fever's: its name, a tennis ball and a court, updates from this repository; no
  Mario Kart World mods page, package picker, Discord activity, or settings that only act on Mario Kart World (its
  hacks, LAN play, HDR tone mapper, detail distance and shadow size).
- The runtime builds without the game and without warnings in CI (#10), and releases are built by GitHub Actions.

### Tested

- The AppImage built as the release workflow builds it (Steam Runtime sysroot, glibc 2.31), run on Fedora 45 with an
  RX 6700 XT (RADV) outside any container: the start screen found the dump tool's folder (base game and update
  327680) and took the newest; the setup copied and checked it, rebuilt the engine, built the game code and translated
  all 28,923 shader programs in about 2 minutes; the game then started from the AppImage to its title screen and ran 75
  seconds at 58 fps with no fatal error.
- The start screen in Spanish: the game files, settings and tools pages.
- `uv run pytest -q`, ruff, the content guard and the runtime built with `--werror`.
