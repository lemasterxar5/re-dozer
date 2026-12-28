#include "scene.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstring>

// Addresses of Drill Dozer (USA).
namespace {
constexpr uint32_t Slots = 0x021848, SlotBytes = 48;    // 128 sprite objects
constexpr uint32_t StagedOam = 0x020DA4;                // OAM of the next frame
constexpr uint32_t Blocks = 0x030B30;                   // what each 16x16 cell of the level is, 16 bits
constexpr uint32_t Layers = 0x0259D8, LayerBytes = 68;  // 4 scrolling level layers

uint32_t half(const uint8_t* p) { return p[0] | p[1] << 8; }
uint32_t word(const uint8_t* p) { return half(p) | half(p + 2) << 16; }
int32_t wrap9(int32_t v) { return ((v + 256) & 511) - 256; }

// Game memory by GBA address; null when the range is not work RAM or cartridge.
struct Memory {
    const uint8_t *ewram, *iwram, *rom;
    size_t romSize;
    const uint8_t* at(uint32_t a, size_t n) const {
        const uint32_t o = a & 0xFFFFFF;
        switch (a >> 24) {
        case 2: return o + n <= 0x40000 ? ewram + o : nullptr;
        case 3: return o + n <= 0x8000 ? iwram + o : nullptr;
        case 8: return o + n <= romSize ? rom + o : nullptr;
        }
        return nullptr;
    }
};
}  // namespace

void Scene::readSprites(const uint8_t* ewram) {
    Build b;
    b.count = 0;
    for (uint32_t i = 0; i < 128; ++i) {
        for (uint32_t k = 0; k < 3; ++k) b.attr[i][k] = uint16_t(half(ewram + StagedOam + i * 8 + k * 2));
        b.slot[i] = 0xFF;
        b.screen[i] = false;
    }
    for (uint32_t s = 0; s < 128; ++s) {
        const uint8_t* o = ewram + Slots + s * SlotBytes;
        const uint32_t i = half(o + 38);
        if (half(o) != 1 || i >= 128) continue;
        b.slot[i] = uint8_t(s);
        b.x[i] = int16_t(half(o + 20));
        b.y[i] = int16_t(half(o + 22));
        b.screen[i] = !o[5];
    }
    if (!std::memcmp(b.attr, builds_[newest_].attr, sizeof b.attr) && !std::memcmp(b.slot, builds_[newest_].slot, sizeof b.slot)) return;
    newest_ = (newest_ + 1) % 3;
    builds_[newest_] = b;
}

// The build that the displayed OAM came from.
const Scene::Build* Scene::shown(const uint8_t* oam) const {
    for (uint32_t back = 0; back < 3; ++back) {
        const Build& b = builds_[(newest_ + 3 - back) % 3];
        bool same = true;
        for (uint32_t i = 0; same && i < 128; ++i)
            for (uint32_t k = 0; k < 3; ++k) same &= b.attr[i][k] == half(oam + i * 8 + k * 2);
        if (same) return &b;
    }
    return nullptr;
}

