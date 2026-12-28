// Overlay drawing on a grid of 320x180 big pixels, 4 display pixels each in
// handheld mode and 6 in the dock. Letters and pictures are the game's own,
// taken from the player's cartridge image when the program starts.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ui {
constexpr int Width = 320, Height = 180;
struct Quad {
    int16_t x, y, w, h;      // big pixels
    uint32_t colour;         // RGBA8, R lowest: the box, the letters or a tint
    uint32_t shadow;         // of letters
    uint16_t u, v;           // place in the atlas
    uint32_t kind;           // 0 box, 1 letters, 2 picture | palette row << 8 | mirrored << 16
    uint32_t pad[2];
};
static_assert(sizeof(Quad) == 32);
constexpr uint32_t MaxQuads = 2048, AtlasSize = 512, PaletteRows = 8;
// Storage buffer: quads, palettes (16 words a row), atlas (one byte per pixel, a colour number).
constexpr uint32_t PaletteOffset = MaxQuads * sizeof(Quad), AtlasOffset = PaletteOffset + PaletteRows * 64, StorageBytes = AtlasOffset + AtlasSize * AtlasSize;

constexpr uint32_t rgba(uint32_t rgb, float alpha = 1) {
    return (rgb >> 16 & 255) | (rgb & 0xFF00) | (rgb & 255) << 16 | uint32_t(alpha * 255 + 0.5f) << 24;
}

// Pictures; the numbered ones are the frames of a movement.
enum Picture : uint32_t {
    Drill, DrillEnd = Drill + 4, Jill = DrillEnd, JillEnd = Jill + 4, Walk = JillEnd, WalkEnd = Walk + 6,
    Gear = WalkEnd, GearEnd = Gear + 2, BigGear = GearEnd, ButtonA, ButtonB, Frame, FrameEnd = Frame + 64, Pictures = FrameEnd
};

class Canvas {
public:
    Canvas();
    // The European cartridge image; read here only.
    void load(const uint8_t* rom, size_t size);
    void begin() { quads_.clear(); }
    void box(int x, int y, int w, int h, uint32_t colour);
    // Returns the width. `align` 0 left, 1 centre, 2 right of x; y is the top of the 12 pixel line.
    int text(int x, int y, uint32_t ink, uint32_t shadow, std::string_view utf8, int align = 0);
    int width(std::string_view utf8) const;
    void picture(uint32_t which, int x, int y, uint32_t tint = 0xFFFFFFFF, bool mirrored = false);
    // The game's dialog window, whole tiles of 8 pixels; at least 12 by 8.
    void window(int x, int y, int columns, int rows);

    const std::vector<Quad>& quads() const { return quads_; }
    const uint8_t* data() const { return data_.data(); }   // palettes and atlas
    static constexpr size_t DataBytes = StorageBytes - PaletteOffset;

private:
    struct Image {
        uint16_t u, v;
        uint8_t w, h, palette;
    };
    void take(const uint8_t* rom, uint32_t which, uint32_t from, uint32_t w, uint32_t h, uint32_t palette);
    std::vector<Quad> quads_;
    std::vector<uint8_t> data_;
    Image images_[Pictures] = {};
    uint8_t widths_[256] = {};
    uint32_t penX_ = 0, penY_ = 192;   // below the letters
};
}  // namespace ui
