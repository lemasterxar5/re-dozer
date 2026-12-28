#version 460
//@PPU@
// One instance per sprite and band; the quad is cut to the band's lines.
layout(location = 0) flat out uvec4 attr;   // attr0|attr1, attr2|index, PA|PB, PC|PD
layout(location = 1) flat out ivec4 box;    // x, y in internal pixels, texture w|h, box w|h
void main() {
    uint at = f.base.z + uint(gl_InstanceID) * 8u;
    attr = uvec4(mem[at], mem[at + 1u], mem[at + 2u], mem[at + 3u]);
    uint size = mem[at + 6u], band = mem[at + 7u];
    box = ivec4(int(mem[at + 4u]), int(mem[at + 5u]), int(size & 0xFFFFu), int(size >> 16u));
    int S = int(f.opt.x);
    vec2 lo = vec2(box.x, max(box.y, int(band & 0xFFFFu) * S));
    vec2 hi = vec2(box.x + (box.w & 0xFF) * S, min(box.y + (box.w >> 8) * S, int(band >> 16u) * S));
    vec2 p = mix(lo, hi, vec2(gl_VertexID & 1, gl_VertexID >> 1));
    // Front to back: priority, then OAM index. The depth test keeps the first.
    float depth = (float((attr.y >> 10u) & 3u) * 128.0 + float(attr.y >> 16u) + 0.5) / 512.0;
    p.x += float(int(f.opt.w) * S);
    gl_Position = vec4(p.x / (0.5 * float(int(f.wide.y) * S)) - 1.0, 1.0 - p.y / (80.0 * float(S)), depth, 1.0);
}
