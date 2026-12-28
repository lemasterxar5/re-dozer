#pragma once
#include "frame_data.hpp"
#include "ui.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// The console's shaders on desktop OpenGL with deko3d's conventions
// (origin at the top left, depth 0..1).
class GlPpu {
public:
    GlPpu(uint32_t scale, bool smooth, uint32_t side = 0);
    ~GlPpu();
    void use();   // make this instance's context current
    // RGBA8, (240 + 2 * side)*scale x 160*scale, top row first.
    const std::vector<uint32_t>& draw(const DozerVideo& video, const Scene* scene = nullptr, float remaining = 0);
    // The last picture as the display shows it.
    const std::vector<uint32_t>& present(uint32_t w, uint32_t h, bool integer, bool panel, float grid, const ui::Canvas* overlay = nullptr);
    const ppu::Frame& last() const { return last_; }
    // Milliseconds of each pass, in order, of the last time().
    std::vector<std::pair<const char*, double>> passes;
    // Milliseconds of GPU work for one picture.
    double time(const DozerVideo& video, const Scene* scene, float remaining);
    std::string kinds();   // which shader each square of the voxel view uses
    bool voxel = false;
    float eyeX = 0, eyeY = 0;
    std::string renderer;
private:
    void mark(const char* name);   // the passes from here on are `name`; null ends
    bool timing_ = false;
    std::vector<std::pair<const char*, uint32_t>> marks_;
    void render(const DozerVideo& video, const Scene* scene, float remaining);
    struct Impl;
    std::unique_ptr<Impl> p;
    uint32_t scale_;
    bool smooth_;
    uint32_t side_;
    ppu::Frame last_;
    std::vector<uint32_t> pixels_, screen_;
};
bool writePng(const std::string& path, uint32_t w, uint32_t h, const uint32_t* rgba);
