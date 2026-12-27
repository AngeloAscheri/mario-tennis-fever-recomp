"""Generic attributes a program leaves partly unwritten start at (0, 0, 0, 1) (sm86/translate/glsl/head.py)."""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "sm86/translate"), str(ROOT / "sm86/translate/frontend")]

from glsl.head import unwritten_attrs  # noqa: E402


def writes(attr: int, components: str) -> str:
    return " ".join(f"out_attr{attr}[{c}] = 1.0;" for c in components)


def test_only_the_attributes_with_a_component_left_out():
    body = "\n".join([writes(0, "0123"), writes(1, "012"), writes(12, "01")])
    assert unwritten_attrs({0, 1, 12}, body) == [
        "    out_attr1 = vec4(0.0, 0.0, 0.0, 1.0);",
        "    out_attr12 = vec4(0.0, 0.0, 0.0, 1.0);",
    ]


def test_an_attribute_never_written_by_component_gets_the_default():
    assert unwritten_attrs({3}, "") == ["    out_attr3 = vec4(0.0, 0.0, 0.0, 1.0);"]
