# tools

| File | What it does |
| --- | --- |
| `check_content.py` | Refuses game content, keys and generated game code (CI and the pre-commit hook) |
| `docs/check.py` | Every folder README under `recomp/`, `tools/`, `tests/` and `docs/` names its files (CI and the pre-commit hook) |
| `cpu/` | The lifter's differential test against Unicorn ([cpu/README.md](cpu/README.md)) |
| `setup.py` | One command from the user's dump: finds ExeFS/RomFS, rebuilds the engine, lifts the code, makes the fonts, writes `build/game.json` |
| `prepare/` | The player's setup the start screen runs (`prepare/prepare.py`): checks their dump, copies it, rebuilds the engine, builds the game code and translates the shaders into the game folder; from mkw-recomp, adapted to Tennis ([prepare/README.md](prepare/README.md)) |
| `run/boot.py` | Builds `build/mtf`, runs to the current stop and explains it (`--explain LOG` for an old log) |
| `analysis/button_icons.py` | The table of the game's button icons the runtime redraws (`runtime/ui/glyphs/icon_table.h`) |
| `analysis/missing_overrides.py` | The SDK imports of `main` and the engine that no `HOST_OVERRIDE` replaces, by namespace |
| `cra.py` | Reads the RomFS archive `42`: its table of contents from the engine `basic`, every file decrypted and checked against the engine's sums (`list`, `extract REGEX`); `narc_members` unpacks the NARC packages inside (docs/research.md, "The RomFS archive 42") |
| `unpack_engine.py` | Rebuilds the engine `basic.nrs` from the dump's `main` into `build/engine-<version>/`, and the modules folder `recomp/gen.py` lifts |
| `analysis/plt.py` | Names a module's PLT stubs and lists the call sites of chosen imports |
| `make_shared_fonts.py` | Stand-in system shared fonts (BFTTF) from a free font, with button icons of our own, into `build/shared-fonts/`, for nn::pl; `--ext` takes the console's Nintendo extension font |
| `gpu/` | The NVN2 driver of the game's `sdk`: its proc table and its `nvnDeviceGetInteger` answers ([gpu/README.md](gpu/README.md)) |
| `build/`, `i18n/` | mkw-recomp's build (`build/build.py`) and text catalog tools, unchanged |
| `inspect_dump.py` | Prints a dump's version, modules, segments, entropy and SDK version, safe to paste in an issue |
| `git/pre-commit` | The hook: `git config core.hooksPath tools/git` |
