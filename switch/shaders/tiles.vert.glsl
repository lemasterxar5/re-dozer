#version 460
//@PPU@
// A square for each 8 x 8 GBA pixels that wants the shader being drawn with.
#ifdef ON_PC
layout(binding = 7) uniform usampler2D kinds;
#else
layout(binding = 0) uniform usampler2D kinds;
#endif
#ifndef KIND
#define KIND 0u
#endif
void main() {
    ivec2 tile = ivec2(gl_InstanceID % 36, gl_InstanceID / 36);
    vec2 p = vec2((tile + ivec2(gl_VertexID & 1, gl_VertexID >> 1)) * 8);
    if (texelFetch(kinds, tile, 0).r != KIND) p = vec2(0.0);
    gl_Position = vec4(p.x / (0.5 * float(f.wide.y)) - 1.0, 1.0 - p.y / 80.0, 0.5, 1.0);
}
