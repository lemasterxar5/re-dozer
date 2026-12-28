#include "ui.hpp"
#include <algorithm>
#include <cstring>

namespace ui {
namespace {
// Places in the European cartridge image.
constexpr uint32_t Letters = 0x3074F4, LetterWidths = 0x30B4F4;       // the font of the dialogs
constexpr uint32_t WindowTiles = 0x36209C, WindowPalette = 0x3626BC;
constexpr uint32_t JillPalette = 0x2A7A04, DozerPalette = 0x2A7A44, GearPalette = 0x261B58, ButtonPalette = 0x3C0E58;
constexpr uint32_t Palettes[] = {WindowPalette, JillPalette, DozerPalette, GearPalette, ButtonPalette};
enum : uint32_t { OfWindow, OfJill, OfDozer, OfGear, OfButton };

// The dialog window as the game lays it out; 0xFF is the inside.
constexpr uint8_t In = 0xFF;
constexpr uint8_t Top[2][3] = {{4, 5, 6}, {12, 13, In}}, Left3[3] = {17, 18, In}, Left[3] = {0, 20, In};
constexpr uint8_t TopRight[2][3] = {{10, 11, 0}, {15, 16, 0}}, Right[3] = {14, 19, 0};
constexpr uint8_t LowLeft[2][3] = {{0, 23, 41}, {0, 25, 26}};
constexpr uint8_t LowRight[4][6] = {{In, In, In, 14, 21, 22}, {In, In, In, 14, 24, 36}, {28, 29, 30, 30, 31, 32}, {33, 39, 34, 34, 40, 35}};

uint32_t next(std::string_view& s) {
    const uint8_t c = uint8_t(s[0]);
    const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    uint32_t v = n == 1 ? c : c & (0x7F >> n);
    for (size_t i = 1; i < n && i < s.size(); ++i) v = v << 6 | (uint8_t(s[i]) & 0x3F);
    s.remove_prefix(std::min(n, s.size()));
    return v;
}

// Unicode to the game's own numbering.
uint8_t letter(uint32_t c) {
    if (c >= '0' && c <= '9') return uint8_t(0x80 + c - '0');
    if (c >= 'A' && c <= 'Z') return uint8_t(0x90 + c - 'A');
    if (c >= 'a' && c <= 'z') return uint8_t(0xAA + c - 'a');
    if (c >= 0xC0 && c <= 0xD6) return uint8_t(c - 0xBF);
    if (c >= 0xD8 && c <= 0xDE) return uint8_t(c - 0xC0);
    if (c >= 0xDF && c <= 0xF6) return uint8_t(c - 0xBF);
    if (c >= 0xF8 && c <= 0xFF) return uint8_t(c - 0xC0);
    switch (c) {
    case 0x152: return 0x40;
    case 0x153: return 0x41;
    case 0xA1: return 0x44;
    case 0xBF: return 0x45;
    case '!': return 0x46;
    case '?': return 0x47;
    case '.': return 0x4E;
    case ',': return 0x4F;
    case ':': return 0x50;
    case ';': return 0x51;
    case '"': return 0x54;
    case '\'': return 0x56;
    case '-': return 0x58;
    case '/': return 0x5B;
    default: return 0;
    }
}
}  // namespace

Canvas::Canvas() : data_(DataBytes) {}

void Canvas::take(const uint8_t* rom, uint32_t which, uint32_t from, uint32_t w, uint32_t h, uint32_t palette) {
    if (penX_ + w > AtlasSize) penX_ = 0, penY_ += 32;
    uint8_t* atlas = data_.data() + (AtlasOffset - PaletteOffset);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            const uint8_t two = rom[from + ((y >> 3) * (w >> 3) + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1)];
            atlas[(penY_ + y) * AtlasSize + penX_ + x] = x & 1 ? two >> 4 : two & 15;
        }
    images_[which] = {uint16_t(penX_), uint16_t(penY_), uint8_t(w), uint8_t(h), uint8_t(palette)};
    penX_ += w;
}

