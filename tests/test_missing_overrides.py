"""tools/analysis/missing_overrides.py: the replacements it sees, and --reach on a synthetic lifted module."""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "recomp"), str(ROOT / "tools/analysis")]

import missing_overrides as mo  # noqa: E402


def test_split_names_are_joined():
    text = 'HOST_OVERRIDE("_ZN2nn3hid25GetVibration" "DeviceHandlesE",\n              ov_vib_handles);'
    found = ["".join(mo.PIECE.findall(m)) for m in mo.OVERRIDE.findall(text)]
    assert found == ["_ZN2nn3hid25GetVibrationDeviceHandlesE"]


def lifted(tmp_path: Path, functions: dict[int, str]) -> dict:
    body = "\n".join(f"void f_{a:x}(Cpu *c) {{\n    FN_ENTER(0x{a:x}ull);\n{b}\n}}" for a, b in functions.items())
    (tmp_path / "sdk_0000.c").write_text(body + "\n")
    return mo.call_graph(tmp_path)


def call(callee: int, ret: int) -> str:
    return f"    x30 = 0x{ret:x}ull; c->x[30] = x30; f_{callee:x}(c); x0 = c->x[0];"


def test_service_path(tmp_path):
    g = lifted(
        tmp_path,
        {
            0x100: call(0x200, 0x104) + "\n    return;",
            0x200: "    rt_svc(c, 0x21, 0x200ull);\n    return;",
        },
    )
    path, _, svc = mo.reach(g, 0x100, set(), set())
    assert path == [0x100, 0x200] and svc == 0x21


def test_replaced_function_stops_the_walk(tmp_path):
    g = lifted(
        tmp_path,
        {
            0x100: call(0x200, 0x104) + "\n    return;",
            0x200: "    rt_svc(c, 0x21, 0x200ull);\n    return;",
        },
    )
    assert mo.reach(g, 0x100, {0x200}, set())[0] is None


def test_other_svcs_are_library(tmp_path):
    g = lifted(tmp_path, {0x100: "    rt_svc(c, 0x18, 0x100ull);\n    return;"})  # WaitSynchronization
    assert mo.reach(g, 0x100, set(), set()) == (None, [], 0)


def test_code_after_an_abort_is_not_a_call(tmp_path):
    # the public wrapper calls the replaced detail function, aborts on failure, and the lifter goes on into the next
    # function (a tail call to the abort's return address), which reaches a service
    g = lifted(
        tmp_path,
        {
            0x100: call(0x300, 0x104) + "\n" + call(0x400, 0x110) + "\n    __attribute__((musttail)) return f_110(c);",
            0x110: "    rt_svc(c, 0x21, 0x110ull);\n    return;",
            0x300: "    return;",
            0x400: "    c->pc = x8; rt_dispatch(c);\n    return;",
        },
    )
    assert mo.reach(g, 0x100, {0x300}, set())[0] == [0x100, 0x110]
    path, indirect, _ = mo.reach(g, 0x100, {0x300}, {0x400})
    assert path is None and indirect == []


def test_indirect_calls_are_named(tmp_path):
    g = lifted(
        tmp_path,
        {
            0x100: call(0x200, 0x104) + "\n    return;",
            0x200: "    c->pc = x8; rt_dispatch(c);\n    return;",
        },
    )
    assert mo.reach(g, 0x100, set(), set()) == (None, [0x200], 0)
