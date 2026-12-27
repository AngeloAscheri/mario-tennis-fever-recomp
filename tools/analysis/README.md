# tools/analysis

| Script | What it does |
| --- | --- |
| `button_icons.py` | Finds the game's button icons in the layouts and writes the table the runtime knows them by (`runtime/ui/glyphs/icon_table.h`: hashes and sizes, no texels); `--check` compares |
| `missing_overrides.py` | The SDK imports of `main` and the engine without a `HOST_OVERRIDE`, by `nn::` namespace (`--ns hid` lists them); `--reach` says from the lifted SDK which of them reach a console service, and by which calls |
| `plt.py` | Names a module's PLT stubs (JUMP_SLOT relocations) and lists the call sites of chosen imports. Prints addresses and names only |