void Scene::readLevels(Dozer* game, const DozerVideo& video) {
    const Memory m{dozer_ewram(game), dozer_iwram(game), dozer_rom(game), dozer_rom_len(game)};
    const DozerLine& line = video.lines[80];
    for (uint32_t i = 0; i < 4; ++i) levels_[i].on = layers_[i].on = false;
    if ((line.regs[0] & 7) > 1) return;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint8_t* l = m.ewram + Layers + i * LayerBytes;
        const uint32_t flags = l[60], bg = flags & 3, control = line.regs[4 + bg];
        if (!(flags & 8) || ((line.regs[0] & 7) == 1 && bg > 1) || (control & 0xC000)) continue;
        const uint32_t block = (control >> 8 & 31) * 0x800;
        if (word(l + 48) != 0x06000000 + block) continue;
        const uint8_t* head = m.at(word(l), 20);
        if (!head) continue;
        const int32_t w = int16_t(half(head + 16)), h = int16_t(half(head + 18));
        if (w <= 0 || h <= 0 || w * h > 0x10000) continue;
        const uint8_t* sets = m.at(word(head + 12), 8);
        const uint32_t live = word(l + 52);
        const uint8_t* cells = live ? m.at(live, size_t(w * h) * 2) : m.at(word(head + (flags & 16 ? 4 : 0)), size_t(w * h));
        if (!sets || !cells) continue;
        const uint32_t set[2] = {word(sets), word(sets + 4)};

        // Where the displayed picture is in the level. The game may already have
        // moved its camera for the next frame; the registers tell the difference.
        const int32_t hofs = line.regs[8 + bg * 2] & 0x1FF, vofs = line.regs[9 + bg * 2] & 0x1FF;
        const int32_t camX = int16_t(half(l + 20)) + int8_t(l[58]), camY = int16_t(half(l + 22)) + int8_t(l[59]);
        const int32_t x = camX + int8_t(hofs - l[56] - l[58]), y = camY + int8_t(vofs - l[57] - l[59]);
        const int32_t left = (x - 56) & ~7, top = (y - 24) & ~7;
        // Past the end of the level its last blocks repeat, unless the game itself
        // scrolls over the seam.
        const bool roundX = x < -8 || x + 240 > w * 16 + 8, roundY = y < -8 || y + 160 > h * 16 + 8;
        const auto place = [](int32_t v, int32_t n, bool round) { return round ? ((v % n) + n) % n : std::clamp(v, 0, n - 1); };

        Level& out = levels_[bg];
        out.front = flags & 16;
        const uint8_t* blocks = m.at(0x02000000 + Blocks, size_t(w * h) * 2);
        // Not empty, not a mere mark (AF) and not a stream of water (C6 to CD).
        const auto solid = [&](int32_t cell) { const uint32_t kind = blocks ? blocks[cell * 2] : 0; return kind && kind != 0xAF && !(kind >= 0xC6 && kind <= 0xCD); };
        uint32_t good = 0, bad = 0;
        const uint8_t* vram = video.vram;
        const uint16_t* pages = video.vram_map + line.vram * 48u;
        for (uint32_t r = 0; r < Rows; ++r) {
            const int32_t ty = (top >> 3) + int32_t(r), row = place(ty >> 1, h, roundY) * w;
            out.solid[r][0] = out.solid[r][1] = 0;
            for (uint32_t c = 0; c < Columns; ++c) {
                const int32_t tx = (left >> 3) + int32_t(c), cell = row + place(tx >> 1, w, roundX);
                const uint32_t id = live ? half(cells + cell * 2) : cells[cell];
                const uint8_t* tiles = m.at(set[id >> 15] + (id & 0x7FFF) * 8, 8);
                const uint16_t entry = tiles ? uint16_t(half(tiles + ((ty & 1) * 2 + (tx & 1)) * 2)) : 0;
                out.map[r * Columns + c] = entry;
                out.solid[r][c >> 5] |= uint32_t(solid(cell)) << (c & 31);
                // The hardware map must agree wherever it is visible.
                const int32_t sx = tx * 8 - x, sy = ty * 8 - y;
                if (sx < 0 || sx > 232 || sy < 0 || sy > 152) continue;
                const uint32_t at = block + (uint32_t(vofs + sy) >> 3 & 31) * 64 + (uint32_t(hofs + sx) >> 3 & 31) * 2;
                (half(vram + pages[at >> 11] * 2048u + (at & 2047)) == entry ? good : bad)++;
            }
        }
        if (bad * 8 > good) {
            ++rejected;
            continue;
        }
        out.on = true;
        out.originX = uint16_t((hofs + left - x) & 511);
        out.originY = uint16_t((vofs + top - y) & 511);
        layers_[bg] = {true, word(l), x, y};
    }
}

