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
  Mario Kart World mods page or Discord activity.
- The runtime builds without the game and without warnings in CI (#10), and releases are built by GitHub Actions.

### Tested

PENDING
