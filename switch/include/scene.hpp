// What the running game knows beyond the 240x160 picture: the level around the
// camera, for the wide view, and which sprite is which from one update to the
// next, for the in-between positions of the 60 fps mode.
#pragma once
#include "dozer.h"
#include <cstdlib>

class Scene {
public:
    static constexpr uint32_t Columns = 48, Rows = 32;   // tiles around the camera
    struct Level {
        bool on = false;
        uint16_t originX = 0, originY = 0;   // background coordinates of the first tile, 9 bits
        bool front = false;                  // the layer with the blocks, not the wall behind
        uint16_t map[Columns * Rows];
        uint32_t solid[Rows][2];             // one bit per tile: part of a solid block
    };
    struct Move {
        int16_t x = 0, y = 0;
    };

    // After every emulated frame.
    void observe(Dozer* game, const DozerVideo& video);
    // Forget the past: another state was loaded.
    void cut() { fresh_ = true; }
    // How much of the last movement is still to come, 0..1, `sub` display
    // refreshes (0..1] into the current emulated frame.
    float remaining(float sub) const;

    const Level& level(uint32_t bg) const { return levels_[bg]; }
    // Movement since the previous game update.
    Move sprite(uint32_t oam) const { return sprites_[oam]; }
    Move background(uint32_t line, uint32_t bg) const { return lines_[line][bg]; }
    bool moving() const { return moving_; }
    // A sprite that belongs to the screen (energy, gears), not to the level.
    bool onScreen(uint32_t oam) const { return screen_[oam]; }
    // A background that has scrolled sideways (not just shaken): its map is made to go round.
    bool scrolls(uint32_t bg) const { return std::abs(travel_[bg]) >= 24; }
    // Statistics for the log and the test bench.
    uint32_t updates = 0, cuts = 0, matched = 0, unmatched = 0, rejected = 0;
    uint32_t periods[5] = {};

private:
    static constexpr int Limit = 48;   // a longer step is a cut, not a movement
    struct Build {   // sprites as the game prepared them
        uint16_t attr[128][3];
        uint8_t slot[128];
        bool screen[128];
        int16_t x[128], y[128];
        uint8_t count = 0;
    };
    struct Layer {
        bool on = false;
        uint32_t id = 0;
        int32_t x = 0, y = 0;
    };
    void readSprites(const uint8_t* ewram);
    void readLevels(Dozer* game, const DozerVideo& video);
    const Build* shown(const uint8_t* oam) const;
    void compare(const DozerVideo& video);

    Level levels_[4];
    Layer layers_[4], oldLayers_[4];
    Build builds_[3];
    uint32_t newest_ = 0;
    uint16_t oam_[128][3] = {};
    Build shown_;
    bool known_ = false, screen_[128] = {};
    uint16_t offsets_[160][4][2] = {};
    Move sprites_[128], lines_[160][4];
    bool moving_ = false, fresh_ = true;
    int32_t travel_[4] = {};
    uint32_t control_[4] = {};
    uint32_t since_ = 0, period_ = 2;
};
