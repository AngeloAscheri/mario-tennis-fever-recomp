// A colour texture's first channel written as depth into its D32_SFLOAT twin (gfx/vk/tex/vk_tex_twin.c), one level and
// layer per pass, behind hdr/hdr_fullscreen.vert's full-screen triangle. Maxwell's depth compare reads the first
// channel of any float or normalized format; Vulkan compares only on depth formats, so a texture the GPU writes and a
// shader samples with a compare is read through this copy. Out of [0, 1] and NaN clamp as the CPU-filled twins do.
#version 460
#extension GL_EXT_samplerless_texture_functions : require

layout(set = 0, binding = 0) uniform texture2DArray src;
layout(push_constant) uniform Pass {
    int layer;
    int level;
} pc;

void main() {
    float d = texelFetch(src, ivec3(ivec2(gl_FragCoord.xy), pc.layer), pc.level).r;
    gl_FragDepth = isnan(d) ? 0.0 : clamp(d, 0.0, 1.0);
}
