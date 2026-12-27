"""Find the game's button icons and write the table the runtime knows them by (runtime/ui/glyphs/icon_table.h).

Why: the menus and the match draw most buttons as pictures: textures named after the button (`icon_a`, `nx_a`,
`red_icon_zl`, `lstick_up`) in the layouts' packages, `layout/sys_padicon.narc` above all. The runtime redraws each one
for the controller or keyboard in use as it is uploaded (runtime/ui/glyphs/glyphs.c), and an upload has no name, only
texels. So this reads every layout of the dump, takes the textures whose name says a button, and writes for each: the
FNV-1a hash of its first level (linear rows, as the upload has them), its size and format, what it shows and where its
drawing lies. No texels are written. The two known versions have the same icons: one table serves both.

`nx_*` are the four face buttons as a diamond with the meant one filled (nx_a the right one, nx_b the bottom one, nx_x
the top one, nx_y the left one): the game names buttons by their place. docs/research.md, "The button icons".

Usage: uv run --with pillow tools/analysis/button_icons.py [--romfs DIR --modules DIR] [--check]
Defaults come from build/game.json (tools/setup.py). --check compares with the table instead of writing it.
"""

import argparse
import re
import struct
import sys
from io import BytesIO
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import cra  # noqa: E402

TABLE = ROOT / "runtime/ui/glyphs/icon_table.h"
# BNTX format (high byte) -> (block side, bytes per block, DXGI format, the table's name)
FORMATS = {0x1D: (4, 8, 80, "IF_BC4"), 0x1E: (4, 16, 83, "IF_BC5"), 0x1C: (4, 16, 77, "IF_BC3"),
           0x20: (4, 16, 98, "IF_BC7"), 0x0B: (1, 4, 0, "IF_RGBA8")}  # fmt: skip
ACTIONS = {"a": "B_A", "b": "B_B", "x": "B_X", "y": "B_Y", "l": "B_L", "r": "B_R", "zl": "B_ZL", "zr": "B_ZR",
           "plus": "B_PLUS", "minus": "B_MINUS"}  # fmt: skip
FACES = {"a": "FACE_A", "b": "FACE_B", "x": "FACE_X", "y": "FACE_Y", "x_white": "FACE_X", "xb": "FACE_X | FACE_B",
         "ya": "FACE_Y | FACE_A"}  # fmt: skip
DIRS = {"up": "GLYPH_UP", "down": "GLYPH_DOWN", "left": "GLYPH_LEFT", "right": "GLYPH_RIGHT",
        "lr": "GLYPH_LEFT | GLYPH_RIGHT", "ud": "GLYPH_UP | GLYPH_DOWN",
        "all": "GLYPH_UP | GLYPH_DOWN | GLYPH_LEFT | GLYPH_RIGHT"}  # fmt: skip


def meaning(name: str) -> tuple[str, str] | None:
    """(kind, argument) of a texture by its name, None when it is no button a controller or keyboard has another of."""
    n = name.split("^")[0].removeprefix("red_")
    if n in ("ima_con",):
        return "I_PICTURE", "0"
    if n in ("icon_lr", "icon_pm"):
        return ("I_PAIR_LR" if n == "icon_lr" else "I_PAIR_PM"), "0"
    if m := re.fullmatch(r"icon_(a|b|x|y|l|r|zl|zr|plus|minus)(_w)?", n):
        return "I_BUTTON", ACTIONS[m[1]]
    if m := re.fullmatch(r"nx_circle_(plus|minus)", n):
        return "I_BUTTON", ACTIONS[m[1]]
    if m := re.fullmatch(r"nx_(plus|minus)", n):
        return "I_BARE", ACTIONS[m[1]]
    if n.startswith("nx_") and n[3:] in FACES:
        return "I_FACE", FACES[n[3:]]
    if m := re.fullmatch(r"icon_(l|r)_pad_push", n):
        return "I_BUTTON", f"B_STICK_{m[1].upper()}"
    if m := re.fullmatch(r"icon_(nl|l|r)_pad(_w)?", n):
        return ("I_STICK_R" if m[1] == "r" else "I_STICK_L"), DIRS["all"]
    if m := re.fullmatch(r"(l|r)?stick_(\w+)", n):
        return ("I_STICK_R" if m[1] == "r" else "I_STICK_L"), DIRS[m[2]]
    return None


def style(name: str, fmt: str) -> str:
    """How the texture is painted: coverage only (BC4) filled or outlined, red, white with a shadow, or the BC5 tabs'."""
    if fmt == "IF_BC4":
        return "IS_RING" if re.search(r"_w\^", name) else "IS_FILL"
    if fmt == "IF_BC5":
        return "IS_TAB"
    return "IS_RED" if name.startswith("red_") else "IS_WHITE"


def sarc_files(d: bytes):
    count, data = struct.unpack_from("<H", d, 0x1A)[0], struct.unpack_from("<I", d, 0xC)[0]
    names = 0x20 + 16 * count + 8
    for i in range(count):
        _, attr, begin, end = struct.unpack_from("<IIII", d, 0x20 + 16 * i)
        at = names + (attr & 0xFFFFFF) * 4
        yield d[at : d.index(0, at)].decode(), d[data + begin : data + end]


