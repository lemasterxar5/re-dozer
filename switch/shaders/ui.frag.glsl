#version 460
// No early return and no discard: uam's code for the console went on past the return.
layout(std430, binding = 0) readonly buffer Memory { uint mem[]; };
layout(std140, binding = 0) uniform Target { vec4 size; } o;
layout(location = 0) in vec2 local;
layout(location = 1) flat in uvec4 look;
layout(location = 2) flat in float wide;
layout(location = 0) out vec4 colour;
vec4 unpack(uint c) { return vec4(uvec4(c, c >> 8u, c >> 16u, c >> 24u) & 0xFFu) / 255.0; }
void main() {
    uint kind = look.w & 0xFFu;
    uvec2 p = uvec2(local);
    p.x = (look.w >> 16u & 1u) != 0u ? uint(wide) - 1u - p.x : p.x;
    p += uvec2(look.z & 0xFFFFu, look.z >> 16u);
    uint at = p.y * 512u + p.x;
    uint v = mem[uint(o.size.w) + (at >> 2u)] >> ((at & 3u) * 8u) & 0xFFu;
    vec4 ink = unpack(look.x);
    vec4 letter = v == 1u ? ink : unpack(look.y);
    vec4 picture = ink * unpack(mem[uint(o.size.z) + (look.w >> 8u & 7u) * 16u + (v & 15u)]);
    vec4 drawn = kind == 1u ? letter : picture;
    drawn.a = v == 0u ? 0.0 : drawn.a;
    colour = kind == 0u ? ink : drawn;
}
