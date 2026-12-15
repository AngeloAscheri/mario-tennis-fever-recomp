# Changelog

Each version's section is the body of its GitHub release (`tools/build/notes.py`, with
`docs/project/release-template.md`): a summary paragraph, `### Changes`, `### Tested` and optionally `### Known issues`.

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
