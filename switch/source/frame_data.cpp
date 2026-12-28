#include "frame_data.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ppu {
namespace {

uint32_t reg(const DozerLine& l, uint32_t offset) { return l.regs[offset / 2]; }
int32_t sreg(const DozerLine& l, uint32_t offset) { return int16_t(l.regs[offset / 2]); }

// First coordinate inclusive, second exclusive; first > second wraps.
bool inWindow(uint32_t range, uint32_t v) {
    const uint32_t a = range >> 8, b = range & 0xFF;
    return a <= b ? (v >= a && v < b) : (v >= a || v < b);
}

// Backgrounds the mode shows, front to back (priority, then number).
uint32_t layerOrder(const DozerLine& l) {
    static constexpr uint8_t shown[8] = {0xF, 0x7, 0xC, 0x4, 0x4, 0x4, 0, 0};
    const uint32_t dispcnt = reg(l, 0), on = (dispcnt >> 8) & shown[dispcnt & 7];
    uint32_t order = 0, count = 0;
    for (uint32_t priority = 0; priority < 4; ++priority)
        for (uint32_t bg = 0; bg < 4; ++bg)
            if ((on >> bg & 1) && (reg(l, 8 + bg * 2) & 3) == priority) order |= bg << (4 * count++);
    return order | count << 16;
}

// Half away from zero, so that a sprite fixed to the level and the level itself
// round alike.
int32_t ahead(int32_t step, const Options& o) { return int32_t(std::lround(float(step) * o.remaining * float(o.scale))); }

uint32_t half(const uint8_t* p) { return p[0] | p[1] << 8; }

// Whether a text layer goes on past the screen: both the last visible and the
// first hidden tile of this row have something in them.
class Edges {
public:
    explicit Edges(const DozerVideo& v) : v_(v) {}
    uint32_t operator()(const DozerLine& l, uint32_t y, uint32_t bg) {
        const uint32_t cnt = reg(l, 8 + bg * 2), h = reg(l, 0x10 + bg * 4), row = (y + reg(l, 0x12 + bg * 4)) >> 3 & 63;
        Last& last = last_[bg];
        const uint32_t key = cnt | (h & 511) << 16, where = row | uint32_t(l.vram) << 8;
        if (last.key == key && last.where == where) return last.result;
        const bool left = solid(l, cnt, h + 4, row) && solid(l, cnt, h - 4, row);
        const bool right = solid(l, cnt, h + 235, row) && solid(l, cnt, h + 243, row);
        last = {key, where, uint32_t(left) | uint32_t(right) << 1};
        return last.result;
    }

private:
    const uint8_t* at(const DozerLine& l, uint32_t a) const { return v_.vram + v_.vram_map[l.vram * 48u + (a >> 11)] * 2048u + (a & 2047); }
    bool solid(const DozerLine& l, uint32_t cnt, uint32_t x, uint32_t row) const {
        const uint32_t wide = cnt >> 14 & 1, tall = cnt >> 15 & 1, column = x >> 3 & (wide ? 63 : 31);
        row &= tall ? 63 : 31;
        const uint32_t block = (row >> 5) * (wide + 1) + (column >> 5);
        const uint32_t entry = half(at(l, ((cnt >> 8 & 31) + block) * 0x800 % 0x10000 + (row & 31) * 64 + (column & 31) * 2));
        const uint32_t bytes = cnt & 0x80 ? 64 : 32, a = (cnt >> 2 & 3) * 0x4000 + (entry & 0x3FF) * bytes;
        if (a + bytes > 0x10000) return false;
        const uint8_t* p = at(l, a);
        for (uint32_t i = 0; i < bytes; ++i)
            if (p[i]) return true;
        return false;
    }
    struct Last {
        uint32_t key = ~0u, where = ~0u, result = 0;
    } last_[4];
    const DozerVideo& v_;
};

// Returns the number of lines whose side strips have content.
uint32_t buildLines(const DozerVideo& v, const Scene* scene, const Options& o, Uniforms& u) {
    Edges edges(v);
    uint32_t filled = 0;
    for (uint32_t y = 0; y < Height; ++y) {
        const DozerLine& in = v.lines[y];
        Line out{};
        out.dispcnt = reg(in, 0);
        if ((out.dispcnt & 0x2000) && inWindow(reg(in, 0x44), y)) out.dispcnt |= 1u << 16;
        if ((out.dispcnt & 0x4000) && inWindow(reg(in, 0x46), y)) out.dispcnt |= 1u << 17;
        out.blend = reg(in, 0x50) | reg(in, 0x52) << 16;
        out.effect = (reg(in, 0x54) & 31) | (reg(in, 8) & 3) << 8 | (reg(in, 10) & 3) << 10 | (reg(in, 12) & 3) << 12 | (reg(in, 14) & 3) << 14 | reg(in, 0x4C) << 16;
        out.winCtl = reg(in, 0x48) | reg(in, 0x4A) << 16;
        out.winH = reg(in, 0x40) | reg(in, 0x42) << 16;
        out.palette = in.pal | (half(v.pal + in.pal * 0x400u) & 0x7FFF) << 16;
        out.vram = in.vram;
        out.order = layerOrder(in);
        for (uint32_t bg = 0; bg < 4; ++bg) {
            out.cnt[bg] = reg(in, 8 + bg * 2);
            out.ofs[bg] = (reg(in, 0x10 + bg * 4) & 0x1FF) | (reg(in, 0x12 + bg * 4) & 0x1FF) << 16;
            if (scene && o.remaining > 0) {
                const Scene::Move m = scene->background(y, bg);
                out.shift[bg] = (uint32_t(-ahead(m.x, o)) & 0xFFFF) | uint32_t(-ahead(m.y, o)) << 16;
            }
        }
        if (o.side) {
            const uint32_t mode = out.dispcnt & 7, count = out.order >> 16;
            bool content = !count || (out.dispcnt & 0x80);
            for (uint32_t k = 0; k < count; ++k) {
                const uint32_t bg = out.order >> (k * 4) & 3;
                uint32_t e = 0;
                if (scene && scene->level(bg).on) e = 3;
                else if (mode == 0 || (mode == 1 && bg < 2)) e = (reg(in, 8 + bg * 2) & 0x4000) && !(scene && scene->scrolls(bg)) ? 0 : edges(in, y, bg);   // half of a 512 wide map may hold something else
                else if (mode < 3) e = 3;
                out.order |= e << (24 + bg * 2);
                content |= e == 3;
            }
            filled += content;
        }
        for (uint32_t i = 0; i < 2; ++i) {
            const uint32_t r = 0x20 + i * 0x10;
            out.dx[i * 2] = sreg(in, r);
            out.dx[i * 2 + 1] = sreg(in, r + 4);
            int32_t sx = sreg(in, r + 2), sy = sreg(in, r + 6);
            // A reference point rewritten on every line (perspective floors, waves)
            // is one continuous surface: follow it instead of the matrix.
            if (y + 1 < Height && (in.aff_written >> i & 1) && (v.lines[y + 1].aff_written >> i & 1) && y) {
                sx = v.lines[y + 1].aff[i * 2] - in.aff[i * 2];
                sy = v.lines[y + 1].aff[i * 2 + 1] - in.aff[i * 2 + 1];
            }
            out.ref[i * 2] = in.aff[i * 2];
            out.ref[i * 2 + 1] = in.aff[i * 2 + 1];
            out.step[i * 2] = sx;
            out.step[i * 2 + 1] = sy;
        }
        std::memcpy(&u.lines[y], &out, sizeof out);  // the target may be uncached memory
    }
    return filled;
}

constexpr uint8_t Sizes[3][4][2] = {
    {{8, 8}, {16, 16}, {32, 32}, {64, 64}},
    {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
    {{8, 16}, {8, 32}, {16, 32}, {32, 64}},
};

// Sprites of one kind for every band of lines with one OAM version.
enum Kind { Drawn, Window, OfLevel, OfScreen };
uint32_t buildSprites(const DozerVideo& v, const Scene* scene, const Options& o, Kind kind, Sprite* out, uint32_t room, bool& clipped) {
    uint32_t n = 0;
    const bool window = kind == Window;
    for (uint32_t first = 0; first < Height;) {
        uint32_t end = first + 1;
        while (end < Height && v.lines[end].oam == v.lines[first].oam) ++end;
        bool enabled = false;
        for (uint32_t y = first; y < end; ++y)
            enabled |= (v.lines[y].regs[0] & 0x1080) == 0x1000 && (!window || (v.lines[y].regs[0] & 0x8000));
        const uint8_t* oam = v.oam + v.lines[first].oam * 0x400u;
        for (uint32_t i = 0; enabled && i < 128; ++i) {
            const uint32_t a0 = half(oam + i * 8), a1 = half(oam + i * 8 + 2), a2 = half(oam + i * 8 + 4);
            const bool affine = a0 & 0x100;
            const uint32_t shape = a0 >> 14;
            if ((!affine && (a0 & 0x200)) || shape == 3 || ((a0 >> 10 & 3) == 2) != window) continue;
            if (kind >= OfLevel && scene->onScreen(i) != (kind == OfScreen)) continue;
            const uint32_t w = Sizes[shape][a1 >> 14][0], h = Sizes[shape][a1 >> 14][1];
            const uint32_t doubled = affine && (a0 & 0x200) ? 2 : 1, bw = w * doubled, bh = h * doubled;
            int32_t x = a1 & 0x1FF, y = a0 & 0xFF;
            const int32_t side = int32_t(o.side), S = int32_t(o.scale);
            if (x >= 240 + side) x -= 512;
            if (y >= 160) y -= 256;
            int32_t dx = 0, dy = 0;
            if (scene && o.remaining > 0) {
                const Scene::Move m = scene->sprite(i);
                dx = -ahead(m.x, o);
                dy = -ahead(m.y, o);
            }
            const int32_t left = x * S + dx;
            if (left + int32_t(bw) * S <= -side * S || left >= (240 + side) * S) continue;
            // Rows count modulo 256: a tall sprite low on the screen shows its end at the top.
            for (const int32_t row : {y, y - 256}) {
                const int32_t top = row * S + dy;
                if (top >= int32_t(end) * S || top + int32_t(bh) * S <= int32_t(first) * S) continue;
                if (n == room) {
                    clipped = true;
                    return n;
                }
                Sprite s{};
                s.attr01 = a0 | a1 << 16;
                s.attr2 = a2 | i << 16;
                if (affine) {
                    const uint8_t* g = oam + (a1 >> 9 & 31) * 32;
                    s.pab = half(g + 6) | half(g + 14) << 16;
                    s.pcd = half(g + 22) | half(g + 30) << 16;
                }
                s.x = left;
                s.y = top;
                s.size = w | h << 8 | bw << 16 | bh << 24;
                s.band = first | end << 16;
                std::memcpy(out + n++, &s, sizeof s);
            }
        }
        first = end;
    }
    return n;
}

// Wholly off the picture, as the game parks the ones it does not use.
bool hidden(const uint8_t* attr, uint32_t side) {
    const uint32_t a0 = half(attr), a1 = half(attr + 2), most = (a0 & 0x300) == 0x300 ? 128 : 64, x = a1 & 0x1FF, y = a0 & 0xFF;
    return (y >= Height && y + most <= 256) || (x >= Width + side && x + most <= 512 - side);
}

// What each background is in the voxel view. False when no level is on display.
bool arrange(const DozerVideo& v, const Scene& scene, const Options& o, Uniforms& u, uint32_t* words) {
    const DozerLine& l = v.lines[Height / 2];
    const uint32_t order = layerOrder(l), count = order >> 16;
    uint32_t role[4] = {}, blocks = 4, next = 3;
    for (uint32_t k = 0; k < count; ++k) {
        const uint32_t bg = order >> (k * 4) & 3;
        if (blocks < 4) role[bg] = next, next = std::min(next + 1, 5u);
        else if (scene.level(bg).on) role[bg] = 2, blocks = bg;
        else role[bg] = 1;
    }
    if (blocks == 4) return false;
    const Scene::Level& level = scene.level(blocks);
    std::memcpy(words + SolidBase, level.solid, sizeof level.solid);
    // From a little above; to the sides only as far as there is level to show.
    const float eye[4] = {o.eyeX * 0.35f, 0.30f + o.eyeY * 0.25f, 1.0f / 430, 24};
    uint32_t back[4] = {4, 4, 4, 0};
    for (uint32_t bg = 0; bg < 4; ++bg) {
        if (role[bg] >= 3) back[role[bg] - 3] = bg;
        if (role[bg] == 1) back[3] |= 4 | ((reg(l, 0) & 7) && bg > 1 ? 16 : 0);
    }
    for (uint32_t y = 0; y < Height; ++y) {
        const uint32_t blend = reg(v.lines[y], 0x50);
        if ((blend >> 6 & 3) == 1 && (blend >> blocks & 1)) back[3] |= 8;
    }
    const uint32_t front = reg(l, 8 + blocks * 2) & 3;
    const uint8_t* oam = v.oam + l.oam * 0x400u;
    for (uint32_t i = 0; i < 128; ++i)
        if (!scene.onScreen(i) && (half(oam + i * 8 + 4) >> 10 & 3) > front && (half(oam + i * 8) & 0x300) != 0x200 && !hidden(oam + i * 8, o.side)) back[3] |= 2;
    std::memcpy(u.back, back, sizeof back);
    const uint32_t vox[4] = {SolidBase, blocks, uint32_t(reg(l, 8 + blocks * 2) & 3), level.front};
    std::memcpy(u.eye, eye, sizeof eye);
    std::memcpy(u.role, role, sizeof role);
    std::memcpy(u.vox, vox, sizeof vox);
    return true;
}

}  // namespace

bool hasAffine(const DozerVideo& v, uint32_t side) {
    uint32_t seen = ~0u;
    for (uint32_t y = 0; y < Height; ++y) {
        const DozerLine& l = v.lines[y];
        const uint32_t dispcnt = l.regs[0], mode = dispcnt & 7;
        if (dispcnt & 0x80) continue;
        if ((mode == 1 && (dispcnt & 0x400)) || (mode == 2 && (dispcnt & 0xC00))) return true;
        if (!(dispcnt & 0x1000) || l.oam == seen) continue;
        seen = l.oam;
        const uint8_t* oam = v.oam + seen * 0x400u;
        for (uint32_t i = 0; i < 128; ++i) {
            const uint32_t a0 = half(oam + i * 8), a1 = half(oam + i * 8 + 2), top = a0 & 0xFF, x = a1 & 0x1FF;
            if (!(a0 & 0x100) || (x >= 240 + side && x < 512 - 128 - side)) continue;
            const uint8_t* g = oam + (a1 >> 9 & 31) * 32;
            const bool plain = half(g + 6) == 0x100 && half(g + 14) == 0 && half(g + 22) == 0 && half(g + 30) == 0x100;
            if (!plain && !(top >= 160 && top + 128 <= 256)) return true;
        }
    }
    return false;
}

View place(const Placement& p) {
    float zoom = std::min(float(p.displayW) / Width, float(p.displayH) / Height);
    if (p.integer) zoom = float(uint32_t(zoom));
    const float w = float(Width + 2 * p.side) * zoom, h = Height * zoom;
    // The wide picture is a fraction wider than the display: the origin may be off it.
    const float x = std::floor((float(p.displayW) - w) / 2), y = std::floor((float(p.displayH) - h) / 2);
    View v{};
    v.x = uint32_t(std::max(x, 0.0f));
    v.y = uint32_t(std::max(y, 0.0f));
    v.w = uint32_t(std::min(x + std::round(w), float(p.displayW))) - v.x;
    v.h = uint32_t(std::min(y + std::round(h), float(p.displayH))) - v.y;
    v.output = {{x, y, zoom / float(p.scale), 1.0f / float(p.scale)},
                {float((Width + 2 * p.side) * p.scale), float(Height * p.scale), 1.0f / float(p.textureW), 1.0f / float(p.textureH)},
                {p.panel ? 1.0f : 0.0f, p.grid, p.filled ? 0.0f : float(p.side * p.scale), 0}};
    return v;
}

Frame build(const DozerVideo& v, const Scene* scene, const Options& o, Uniforms& u, void* storage) {
    Frame frame;
    uint32_t* words = static_cast<uint32_t*>(storage);
    std::memcpy(words + PaletteBase, v.pal, std::min(v.pal_versions, Height) * 0x400u);
    std::memcpy(words + MapBase, v.vram_map, std::min(v.vram_versions, Height) * 96u);
    uint32_t pages = v.vram_pages;
    if (pages > MaxPages) {
        // Pages past the pool read as page 0 of the picture; never seen in the game.
        pages = MaxPages;
        frame.clipped = true;
        uint16_t* map = reinterpret_cast<uint16_t*>(words + MapBase);
        for (uint32_t i = 0; i < std::min(v.vram_versions, Height) * 48u; ++i)
            if (v.vram_map[i] >= MaxPages) map[i] = uint16_t(i % 48);
    }
    std::memcpy(words + VramBase, v.vram, pages * 2048u);

    Sprite* sprites = reinterpret_cast<Sprite*>(words + SpriteBase);
    if (o.voxel && scene) frame.voxel = arrange(v, *scene, o, u, words);
    frame.sprites = buildSprites(v, scene, o, frame.voxel ? OfLevel : Drawn, sprites, MaxSprites, frame.clipped);
    frame.windowSprites = buildSprites(v, scene, o, Window, sprites + frame.sprites, MaxSprites - frame.sprites, frame.clipped);
    if (frame.voxel) {
        for (uint32_t bg = 0; bg < 4; ++bg) frame.layers |= uint32_t(u.role[bg] != 0) << bg;
        frame.flatLayers = u.back[3] & 4;
    } else if (o.scale > 1) {
        // Text layers only: once per GBA pixel is enough.
        bool plain = true;
        for (uint32_t y = 0; y < Height; ++y) {
            const DozerLine& l = v.lines[y];
            const uint32_t mode = reg(l, 0) & 7, on = reg(l, 0) >> 8 & 15;
            plain &= (mode == 0 || (mode == 1 && !(on & 4)));
            frame.layers |= mode == 0 ? on : on & 3;
        }
        if (!plain) frame.layers = 0;
        uint32_t role[4];
        for (uint32_t bg = 0; bg < 4; ++bg) role[bg] = frame.layers >> bg & 1;
        std::memcpy(u.role, role, sizeof role);
    }
    const float unit[4] = {1.0f / float(o.scale), float(o.side), float(o.scale), float((Width + 2 * o.side) * o.scale)};
    std::memcpy(u.unit, unit, sizeof unit);
    const uint32_t used = frame.sprites + frame.windowSprites;
    if (frame.voxel) {
        // Drawn over each other without a depth test: back to front.
        static Sprite fixed[128 * 2];
        frame.screenSprites = buildSprites(v, scene, o, OfScreen, fixed, 256, frame.clipped);
        std::stable_sort(fixed, fixed + frame.screenSprites, [](const Sprite& a, const Sprite& b) {
            const auto depth = [](const Sprite& s) { return (s.attr2 >> 10 & 3) << 8 | s.attr2 >> 16; };
            return depth(a) > depth(b);
        });
        frame.screenSprites = std::min(frame.screenSprites, MaxSprites - used);
        std::memcpy(sprites + used, fixed, frame.screenSprites * sizeof(Sprite));
    }
    frame.bytes = (VramBase + pages * 512) * 4;

    uint32_t head[16] = {PaletteBase, MapBase, SpriteBase, VramBase, o.scale, o.smooth, frame.windowSprites != 0, o.side, LevelBase, Width + 2 * o.side};
    for (uint32_t bg = 0; scene && bg < 4; ++bg) {
        const Scene::Level& l = scene->level(bg);
        if (!l.on) continue;
        head[10] |= 1u << bg;
        head[12 + bg] = l.originX | uint32_t(l.originY) << 16;
        std::memcpy(words + LevelBase + bg * Scene::Columns * Scene::Rows / 2, l.map, sizeof l.map);
    }
    std::memcpy(&u, head, sizeof head);
    frame.filled = buildLines(v, scene, o, u) >= 120 || !o.side;
    return frame;
}

}  // namespace ppu
