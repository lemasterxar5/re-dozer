// The GBA picture unit on deko3d. The CPU only hands over video memory and the
// registers of each line; every pixel is produced by the GPU.
#pragma once
#include "frame_data.hpp"
#include "menu.hpp"
#include "ui.hpp"
#include <deko3d.hpp>

// What one display refresh shows.
struct View {
    const DozerVideo& video;
    const Scene& scene;
    const Settings& settings;
    float remaining;          // Scene::remaining, 0 without in-between positions
    uint64_t game;            // game frames run so far: what shows changes with it
    float eyeX, eyeY;         // voxel view: the camera away from its usual place, -1..1
    float budget;             // milliseconds there are for a picture
    uint32_t interval;        // refreshes of the display each picture stays
    bool docked;
    bool blank;               // the console sleeps: nothing but the overlay
    const ui::Canvas& overlay;
};

class Renderer {
public:
    void init();
    void exit();
    void draw(const View& view);
    uint32_t clippedFrames = 0;
    // GPU time of the pictures since the last call, milliseconds: mean and worst.
    static constexpr uint32_t Parts = 5;   // sprites, layers, shapes, picture, display
    struct Load { float mean, worst; uint32_t pictures, scale; float parts[Parts]; };
    Load load();

private:
    static constexpr uint32_t Slots = 3, MaxW = 1920, MaxH = 1080, MaxScale = 6;
    static constexpr uint32_t CommandBytes = 0x10000;

    struct Slot {
        dk::Fence fence;
        ppu::Uniforms* uniforms;
        void* storage;
        uint8_t* overlay;
        DkGpuAddr uniformsGpu, storageGpu, outputGpu, overlayGpu;
        bool pictures;    // the menu's palettes and atlas are there
        uint32_t commands;
        bool timed;
    };
    dk::UniqueMemBlock block(size_t bytes, uint32_t flags);
    void shader(dk::Shader& out, const char* path);

    dk::UniqueDevice device;
    dk::UniqueQueue queue;
    dk::UniqueCmdBuf cmd;
    dk::UniqueMemBlock codeMem, dataMem, overlayMem, commandMem, targetMem, displayMem, descriptorMem;
    dk::UniqueSwapchain swapchain;
    uint32_t codeUsed = 0;
    dk::Shader spriteV, spriteF, windowF, screenV, composeF, layersF, reliefRowsF, reliefF, grainF, rowsF, reachF, startF, tilesF, flatF, finalF, voxelF[4], tilesV[4], presentF, uiV, uiF;
    dk::Image spriteImage, windowImage, depthImage, pictureImage, sheetImage, grainImage, rowsImage, blockImage, reliefRowsImage, reliefImage, startImage, tilesImage, display[Slots];
    Slot slots[Slots];
    uint32_t current = 0;
    int docked = -1;
    void judge(const Slot& slot, float budget);
    uint32_t interval_ = 1;
    bool voxel_ = false;
    uint64_t sheetOf = ~0ull;             // the game frame the sheet of layers is from
    uint32_t sheetKind = ~0u;
    uint32_t less = 0, calm = 0, pictures = 0, scale_ = 0;   // internal scale taken away while the GPU is short of time
    float busy = 0, sum = 0, worst = 0, parts[Parts] = {};
};
