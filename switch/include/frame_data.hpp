// CPU side of the GPU PPU: turns the per-line capture into one uniform block
// and one storage buffer. No pixel is computed here.
#pragma once
#include "dozer.h"
#include "scene.hpp"

namespace ppu {

constexpr uint32_t Width = 240, Height = 160;
// Extra pixels on each side that fill a 16:9 display (284.4 wide).
constexpr uint32_t WideSide = 23, MaxWidth = Width + 2 * WideSide;

// std140 mirror of `Line` in shaders/ppu.glsl.
struct Line {
    uint32_t dispcnt;   // | bit 16/17: this line is inside window 0/1 vertically
    uint32_t blend;     // BLDCNT | BLDALPHA << 16
    uint32_t effect;    // BLDY | priority of each background << (8 + 2 * bg) | MOSAIC << 16
    uint32_t winCtl;    // WININ | WINOUT << 16
    uint32_t winH;      // WIN0H | WIN1H << 16
    uint32_t palette;   // palette version | backdrop colour << 16
    uint32_t vram;      // VRAM version (0: pages in place)
    uint32_t order;     // backgrounds front to back, 4 bits each; count << 16; from bit 24,
                        // per background: goes on past the left, right screen edge
    uint32_t cnt[4];    // BGxCNT
    uint32_t ofs[4];    // BGxHOFS | BGxVOFS << 16
    int32_t ref[4];     // BG2X BG2Y BG3X BG3Y on this line
    int32_t step[4];    // their change towards the next line
    int32_t dx[4];      // BG2PA BG2PC BG3PA BG3PC
    uint32_t shift[4];  // movement still to come of each background, internal pixels, s16 x | y << 16
};
static_assert(sizeof(Line) == 128);

struct Uniforms {
    uint32_t base[4];   // word offsets in the storage buffer: palettes, page maps, sprites, VRAM
    uint32_t scale;     // internal pixels per GBA pixel
    uint32_t smooth;    // 1: rotated/scaled layers sampled at internal resolution
    uint32_t objWindow; // 1: the sprite window target holds this frame's mask
    uint32_t side;      // extra pixels on the left (and right)
    uint32_t level;     // word offset of the level maps
    uint32_t width;     // whole picture, GBA pixels
    uint32_t levelMask; // backgrounds that have one
    uint32_t pad;
    uint32_t origin[4]; // background coordinates of its first tile, x | y << 16
    Line lines[Height];
    float eye[4];       // voxel view: slope of the middle ray (x, y), change per pixel, thickness of the level
    uint32_t role[4];   // what each background is there, see ppu.glsl
    uint32_t vox[4];    // word offset of the solid tiles, background with the blocks, its priority, wall behind it
    uint32_t back[4];   // backgrounds at the wall and beyond (4: none); flags, see ppu.glsl
    float unit[4];      // 1 / scale, side, scale, picture width in internal pixels
};

// One sprite on one band of lines that share an OAM version.
struct Sprite {
    uint32_t attr01, attr2;   // attr2: | OAM index << 16
    uint32_t pab, pcd;        // affine matrix, two s16 each
    int32_t x, y;             // top-left in internal pixels, may be negative
    uint32_t size;            // texture w | h << 8 | box w << 16 | box h << 24
    uint32_t band;            // first line | end line << 16
};
static_assert(sizeof(Sprite) == 32);

// Storage buffer layout, in 32-bit words.
constexpr uint32_t PaletteBase = 0;
constexpr uint32_t MapBase = PaletteBase + Height * 256;
constexpr uint32_t SpriteBase = MapBase + Height * 24;
constexpr uint32_t MaxSprites = 4096;
constexpr uint32_t LevelBase = SpriteBase + MaxSprites * 8;
constexpr uint32_t SolidBase = LevelBase + 4 * Scene::Columns * Scene::Rows / 2;
constexpr uint32_t VramBase = SolidBase + Scene::Rows * 2;
// The sheet of separate layers for the voxel view.
constexpr uint32_t SheetMarginX = 48, SheetMarginY = 24;
constexpr uint32_t SheetWidth = 672, SheetHeight = 448;
constexpr uint32_t TileColumns = 36, TileRows = 20;   // 8 x 8 pixels each, over the widest picture
constexpr uint32_t MaxPages = 1536;
constexpr uint32_t StorageBytes = (VramBase + MaxPages * 512) * 4;

struct Frame {
    uint32_t sprites = 0;        // drawn sprites: SpriteBase + 0..sprites
    uint32_t windowSprites = 0;  // window sprites follow them
    uint32_t screenSprites = 0;  // then those fixed to the screen (voxel view only)
    bool flatLayers = false;     // voxel view: message boxes and the like in front
    uint32_t layers = 0;         // backgrounds the sheet of separate layers needs; 0: not used
    bool voxel = false;          // there is a level to show as a box
    uint32_t bytes = 0;          // storage actually written
    bool clipped = false;        // a capacity limit was hit
    bool filled = true;          // the side strips have content of their own
};

// True when a rotated or scaled layer or sprite is on screen: the only content
// that gains detail from an internal resolution above 1x.
bool hasAffine(const DozerVideo& video, uint32_t side = 0);

// std140 mirror of `Output` in shaders/present.frag.glsl.
struct Output {
    float rect[4], size[4], look[4];
};
struct View {
    uint32_t x, y, w, h;   // picture on the display
    Output output;
};
struct Placement {
    uint32_t displayW, displayH, textureW, textureH, scale;
    uint32_t side = 0;       // extra pixels on each side of the picture
    bool filled = true;      // false: soft continuation of the picture instead of the strips
    bool integer = false;    // the largest whole multiple instead of the full height
    bool panel = false;
    float grid = 0;
};
View place(const Placement& p);

struct Options {
    uint32_t scale = 1;
    bool smooth = true;
    uint32_t side = 0;
    float remaining = 0;     // Scene::remaining
    bool voxel = false;
    float eyeX = 0, eyeY = 0;   // the camera away from its usual place, -1..1
};
// `scene` may be null when neither the wide view nor movement is wanted.
Frame build(const DozerVideo& video, const Scene* scene, const Options& options, Uniforms& uniforms, void* storage);

}  // namespace ppu
