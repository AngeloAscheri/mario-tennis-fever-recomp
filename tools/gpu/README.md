# tools/gpu

The NVN2 driver in the game's `sdk` module, read for the runtime. From mkw-recomp (MIT, commit 63c127bc), with Tennis's
sdk build in place of Mario Kart World's; both read the dump through `build/game.json`.

| File | What it is | Usage |
|---|---|---|
| `nvn2_procs.py` | Address of the 726 NVN2 functions inside `sdk`, read from the driver's own table (names at `sdk+0xb9a5aa`, sorted offsets at `sdk+0xb9f90c`, pointers at `sdk+0xe056e0`); `locate()` finds the table in another build. The runtime keeps the same row (`runtime/core/boot/version.c`, `sdk_*`) | `uv run tools/gpu/nvn2_procs.py [--locate]` |
| `gen_nvn2_devinfo.py` | Writes `runtime/gfx/nvn/procs/nvn2_devinfo.inc`: the 170 answers of the NVN2 driver's `nvnDeviceGetInteger` (API 231.30 in Tennis's sdk); the device object's fields keep the NVN1 value (`nvn1_devinfo.txt`) | `uv run tools/gpu/gen_nvn2_devinfo.py` |
| `nvn1_devinfo.txt` | The NVN1 (Tegra X1) table of totk-pc-recomp's front end, as a reference for the previous one | — |
