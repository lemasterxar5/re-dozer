#version 460
//@PPU@
// Voxel view, first pass: the four backgrounds one by one, at one texel per GBA
// pixel and with room around the screen, in a 2 x 2 sheet of 336 x 224 cells.
// colour | opaque << 15 | solid << 16
layout(location = 0) out uint texel;
void main() {
    ivec2 at = ivec2(gl_FragCoord.xy), cell = ivec2(at.x >= 336 ? 1 : 0, at.y >= 224 ? 1 : 0);
    uint bg = uint(cell.y * 2 + cell.x);
    ivec2 px = at - cell * ivec2(336, 224) - ivec2(48, 24);
    Line l = f.lines[clamp(px.y, 0, 159)];
    uint role = bg == 0u ? f.role.x : bg == 1u ? f.role.y : bg == 2u ? f.role.z : f.role.w;
    uint mode = l.ctl.x & 7u, c = None;
    bool shown = role != 0u && (l.ctl.x >> (8u + bg) & 1u) != 0u;
    if (shown) {
        if (mode == 0u || bg < 2u) c = textLayer(l, bg, px, role >= 3u);
        else c = affineLayer(l, bg, px * int(f.opt.x), px);
    }
    uint solid = 0u;
    if (role == 2u && c != None) {
        uint o = bg == 0u ? f.origin.x : bg == 1u ? f.origin.y : bg == 2u ? f.origin.z : f.origin.w;
        uint u = (uint(px.x) + (l.ofs[bg] & 0xFFFFu) - (o & 0xFFFFu)) & 511u, v = (uint(px.y) + (l.ofs[bg] >> 16u) - (o >> 16u)) & 511u;
        if (u < 384u && v < 256u) solid = mem[f.vox.x + (v >> 3u) * 2u + (u >> 8u)] >> ((u >> 3u) & 31u) & 1u;
    }
    texel = c == None ? 0u : c | 1u << 15u | solid << 16u;
}
