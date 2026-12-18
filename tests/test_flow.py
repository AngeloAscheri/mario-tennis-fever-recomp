"""Structured control flow (sm86/translate/frontend/flow.py): a jump out of a loop becomes a `break`, a flagged jump
whose target is not where its blocks fall through to gets a copy of its target's block, and a switch's cases jump to
its end over each other.

Each graph is a list of marker statements (flow_sim's S<k> / R<k>) and the BRA instructions between them; every
structured form is checked against the graph by flow_sim on 64 sets of branch outcomes.
"""

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "sm86/translate"), str(ROOT / "sm86/translate/frontend")]

import flow  # noqa: E402
import flow_sim  # noqa: E402


def graph(n: int, branches: dict[int, tuple[int, bool]], returns: tuple[int, ...] = ()):
    """n instructions; branches[k] = (target, conditional): its condition is named C<k>."""
    stmts = ["" if k in branches else f"R{k};" if k in returns else f"S{k};" for k in range(n)]
    return stmts, {k: (t, f"C{k}" if c else None) for k, (t, c) in branches.items()}


def same(stmts: list[str], branches: dict, lines: list[str]) -> bool:
    return flow_sim.diff(stmts, branches, lines, 64) is None


def test_break_out_of_a_loop() -> None:
    # 1: loop head; 2: @C2 BRA 6 (the instruction after the loop); 5: @C5 BRA 1
    stmts, br = graph(8, {2: (6, True), 5: (1, True)})
    lines = flow.structure(stmts, br)
    assert "        if (C2) break;" in lines
    assert same(stmts, br, lines)


def test_break_inside_an_if() -> None:
    # 2: @C2 BRA 5 opens an if over [3, 5); in it 3: @C3 BRA 8 leaves the loop 1..7
    stmts, br = graph(9, {2: (5, True), 3: (8, True), 7: (1, True)})
    lines = flow.structure(stmts, br)
    assert any(x.strip() == "if (C3) break;" for x in lines)
    assert same(stmts, br, lines)


def test_endless_loop_left_by_its_break() -> None:
    # 5: BRA 1, unconditional: the loop ends only by 3: @C3 BRA 6
    stmts, br = graph(7, {3: (6, True), 5: (1, False)})
    lines = flow.structure(stmts, br)
    assert "    } while ((true) && ++loops < LOOP_CAP);" in lines
    assert same(stmts, br, lines)


def test_break_out_of_two_loops_keeps_the_switch() -> None:
    # inner loop 2..4 inside outer loop 1..6; 3: @C3 BRA 7 leaves both
    stmts, br = graph(8, {3: (7, True), 4: (2, True), 6: (1, True)})
    with pytest.raises(flow.Fail):
        flow.structure(stmts, br)


def test_flagged_jump_to_the_join() -> None:
    # if / else over 0..10, its then-part [1, 6) holds an if over [3, 5) whose 3: @C3 BRA 10 jumps to the join
    stmts, br = graph(11, {0: (7, True), 2: (5, True), 3: (10, True), 6: (10, False)})
    lines = flow.structure(stmts, br)
    assert any("g0 = C3;" in x for x in lines)
    assert same(stmts, br, lines)


def test_flagged_jump_into_a_siblings_else_part() -> None:
    # VS c928a689…'s graph: 32: @C32 BRA 70 jumps from the then-part of the if / else at 26 into its else-part (69's
    # if). A flag at 32 would skip 33..69 and then not run 70 at all: _structure refuses; structure() gives the jump its
    # own copy of 70..71 (_structure_regions), which runs what the graph runs.
    br_ = {26: (51, True), 28: (45, True), 30: (39, True), 32: (70, True), 38: (72, False), 44: (72, False),
           50: (72, False), 52: (63, True), 62: (72, False), 69: (72, True)}  # fmt: skip
    stmts, br = graph(75, br_, returns=(73, 74))
    with pytest.raises(flow.Fail):
        flow._structure(stmts, br)
    lines = flow.structure(stmts, br)
    assert sum(x.strip() == "S70;" for x in lines) == 2
    assert same(stmts, br, lines)


def test_switch_cases_jumping_to_the_end() -> None:
    # an expanded BRX: 1..3 jump to the cases at 5, 7, 9, 4 returns; each case jumps over the next ones to 11
    stmts, br = graph(12, {1: (5, True), 2: (7, True), 3: (9, True), 6: (11, False), 8: (11, False), 10: (11, False)},
                      returns=(4,))  # fmt: skip
    lines = flow.structure(stmts, br)
    assert same(stmts, br, lines)


def test_jump_out_of_a_loop_past_its_exit() -> None:
    # loop 1..4; 2: @C2 BRA 6 leaves it over 5, what runs when the loop ends by its condition
    stmts, br = graph(8, {2: (6, True), 4: (1, True)})
    lines = flow.structure(stmts, br)
    assert "        g0 = C2;" in lines and "        if (g0) break;" in lines
    assert same(stmts, br, lines)


def test_jump_out_of_a_loop_past_its_exit_inside_an_if() -> None:
    # the shape of Tennis's last 2 programs in the switch form (PS e99b4c30…): 1: @C1 BRA 12 skips a loop 3..7 whose
    # 5: @C5 BRA 10 leaves it over its exit code 8, 9: BRA 12; 10..11 then jump over 12, which the skip and 9 share
    stmts, br = graph(14, {1: (12, True), 4: (6, True), 5: (10, True), 7: (3, True), 9: (12, False), 11: (13, False)})
    lines = flow.structure(stmts, br)
    assert not any("switch" in line for line in lines)
    assert same(stmts, br, lines)


def test_jump_out_of_a_loop_over_another_loop_keeps_the_switch() -> None:
    # loop 1..3; 2: @C2 BRA 8 jumps over the loop 5..6, whose passes would clear the flag
    stmts, br = graph(9, {2: (8, True), 3: (1, True), 6: (5, True)})
    with pytest.raises(flow.Fail):
        flow.structure(stmts, br)
