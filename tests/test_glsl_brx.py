"""BRX jump tables (sm86/translate/glsl/core.py): each BRX/BRXU has its own table in c[1], and the structured form
turns it into a jump per entry.

Stub instructions stand for decoded ones: only the fields brx_tables reads (the jump's register and offset, the
writer's destination and its constant bank address).
"""

import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "sm86/translate"), str(ROOT / "sm86/translate/frontend")]

from glsl.core import brx_tables, brx_targets, expand_brx  # noqa: E402


class Val:
    def __init__(self, value: int, slots: list[int] | None = None) -> None:
        self.value, self.slot_values = value, [(None, s) for s in slots or []]


class Stub:
    def __init__(self, pc: int, op: str, signed: dict | None = None, **f) -> None:
        self.pc, self.op, self.signed = pc, op, signed or {}
        self.f = {k: v if isinstance(v, Val) else Val(v) for k, v in f.items()}

    def v(self, name: str, default: int | None = None) -> int:
        return self.f[name].value if name in self.f else default

    def sv(self, name: str) -> int:
        return self.signed[name]


def program() -> tuple[list[Stub], bytes]:
    """Two switches: LDC R0, c[1][R1 + 0x10]; BRX R0 at 0x20, and ULDC UR4, c[1][UR5 + 0x1c]; BRXU UR4 at 0x50. Both
    offsets cancel pc + 16. Tables: 0x60, 0x70, 0x80 at 0x10; 0x90, 0xa0 at 0x1c; then a word that is no pc."""
    cba = "ConstBankAddress0(Sa_bank,Ra_offset)"
    insns = [
        Stub(0x10, "LDC", Rd=0, **{cba: Val(0, [1, 0x10])}),
        Stub(0x20, "BRX", {"Ra_offset": -12}, Ra=0, Pg=7),
        Stub(0x30, "MOV", Rd=2),
        Stub(0x40, "ULDC", URd=4, **{cba: Val(0, [1, 0x1C])}),
        Stub(0x50, "BRXU", {"UR_offset": -24}, URa=4),
    ] + [Stub(pc, "MOV", Rd=3) for pc in range(0x60, 0xB0, 0x10)]
    c1 = bytes(0x10) + struct.pack("<5I", 0x60, 0x70, 0x80, 0x90, 0xA0) + struct.pack("<I", 0x12345)
    return insns, c1


def test_each_jump_has_its_own_table() -> None:
    insns, c1 = program()
    assert brx_tables(insns, c1) == {1: [0x60, 0x70, 0x80], 4: [0x90, 0xA0]}
    assert brx_targets(insns, c1) == {0x60, 0x70, 0x80, 0x90, 0xA0}


def test_unknown_table_makes_every_instruction_a_target() -> None:
    insns, c1 = program()
    insns[0] = Stub(0x10, "MOV", Rd=0)  # R0 no longer from c[1]
    assert brx_tables(insns, c1)[1] is None
    assert brx_targets(insns, c1) == {i.pc for i in insns}


def test_expand_brx() -> None:
    # 0: S; 1: BRX to 3 or 4; 2: dead; 3: BRA 5; 4: S; then a guarded BRX at 5 to 0
    stmts = ["S0;", "", "S2;", "", "S4;", "", "S6;"]
    branches = {3: (5, None)}
    slots = {1: ("r0 + 0u", None, [0x30, 0x40]), 5: ("ur4 + 0u", "p1", [0x00])}
    index = {0x00: 0, 0x30: 3, 0x40: 4}
    s2, b2 = expand_brx(stmts, branches, slots, index)
    # 0: S0; 1, 2: the two jumps; 3: the default return; 4: S2; 5: BRA; 6: S4; 7: the guarded jump; 8: S6
    assert s2 == ["S0;", "", "", "return;", "S2;", "", "S4;", "", "S6;"]
    assert b2 == {
        1: (5, "(r0 + 0u) == 48u"),
        2: (6, "(r0 + 0u) == 64u"),
        5: (7, None),
        7: (0, "(p1) && (ur4 + 0u) == 0u"),
    }
