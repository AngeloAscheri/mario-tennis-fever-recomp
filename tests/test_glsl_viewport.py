"""Viewports past the device's limits (sm86/translate/glsl/head.py vp_fix, vs_fix, gs_emit; the runtime's side is
runtime/gfx/vk/exec/vk_exec_cb.c vp_legal): the last stage before the rasterizer applies the transform the back end
puts in the support buffer, and the buffer's layout is the one the back end fills.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "sm86/translate"), str(ROOT / "sm86/translate/frontend")]

from glsl.head import GS_VIEWPORTS, VP_FIX_AT, VS_MAIN, VS_SUPPORT, gs_emit, gs_head, gs_main  # noqa: E402


class Builder:
    def __init__(self, gs_writes=()) -> None:
        self.gs_writes, self.sph = set(gs_writes), None


def test_support_layout_matches_the_runtime():
    # std140: Ryujinx's 1408 bytes (point_size at 87 * 16), then vp_fix[16], then vs_fix
    assert VP_FIX_AT * 16 == 1408
    assert "vec4 pad[87]; float point_size; vec4 vp_fix[16]; vec4 vs_fix;" in VS_SUPPORT
    header = (ROOT / "runtime/gfx/vk/exec/vk_draw_internal.h").read_text()
    size = int(re.search(r"#define SUPPORT_BYTES (\d+)u", header).group(1))
    assert size == (VP_FIX_AT + GS_VIEWPORTS + 1) * 16


def test_vertex_program_applies_vs_fix_after_its_body():
    assert VS_MAIN.startswith("void main() {\n    sm_main();")
    assert "support.vs_fix.xy" in VS_MAIN and "support.vs_fix.zw * p.w" in VS_MAIN


def test_passthrough_gs_picking_a_viewport_applies_its_vp_fix():
    b = Builder({"gs_viewport_mask"})
    assert any("vec4 vp_fix[16]" in line for line in gs_head(b))
    main = gs_main(b)
    assert "support.vp_fix[gl_InvocationID & 15]" in main
    assert "gl_ViewportIndex = gl_InvocationID;" in main


def test_passthrough_gs_without_viewport_leaves_the_position():
    b = Builder({"gs_layer"})
    assert not any("vp_fix" in line for line in gs_head(b))
    assert "vp_fix" not in gs_main(b)


def test_full_gs_emits_through_the_viewport_it_chose():
    lines = gs_emit(Builder({"gs_vp_out"}))
    assert "support.vp_fix[gs_vp_out & 15]" in "\n".join(lines)
    assert "    gl_ViewportIndex = gs_vp_out;" in lines  # outputs are undefined after EmitVertex in Vulkan
    assert lines[-2:] == ["    EmitVertex();", "}"]


def test_full_gs_without_viewport_uses_the_first():
    lines = gs_emit(Builder())
    assert "support.vp_fix[0 & 15]" in "\n".join(lines)
    assert not any("gl_ViewportIndex" in line for line in lines)