void Canvas::load(const uint8_t* rom, size_t size) {
    if (size < 0x400000) return;
    for (uint32_t p = 0; p < sizeof Palettes / 4; ++p)
        for (uint32_t i = 0; i < 16; ++i) {
            const uint32_t c = rom[Palettes[p] + i * 2] | rom[Palettes[p] + i * 2 + 1] << 8;
            const auto up = [](uint32_t v) { return v << 3 | v >> 2; };
            const uint32_t word = up(c & 31) | up(c >> 5 & 31) << 8 | up(c >> 10 & 31) << 16 | (i ? 0xFF000000 : 0);
            std::memcpy(data_.data() + p * 64 + i * 4, &word, 4);
        }
    // Letters: cells of 16x16, two bits a pixel; 1 ink, 2 shadow.
    uint8_t* atlas = data_.data() + (AtlasOffset - PaletteOffset);
    std::memcpy(widths_, rom + LetterWidths, sizeof widths_);
    for (uint32_t g = 0; g < 256; ++g)
        for (uint32_t y = 0; y < 12; ++y)
            for (uint32_t x = 0; x < 16; ++x) {
                const uint32_t cell = Letters + (g >> 3) * 0x200 + (g & 7) * 0x20 + (y >> 3) * 0x100 + (x >> 3) * 0x10;
                const uint8_t four = rom[cell + (y & 7) * 2 + (x & 4 ? 0 : 1)], v = four >> (6 - 2 * (x & 3)) & 3;
                atlas[((g >> 4) * 12 + y) * AtlasSize + (g & 15) * 16 + x] = v == 3 ? 0 : v;
            }
    for (uint32_t i = 0; i < 4; ++i) take(rom, Drill + i, 0x2A1404 + i * 0x200, 32, 32, OfDozer);
    for (uint32_t i = 0; i < 4; ++i) take(rom, Jill + i, i == 3 ? 0x27F204 : 0x27EC04 + i * 0x200, 32, 32, OfJill);
    for (uint32_t i = 0; i < 6; ++i) take(rom, Walk + i, 0x292C04 + i * 0x200, 32, 32, OfDozer);
    for (uint32_t i = 0; i < 2; ++i) take(rom, Gear + i, 0x2FE2B8 + i * 0x80, 16, 16, OfGear);
    take(rom, BigGear, 0x2FDD38, 16, 16, OfGear);
    take(rom, ButtonA, 0x2F724C, 16, 16, OfButton);
    take(rom, ButtonB, 0x2F734C, 16, 16, OfButton);
    for (uint32_t i = 1; i < 48; ++i) take(rom, Frame + i, WindowTiles + i * 32, 8, 8, OfWindow);
}

void Canvas::box(int x, int y, int w, int h, uint32_t colour) {
    if (quads_.size() < MaxQuads && w > 0 && h > 0) quads_.push_back({int16_t(x), int16_t(y), int16_t(w), int16_t(h), colour, 0, 0, 0, 0, {}});
}

int Canvas::width(std::string_view s) const {
    int w = 0;
    while (!s.empty()) w += widths_[letter(next(s))];
    return w;
}

int Canvas::text(int x, int y, uint32_t ink, uint32_t shadow, std::string_view s, int align) {
    const int total = width(s);
    x -= align == 1 ? total / 2 : align == 2 ? total : 0;
    while (!s.empty()) {
        const uint8_t g = letter(next(s));
        if (g && quads_.size() < MaxQuads)
            quads_.push_back({int16_t(x), int16_t(y), widths_[g], 12, ink, shadow, uint16_t((g & 15) * 16), uint16_t((g >> 4) * 12), 1, {}});
        x += widths_[g];
    }
    return total;
}

void Canvas::picture(uint32_t which, int x, int y, uint32_t tint, bool mirrored) {
    const Image& m = images_[which];
    if (m.w && quads_.size() < MaxQuads)
        quads_.push_back({int16_t(x), int16_t(y), m.w, m.h, tint, 0, m.u, m.v, 2u | uint32_t(m.palette) << 8 | uint32_t(mirrored) << 16, {}});
}

void Canvas::window(int x, int y, int columns, int rows) {
    uint32_t inside;
    std::memcpy(&inside, data_.data() + 2 * 4, 4);
    const int r = columns, b = rows;
    box(x + 12, y + 8, (r - 2) * 8 - 12, (b - 3) * 8, inside);
    const auto put = [&](int column, int row, uint8_t tile) {
        if (tile && tile != In) picture(Frame + tile, x + column * 8, y + row * 8);
    };
    for (int row = 0; row < b; ++row)
        for (int column = 0; column < r; ++column) {
            uint8_t t = In;
            if (row >= b - 4 && column >= r - 6) t = LowRight[row - (b - 4)][column - (r - 6)];
            else if (row < 2 && column < 3) t = Top[row][column];
            else if (row < 2 && column >= r - 3) t = TopRight[row][column - (r - 3)];
            else if (row == 0) t = column == 3 ? 6 : column == 4 ? 7 : column == 5 ? 8 : 9;
            else if (row == 2 && column < 3) t = Left3[column];
            else if (row >= b - 3 && row < b - 1 && column < 3) t = LowLeft[row - (b - 3)][column];
            else if (row == b - 1) t = 0;
            else if (row == b - 2) t = 27;
            else if (column < 3) t = Left[column];
            else if (column >= r - 3) t = Right[column - (r - 3)];
            put(column, row, t);
        }
}
}  // namespace ui
