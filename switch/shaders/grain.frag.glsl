#version 460
//@PPU@
// Voxel view: the block layer again, with bit 17 on what is thick enough to
// stand off the wall; thin drawings (chalk, webs, waves) stay on it.
layout(binding = 0) uniform usampler2D layerSheet;
layout(location = 0) out uint texel;
uint at(ivec2 p) {
    p = clamp(p, ivec2(0), ivec2(335, 223));
    return texelFetch(layerSheet, p + ivec2(int(f.vox.y & 1u) * 336, int(f.vox.y >> 1u) * 224), 0).r;
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    uint t = at(p), thick = 0u;
    if ((t & 0x18000u) == 0x8000u && f.vox.w != 0u) {
        // Inside some full 5 x 5 square.
        for (int k = 0; k < 9 && thick == 0u; ++k) {
            ivec2 c = p + ivec2(k % 3 - 1, k / 3 - 1) * 2;
            uint all_ = 0x8000u;
            for (int j = 0; j < 9; ++j) all_ &= at(c + ivec2(j % 3 - 1, j / 3 - 1)) & at(c + ivec2(j % 3 - 1, j / 3 - 1) * 2);
            thick = all_ >> 15u;
        }
    }
    texel = t | thick << 17u;
}
