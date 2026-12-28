#version 460
// Overlay quads, in big pixels of a 320x180 grid.
layout(std430, binding = 0) readonly buffer Memory { uint mem[]; };
layout(std140, binding = 0) uniform Target { vec4 size; } o;   // grid (xy), palette and atlas word offsets (zw)
layout(location = 0) out vec2 local;          // big pixels from the corner
layout(location = 1) flat out uvec4 look;     // colour, shadow, atlas place, kind
layout(location = 2) flat out float wide;
void main() {
    uint at = uint(gl_InstanceID) * 8u;
    ivec2 xy = ivec2(mem[at], mem[at + 1u]), low = (xy << 16) >> 16, high = xy >> 16;
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1), size = vec2(low.y, high.y);
    local = corner * size;
    look = uvec4(mem[at + 2u], mem[at + 3u], mem[at + 4u], mem[at + 5u]);
    wide = size.x;
    vec2 p = vec2(low.x, high.x) + local;
    gl_Position = vec4(p.x / o.size.x * 2.0 - 1.0, 1.0 - p.y / o.size.y * 2.0, 0.5, 1.0);
}