// Movement between the state on the display until now and the new one.
void Scene::compare(const DozerVideo& video) {
    const uint8_t* oam = video.oam + video.lines[159].oam * 0x400u;
    const Build* build = shown(oam);

    bool jump = fresh_;
    int32_t camX = 0, camY = 0;
    for (uint32_t bg = 0; bg < 4; ++bg) {
        const Layer &a = oldLayers_[bg], &b = layers_[bg];
        if (a.on != b.on || (a.on && (a.id != b.id || std::abs(a.x - b.x) > Limit || std::abs(a.y - b.y) > Limit))) jump = true;
        if (a.on && b.on) camX = b.x - a.x, camY = b.y - a.y;
    }
    moving_ = false;
    for (uint32_t y = 0; y < 160; ++y)
        for (uint32_t bg = 0; bg < 4; ++bg) {
            Move d;
            const int32_t dx = wrap9(video.lines[y].regs[8 + bg * 2] - offsets_[y][bg][0]);
            const int32_t dy = wrap9(video.lines[y].regs[9 + bg * 2] - offsets_[y][bg][1]);
            // Level maps are 256 wide and their offset wraps there.
            const auto near = [&](int32_t v) { return levels_[bg].on ? int32_t(int8_t(v)) : v; };
            if (!jump && std::abs(near(dx)) <= Limit && std::abs(near(dy)) <= Limit) d = {int16_t(near(dx)), int16_t(near(dy))};
            moving_ |= d.x || d.y;
            lines_[y][bg] = d;
        }

    uint8_t was[128];   // sprite object -> old OAM index
    std::memset(was, 0xFF, sizeof was);
    if (known_)
        for (uint32_t i = 0; i < 128; ++i)
            if (shown_.slot[i] != 0xFF) was[shown_.slot[i]] = uint8_t(i);
    for (uint32_t i = 0; i < 128; ++i) {
        sprites_[i] = {};
        const uint32_t a0 = half(oam + i * 8), a1 = half(oam + i * 8 + 2), a2 = half(oam + i * 8 + 4);
        if (jump || (a0 >> 8 & 3) == 2) continue;
        const uint8_t slot = build ? build->slot[i] : 0xFF, old = slot != 0xFF ? was[slot] : 0xFF;
        if (old != 0xFF) {
            const uint16_t* o = oam_[old];
            int32_t dx = wrap9(int32_t(a1 & 511) - (o[1] & 511)), dy = int8_t((a0 & 255) - (o[0] & 255));
            // Another frame of its animation can have another size and anchor:
            // then the object's own position tells the movement.
            if (((o[0] ^ a0) & 0xC300) || ((o[1] ^ a1) & 0xC000)) dx = build->x[i] - shown_.x[old], dy = build->y[i] - shown_.y[old];
            // A reused object: same place in the table, other graphics.
            const bool other = (o[2] ^ a2) >> 12 && ((o[1] ^ a1) & 0xC000);
            if (!other && std::abs(dx) <= Limit && std::abs(dy) <= Limit) {
                sprites_[i] = {int16_t(dx), int16_t(dy)};
                moving_ |= dx || dy;
                ++matched;
                continue;
            }
        }
        // New on screen: take it for part of the level, so that it moves with it.
        sprites_[i] = {int16_t(-camX), int16_t(-camY)};
        ++unmatched;
    }
    cuts += jump;
    if (build) shown_ = *build, std::memcpy(screen_, build->screen, sizeof screen_);
    known_ = build != nullptr;
}

void Scene::observe(Dozer* game, const DozerVideo& video) {
    readSprites(dozer_ewram(game));
    std::memcpy(oldLayers_, layers_, sizeof layers_);
    readLevels(game, video);

    const uint8_t* oam = video.oam + video.lines[159].oam * 0x400u;
    bool changed = fresh_;
    for (uint32_t i = 0; !changed && i < 128; ++i)
        for (uint32_t k = 0; k < 2; ++k) changed |= oam_[i][k] != half(oam + i * 8 + k * 2);
    for (uint32_t y = 0; !changed && y < 160; ++y)
        for (uint32_t k = 0; k < 8; ++k) changed |= offsets_[y][k >> 1][k & 1] != video.lines[y].regs[8 + k];
    if (!changed) {
        ++since_;
        return;
    }
    ++updates;
    for (uint32_t bg = 0; bg < 4; ++bg) {
        const DozerLine& line = video.lines[80];
        const int32_t step = wrap9(line.regs[8 + bg * 2] - offsets_[80][bg][0]);
        if (control_[bg] != line.regs[4 + bg] || std::abs(step) > 12) travel_[bg] = 0;
        else if (std::abs(travel_[bg]) < 24) travel_[bg] += step;
        control_[bg] = line.regs[4 + bg];
    }
    // The game moves things every second or third frame; expect the next step
    // to last as long as this one did. After a rest, as long as steps usually do.
    const uint32_t lasted = since_ + 1;
    if (lasted <= 4) period_ = lasted;
    ++periods[lasted <= 4 ? lasted - 1 : 4];
    since_ = 0;
    compare(video);
    fresh_ = false;
    for (uint32_t i = 0; i < 128; ++i)
        for (uint32_t k = 0; k < 3; ++k) oam_[i][k] = uint16_t(half(oam + i * 8 + k * 2));
    for (uint32_t y = 0; y < 160; ++y)
        for (uint32_t k = 0; k < 8; ++k) offsets_[y][k >> 1][k & 1] = video.lines[y].regs[8 + k];
}

float Scene::remaining(float sub) const {
    return moving_ ? std::max(0.0f, 1.0f - (float(since_) + sub) / float(period_)) : 0.0f;
}
