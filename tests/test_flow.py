"""Structured control flow (sm86/translate/frontend/flow.py): a flagged jump whose target is not where its blocks fall
through to keeps the switch.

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


def test_flagged_jump_to_the_join() -> None:
    # if / else over 0..10, its then-part [1, 6) holds an if over [3, 5) whose 3: @C3 BRA 10 jumps to the join
    stmts, br = graph(11, {0: (7, True), 2: (5, True), 3: (10, True), 6: (10, False)})
    lines = flow.structure(stmts, br)
    assert any("g0 = C3;" in x for x in lines)
    assert same(stmts, br, lines)


def test_flagged_jump_into_a_siblings_else_part() -> None:
    # VS c928a689…'s graph: 32: @C32 BRA 70 jumps from the then-part of the if / else at 26 into its else-part (69's
    # if). A flag at 32 would skip 33..69 and then not run 70 at all: _structure refuses, and whatever structure()
    # returns runs what the graph runs.
    br_ = {26: (51, True), 28: (45, True), 30: (39, True), 32: (70, True), 38: (72, False), 44: (72, False),
           50: (72, False), 52: (63, True), 62: (72, False), 69: (72, True)}  # fmt: skip
    stmts, br = graph(75, br_, returns=(73, 74))
    with pytest.raises(flow.Fail):
        flow._structure(stmts, br)
    try:
        lines = flow.structure(stmts, br)
    except flow.Fail:
        return
    assert same(stmts, br, lines)
