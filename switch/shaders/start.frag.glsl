#version 460
//@PPU@
// Voxel view, at one texel per GBA pixel: how deep all the rays of this pixel go
// before any of them may meet a block, in quarters; 127: none ever does,
// 126: all of them at once, on the front of a block. Bit 7: a flat layer covers it.
layout(binding = 0) uniform usampler2D blockSheet;
layout(binding = 1) uniform usampler2D layerSheet;
layout(location = 0) out uint texel;
void main() {
    ivec2 px = ivec2(gl_FragCoord.xy) - ivec2(int(f.opt.w), 0);
    vec2 p = vec2(px) + 0.5, slope = f.eye.xy + (p - vec2(120.0, 80.0)) * f.eye.z;
    uint blocks = f.vox.y, s = blocks == 0u ? f.lines[px.y].shift.x : blocks == 1u ? f.lines[px.y].shift.y : blocks == 2u ? f.lines[px.y].shift.z : f.lines[px.y].shift.w;
    vec2 o = p + vec2(float(s16(s)), float(int(s) >> 16)) * f.unit.x;
    vec2 pace = 1.0 / max(abs(slope), vec2(1e-4));
    float z = 0.0;
    for (int k = 0; k < 8; ++k) {
        vec2 at = o + slope * z, cell = floor(at);
        float free = float(texelFetch(blockSheet, clamp(ivec2(cell), ivec2(-48, -24), ivec2(287, 199)) + ivec2(48, 24), 0).r >> 18u & 15u);
        // To the edge of the empty square, less what the outer rays are off.
        vec2 inside = mix(at - cell, cell + 1.0 - at, greaterThan(slope, vec2(0.0))) + free - 0.65;
        float more = min(inside.x * pace.x, inside.y * pace.y);
        if (free < 1.0 || more < 0.25) break;
        z += more;
        if (z >= f.eye.w) break;
    }
    uint all_ = 0x18000u;
    ivec2 corner = ivec2(floor(o - 0.49));
    for (int k = 0; k < 4; ++k) all_ &= texelFetch(blockSheet, clamp(corner + ivec2(k & 1, k >> 1), ivec2(-48, -24), ivec2(287, 199)) + ivec2(48, 24), 0).r;
    texel = all_ == 0x18000u ? 126u : z >= f.eye.w ? 127u : uint(z * 4.0);
    if ((f.back.w & 4u) != 0u)
        for (uint bg = 0u; bg < 4u; ++bg) {
            uint role = bg == 0u ? f.role.x : bg == 1u ? f.role.y : bg == 2u ? f.role.z : f.role.w;
            if (role != 1u) continue;
            // A turned one is drawn finer than this: its neighbours count too.
            int out_ = (f.back.w & 16u) != 0u ? 1 : 0;
            for (int k = 0; k < 9; ++k)
                if ((texelFetch(layerSheet, px + (ivec2(k % 3, k / 3) - 1) * out_ + ivec2(48, 24) + ivec2(int(bg & 1u) * 336, int(bg >> 1u) * 224), 0).r & 0x8000u) != 0u) { texel |= 128u; break; }
        }
}
