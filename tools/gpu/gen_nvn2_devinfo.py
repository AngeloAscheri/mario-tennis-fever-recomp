"""Write runtime/gfx/nvn/procs/nvn2_devinfo.inc: the value of every nvnDeviceGetInteger query as the game's NVN2 driver
answers.

Why: the game checks the API version and sizes its pools, alignments and limits from these. The driver's query is a
jump table over 0xaa indices: constants in place, a few fields of its device object, and the rest from a second
table (a jump table of constants keyed by index - 2). This walks both tables of the dump's sdk (LAYOUTS); a device
field is not known statically and keeps NVN1's value (its row says which field). Values only, no code.

From mkw-recomp (MIT, commit 63c127bc), whose LAYOUTS hold Mario Kart World 1.0.0's and 1.8.0's sdk builds;
mtf-recomp keeps Tennis's only and reads the sdk from build/game.json.

Usage: uv run tools/gpu/gen_nvn2_devinfo.py
"""

import json
import re
import sys
from pathlib import Path

from capstone import CS_ARCH_ARM64, CS_MODE_ARM, Cs

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "recomp"))

from nso import Nso

OUT = ROOT / "runtime/gfx/nvn/procs/nvn2_devinfo.inc"
# sdk build id -> the two jump tables: (cases, byte table, count, ret, default) of the query, then of the second
# table, the output file and the versions it serves.
LAYOUTS = {
    # Mario Tennis Fever, the sdk of the base game and update 327680 (18/12/2026, by disassembly):
    # nvnDeviceGetInteger sdk+0x5d51c0 calls the query sdk+0x5d98e0 (cmp w20, #0xa9; adrp/add of the byte table,
    # adr of the cases, mov w0, #0xe7; every case joins at sdk+0x5d9a50), which first calls the second table
    # sdk+0x5c09a0 (sub w9, w8, #2; cmp w9, #0xae: 0xaf entries; mov w8, #0xe; its default stores at sdk+0x5c0b00).
    "32a9ac1480a6f0e9e2e8a813ae9cd73181897bb0": (
        (0x5D9930, 0xB9A4FC, 0xAA, 0x5D9A50, 0xE7),
        (0x5C09D0, 0xB9A270, 0xAF, 0x5C0B00, 0xE),
        "nvn2_devinfo.inc",
        "Mario Tennis Fever (base and 327680)",
    ),
}
QUERY_CASES = QUERY_TABLE = QUERY_COUNT = QUERY_RET = QUERY_DEFAULT = 0
TABLE_CASES = TABLE_BYTES = TABLE_COUNT = TABLE_STORE = TABLE_DEFAULT = 0
NVN1 = re.compile(r"\[0x([0-9A-F]+)\] = (-?\d+)")


def first(cs: Cs, img: bytes, at: int, n: int = 2) -> list:
    return list(cs.disasm(img[at : at + 4 * n], at))


def const_of(ins) -> int | None:
    """Value of a `mov w0/w8, #imm` (or wzr), else None."""
    if ins.mnemonic != "mov":
        return None
    src = ins.op_str.split(", ", 1)[1]
    return 0 if src == "wzr" else int(src.lstrip("#"), 0) if src.startswith("#") else None


def table_value(cs: Cs, img: bytes, idx: int) -> int | None:
    """The second table's answer for query idx (it is keyed by idx - 2)."""
    k = idx - 2
    if not 0 <= k <= TABLE_COUNT - 1:
        return None
    t = TABLE_CASES + img[TABLE_BYTES + k] * 4
    if t == TABLE_STORE:
        return TABLE_DEFAULT
    a, b = first(cs, img, t)
    v = const_of(a)
    if v is not None and b.mnemonic == "movk":  # mov w8, #lo; movk w8, #hi, lsl #16
        hi = int(b.op_str.split("#")[1].split(",")[0], 0)
        v |= hi << 16
    return v


def main() -> None:
    global QUERY_CASES, QUERY_TABLE, QUERY_COUNT, QUERY_RET, QUERY_DEFAULT
    global TABLE_CASES, TABLE_BYTES, TABLE_COUNT, TABLE_STORE, TABLE_DEFAULT
    game = json.loads((ROOT / "build/game.json").read_text())   # tools/setup.py
    sdk = Nso(str(Path(game["modules"]) / "sdk"))
    if sdk.build_id not in LAYOUTS:
        raise SystemExit(f"sdk build {sdk.build_id}: its query tables are not in LAYOUTS")
    query, table, name, version = LAYOUTS[sdk.build_id]
    QUERY_CASES, QUERY_TABLE, QUERY_COUNT, QUERY_RET, QUERY_DEFAULT = query
    TABLE_CASES, TABLE_BYTES, TABLE_COUNT, TABLE_STORE, TABLE_DEFAULT = table
    out = OUT.with_name(name)
    img = bytes(sdk.image)
    cs = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
    src = (Path(__file__).with_name("nvn1_devinfo.txt")).read_text()
    nvn1 = {int(a, 16): int(b) for a, b in NVN1.findall(src)}
    rows, fields = [], 0
    for idx in range(QUERY_COUNT):
        t = QUERY_CASES + img[QUERY_TABLE + idx] * 4
        ins = first(cs, img, t, 1)[0]
        note = ""
        if t == QUERY_RET:
            v = QUERY_DEFAULT
        elif (v := const_of(ins)) is not None and ins.op_str.startswith("w0"):
            pass
        elif ins.mnemonic == "ldur":  # the second table's result
            v = table_value(cs, img, idx)
        else:
            v, note = nvn1.get(idx, 0), f"device field ({ins.mnemonic} {ins.op_str}): NVN1 value"
            fields += 1
        if v is None:
            v, note = nvn1.get(idx, 0), "not decoded: NVN1 value"
        rows.append(f"    [{idx:#04x}] = {v},{'   // ' + note if note else ''}")
    head = f"// NVN2 nvnDeviceGetInteger answers of {version}'s driver (tools/gpu/gen_nvn2_devinfo.py; do not edit).\n"
    out.write_text(head + "\n".join(rows) + "\n")
    print(f"{out.relative_to(ROOT)}: {QUERY_COUNT} queries, {fields} device fields kept from NVN1")


if __name__ == "__main__":
    main()