def textures(d: bytes):
    """(name, format, width, height, first level's linear rows) of a BNTX's 2D textures in the formats above."""
    count, table = struct.unpack_from("<I", d, 0x24)[0], struct.unpack_from("<Q", d, 0x28)[0]
    for i in range(count):
        t = struct.unpack_from("<Q", d, table + 8 * i)[0]
        tile, fmt, w, h = (struct.unpack_from(f, d, t + o)[0] for f, o in (("<H", 0x12), ("<I", 0x1C), ("<i", 0x24), ("<i", 0x28)))
        block_h = 1 << (struct.unpack_from("<i", d, t + 0x34)[0] & 7)
        name_at, ptrs = struct.unpack_from("<Q", d, t + 0x60)[0], struct.unpack_from("<Q", d, t + 0x70)[0]
        name = d[name_at + 2 : name_at + 2 + struct.unpack_from("<H", d, name_at)[0]].decode()
        if fmt >> 8 not in FORMATS or tile == 1:
            continue
        side, size, _, _ = FORMATS[fmt >> 8]
        row, rows = (w + side - 1) // side * size, (h + side - 1) // side
        x, y = np.meshgrid(np.arange(row), np.arange(rows))
        # block linear, with Switch 2's order inside a GOB (runtime/gfx/nvn/tex/tex_deswizzle.c)
        at = (y // (8 * block_h)) * ((row + 63) // 64) * 512 * block_h + (x // 64) * 512 * block_h
        at += (y % (8 * block_h)) // 8 * 512
        at += x % 64 // 32 * 256 + y % 8 // 4 * 128 + x % 32 // 16 * 64 + y % 4 // 2 * 32 + y % 2 * 16 + x % 16
        begin = struct.unpack_from("<Q", d, ptrs)[0]
        yield name, fmt >> 8, w, h, np.frombuffer(d, np.uint8)[begin + at]


def fnv1a(data: bytes) -> int:
    h = 0xCBF29CE484222325
    for b in data:
        h = (h ^ b) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return h


def box(fmt: int, w: int, h: int, rows: np.ndarray) -> tuple[int, int, int, int]:
    """Where the drawing lies: x0, y0, x1, y1 of the texels more than half covered."""
    side, _, dxgi, _ = FORMATS[fmt]
    if side == 1:
        a = rows.reshape(h, w, 4)[..., 3]
    else:
        head = struct.pack("<4sIIIIIII44x", b"DDS ", 124, 0x1007, (h + 3) & ~3, (w + 3) & ~3, 0, 0, 1)
        head += struct.pack("<II4sIIIII", 32, 4, b"DX10", 0, 0, 0, 0, 0) + struct.pack("<IIIII", 0x1000, 0, 0, 0, 0)
        px = np.array(Image.open(BytesIO(head + struct.pack("<IIIII", dxgi, 3, 0, 1, 0) + rows.tobytes())).convert("RGBA"))
        a = px[:h, :w, {0x1D: 0, 0x1E: 1}.get(fmt, 3)]
    ys, xs = np.where(a > 128)
    return int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1


def table(arc: cra.Archive) -> str:
    rows = {}
    for entry in arc.entries:
        if not (entry.name.startswith("layout/") and entry.name.endswith(".narc")):
            continue
        for _, member in cra.narc_members(arc.read(entry)):
            if member[:4] != b"SARC":
                continue
            for name, data in sarc_files(member):
                if not name.endswith(".bntx"):
                    continue
                for tex, fmt, w, h, linear in textures(data):
                    if what := meaning(tex):
                        fname = FORMATS[fmt][3]
                        x0, y0, x1, y1 = box(fmt, w, h, linear)
                        rows[fnv1a(linear.tobytes())] = (
                            tex.split("^")[0], fname, w, h, *what, style(tex, fname), x0, y0, x1, y1)  # fmt: skip
    out = ["// The game's button icons, by the hash of their first level: written by tools/analysis/button_icons.py, which says",
           "// what each field is. Do not edit.", "static const Icon k_icons[] = {"]  # fmt: skip
    for h, (n, f, w, hh, k, a, s, *b) in sorted(rows.items(), key=lambda r: (r[1], r[0])):
        out.append(f"    {{{h:#018x}ull, {f}, {w}, {hh}, {k}, {a}, {s}, {{{', '.join(map(str, b))}}}}},   // {n}")
    return "\n".join([*out, "};", ""])


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--romfs", type=Path)
    ap.add_argument("--modules", type=Path)
    ap.add_argument("--check", action="store_true", help="compare with the table, write nothing")
    args = ap.parse_args()
    text = table(cra.open_dump(args.romfs, args.modules))
    n = text.count("ull, IF_")
    if args.check:
        same = TABLE.read_text() == text
        print(f"{n} icons: {'the table is up to date' if same else 'the table differs'}")
        return not same
    TABLE.write_text(text)
    print(f"{n} icons in {TABLE.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
