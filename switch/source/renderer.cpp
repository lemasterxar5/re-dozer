#include "renderer.hpp"
#include "app.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

namespace {
constexpr uint32_t CodeBytes = 0x40000;
constexpr uint32_t align(uint32_t v, uint32_t a) { return (v + a - 1) & ~(a - 1); }
constexpr uint32_t UniformBytes = align(sizeof(ppu::Uniforms), DK_UNIFORM_BUF_ALIGNMENT);
constexpr uint32_t OutputBytes = align(sizeof(ppu::Output), DK_UNIFORM_BUF_ALIGNMENT);
constexpr uint32_t OverlayBytes = align(ui::StorageBytes, 0x100);
constexpr uint32_t StorageBytes = align(ppu::StorageBytes, 0x100);
constexpr uint32_t TimeBytes = DK_UNIFORM_BUF_ALIGNMENT;                        // GPU clock before and after
constexpr uint32_t SlotBytes = UniformBytes + 2 * OutputBytes + TimeBytes + StorageBytes;   // two outputs: picture, overlay

enum { SpriteId, WindowId, PictureId, SheetId, GrainId, RowsId, BlockId, ReliefRowsId, ReliefId, StartId, TilesId, ImageCount };
enum { NearestId, LinearId, SamplerCount };

void debug(void*, const char* context, DkResult result, const char* message) {
    if (result != DkResult_Success) app::fatal("deko3d: %s: %d: %s", context, int(result), message);
    app::log("deko3d: %s: %s", context, message);
}
}  // namespace

dk::UniqueMemBlock Renderer::block(size_t bytes, uint32_t flags) {
    auto b = dk::MemBlockMaker{device, align(uint32_t(bytes), DK_MEMBLOCK_ALIGNMENT)}.setFlags(flags).create();
    if (!b) app::fatal("deko3d: out of memory (%zu KB)", bytes / 1024);
    return b;
}

void Renderer::shader(dk::Shader& out, const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) app::fatal("missing shader %s", path);
    std::fseek(f, 0, SEEK_END);
    const uint32_t size = uint32_t(std::ftell(f)), at = codeUsed;
    std::rewind(f);
    codeUsed = align(at + size, DK_SHADER_CODE_ALIGNMENT);
    if (codeUsed + DK_SHADER_CODE_UNUSABLE_SIZE > CodeBytes) app::fatal("shader memory exhausted");
    const bool ok = std::fread(static_cast<uint8_t*>(codeMem.getCpuAddr()) + at, 1, size, f) == size;
    std::fclose(f);
    if (!ok) app::fatal("cannot read %s", path);
    dk::ShaderMaker{codeMem, at}.initialize(out);
    if (!out.isValid()) app::fatal("invalid shader %s", path);
}

void Renderer::init() {
    device = dk::DeviceMaker{}.setCbDebug(debug).create();
    queue = dk::QueueMaker{device}.setFlags(DkQueueFlags_Graphics).create();
    cmd = dk::CmdBufMaker{device}.create();
    if (!queue || !cmd) app::fatal("deko3d: no graphics queue");

    constexpr uint32_t dynamic = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
    codeMem = block(CodeBytes, dynamic | DkMemBlockFlags_Code);
    shader(spriteV, "romfs:/shaders/sprite_v.dksh");
    shader(spriteF, "romfs:/shaders/sprite_f.dksh");
    shader(windowF, "romfs:/shaders/window_f.dksh");
    shader(screenV, "romfs:/shaders/screen_v.dksh");
    shader(composeF, "romfs:/shaders/compose_f.dksh");
    shader(layersF, "romfs:/shaders/layers_f.dksh");
    shader(reliefRowsF, "romfs:/shaders/relief_rows_f.dksh");
    shader(reliefF, "romfs:/shaders/relief_f.dksh");
    shader(grainF, "romfs:/shaders/grain_f.dksh");
    shader(rowsF, "romfs:/shaders/rows_f.dksh");
    shader(reachF, "romfs:/shaders/reach_f.dksh");
    shader(startF, "romfs:/shaders/start_f.dksh");
    shader(tilesF, "romfs:/shaders/tiles_f.dksh");
    shader(flatF, "romfs:/shaders/flat_f.dksh");
    shader(finalF, "romfs:/shaders/final_f.dksh");
    shader(voxelF[0], "romfs:/shaders/voxel_f.dksh");
    shader(voxelF[1], "romfs:/shaders/voxel_front_f.dksh");
    shader(voxelF[2], "romfs:/shaders/voxel_wall_f.dksh");
    shader(voxelF[3], "romfs:/shaders/voxel_flat_f.dksh");
    shader(tilesV[0], "romfs:/shaders/tiles0_v.dksh");
    shader(tilesV[1], "romfs:/shaders/tiles1_v.dksh");
    shader(tilesV[2], "romfs:/shaders/tiles2_v.dksh");
    shader(tilesV[3], "romfs:/shaders/tiles3_v.dksh");
    shader(presentF, "romfs:/shaders/present_f.dksh");
    shader(uiV, "romfs:/shaders/ui_v.dksh");
    shader(uiF, "romfs:/shaders/ui_f.dksh");

    dataMem = block(size_t(SlotBytes) * Slots, dynamic);
    overlayMem = block(size_t(OverlayBytes) * Slots, dynamic);
    commandMem = block(CommandBytes * Slots, dynamic);
    for (uint32_t i = 0; i < Slots; ++i) {
        uint8_t* cpu = static_cast<uint8_t*>(dataMem.getCpuAddr()) + i * SlotBytes;
        const DkGpuAddr gpu = dataMem.getGpuAddr() + i * SlotBytes;
        slots[i].uniforms = reinterpret_cast<ppu::Uniforms*>(cpu);
        slots[i].storage = cpu + UniformBytes + 2 * OutputBytes + TimeBytes;
        slots[i].uniformsGpu = gpu;
        slots[i].outputGpu = gpu + UniformBytes;
        slots[i].storageGpu = gpu + UniformBytes + 2 * OutputBytes + TimeBytes;
        slots[i].overlay = static_cast<uint8_t*>(overlayMem.getCpuAddr()) + i * OverlayBytes;
        slots[i].overlayGpu = overlayMem.getGpuAddr() + i * OverlayBytes;
        slots[i].pictures = false;
        slots[i].commands = i * CommandBytes;
        slots[i].fence = {};
        slots[i].timed = false;
    }

    // Layers and picture, sized for the largest internal scale.
    struct Target { dk::Image* image; DkImageFormat format; uint32_t w = ppu::MaxWidth * MaxScale, h = ppu::Height * MaxScale; };
    const Target targets[] = {{&spriteImage, DkImageFormat_R32_Uint}, {&windowImage, DkImageFormat_R8_Uint},
                              {&depthImage, DkImageFormat_Z16}, {&pictureImage, DkImageFormat_RGBA8_Unorm},
                              {&sheetImage, DkImageFormat_R32_Uint, ppu::SheetWidth, ppu::SheetHeight},
                              {&grainImage, DkImageFormat_R32_Uint, ppu::SheetWidth / 2, ppu::SheetHeight / 2},
                              {&rowsImage, DkImageFormat_R8_Uint, ppu::SheetWidth / 2, ppu::SheetHeight / 2},
                              {&blockImage, DkImageFormat_R32_Uint, ppu::SheetWidth / 2, ppu::SheetHeight / 2},
                              {&reliefRowsImage, DkImageFormat_R8_Uint, ppu::MaxWidth, ppu::Height}, {&reliefImage, DkImageFormat_R8_Uint, ppu::MaxWidth, ppu::Height},
                              {&startImage, DkImageFormat_R8_Uint, ppu::MaxWidth, ppu::Height}, {&tilesImage, DkImageFormat_R8_Uint, ppu::TileColumns, ppu::TileRows}};
    constexpr uint32_t Targets = sizeof targets / sizeof *targets;
    dk::ImageLayout layouts[Targets];
    uint32_t offsets[Targets], total = 0;
    for (uint32_t i = 0; i < Targets; ++i) {
        // The depth buffer is never read as a texture: let the hardware pack it.
        dk::ImageLayoutMaker{device}.setFlags(DkImageFlags_UsageRender | (targets[i].image == &depthImage ? DkImageFlags_HwCompression : 0)).setFormat(targets[i].format)
            .setDimensions(targets[i].w, targets[i].h).initialize(layouts[i]);
        offsets[i] = align(total, layouts[i].getAlignment());
        total = offsets[i] + uint32_t(layouts[i].getSize());
    }
    targetMem = block(total, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    for (uint32_t i = 0; i < Targets; ++i) targets[i].image->initialize(layouts[i], targetMem, offsets[i]);

    descriptorMem = block(ImageCount * sizeof(dk::ImageDescriptor) + SamplerCount * sizeof(dk::SamplerDescriptor), dynamic);
    auto* images = static_cast<dk::ImageDescriptor*>(descriptorMem.getCpuAddr());
    images[SpriteId].initialize(dk::ImageView{spriteImage});
    images[WindowId].initialize(dk::ImageView{windowImage});
    images[PictureId].initialize(dk::ImageView{pictureImage});
    images[SheetId].initialize(dk::ImageView{sheetImage});
    images[GrainId].initialize(dk::ImageView{grainImage});
    images[RowsId].initialize(dk::ImageView{rowsImage});
    images[BlockId].initialize(dk::ImageView{blockImage});
    images[ReliefRowsId].initialize(dk::ImageView{reliefRowsImage});
    images[ReliefId].initialize(dk::ImageView{reliefImage});
    images[StartId].initialize(dk::ImageView{startImage});
    images[TilesId].initialize(dk::ImageView{tilesImage});
    auto* samplers = reinterpret_cast<dk::SamplerDescriptor*>(images + ImageCount);
    const auto clamp = [](DkFilter filter) {
        return dk::Sampler{}.setFilter(filter, filter).setWrapMode(DkWrapMode_ClampToEdge, DkWrapMode_ClampToEdge, DkWrapMode_ClampToEdge);
    };
    samplers[NearestId].initialize(clamp(DkFilter_Nearest));
    samplers[LinearId].initialize(clamp(DkFilter_Linear));

    // Display images are always 1080p; handheld mode shows a 720p corner of them.
    dk::ImageLayout layout;
    dk::ImageLayoutMaker{device}.setFlags(DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression)
        .setFormat(DkImageFormat_RGBA8_Unorm).setDimensions(MaxW, MaxH).initialize(layout);
    const uint32_t each = align(uint32_t(layout.getSize()), layout.getAlignment());
    displayMem = block(size_t(each) * Slots, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    std::array<DkImage const*, Slots> chain;
    for (uint32_t i = 0; i < Slots; ++i) {
        display[i].initialize(layout, displayMem, i * each);
        chain[i] = &display[i];
    }
    nwindowSetDimensions(nwindowGetDefault(), MaxW, MaxH);
    swapchain = dk::SwapchainMaker{device, nwindowGetDefault(), chain}.create();
    if (!swapchain) app::fatal("deko3d: no swapchain");
    swapchain.setSwapInterval(1);
}

void Renderer::exit() {
    if (queue) queue.waitIdle();
    swapchain = nullptr;
    cmd = nullptr;
    queue = nullptr;
    for (dk::UniqueMemBlock* m : {&displayMem, &descriptorMem, &targetMem, &commandMem, &overlayMem, &dataMem, &codeMem}) *m = nullptr;
    device = nullptr;
}

// The GPU's own clock over a finished picture. Movement at the display's rate
// matters more than the last bit of sharpness: when the pictures take nearly all
// the time there is, the internal resolution goes down a step; it comes back once
// there is clearly room.
void Renderer::judge(const Slot& slot, float budget) {
    if (!slot.timed) return;
    const auto* t = reinterpret_cast<const uint64_t*>(reinterpret_cast<const uint8_t*>(slot.uniforms) + UniformBytes + 2 * OutputBytes);
    const float ms = float(dkTimestampToNs(t[Parts * 2 + 1] - t[1])) / 1e6f;   // each report: a value, then the time
    if (!(ms > 0.0f) || ms > 1000.0f) return;
    for (uint32_t i = 0; i < Parts; ++i) parts[i] += float(dkTimestampToNs(t[i * 2 + 3] - t[i * 2 + 1])) / 1e6f;
    sum += ms, worst = std::max(worst, ms), ++pictures;
    busy += (ms - busy) * 0.1f;
    if (++calm < 30) return;   // let a change show first
    if (busy > budget * 0.88f && scale_ > 3) ++less, calm = 0;
    else if (less && scale_ > 1 && calm > 240 && busy * float((scale_ + 1) * (scale_ + 1)) / float(scale_ * scale_) < budget * 0.75f) --less, calm = 0;
}

Renderer::Load Renderer::load() {
    Load l{pictures ? sum / float(pictures) : 0, worst, pictures, scale_, {}};
    for (uint32_t i = 0; i < Parts; ++i) l.parts[i] = pictures ? parts[i] / float(pictures) : 0, parts[i] = 0;
    sum = worst = 0, pictures = 0;
    return l;
}

void Renderer::draw(const View& v) {
    const Settings& set = v.settings;
    const uint32_t dw = v.docked ? 1920 : 1280, dh = v.docked ? 1080 : 720, side = set.wide ? ppu::WideSide : 0;
    if (docked != int(v.docked)) {
        docked = v.docked;
        less = calm = 0;
        swapchain.setCrop(0, 0, int32_t(dw), int32_t(dh));
    }
    Slot& slot = slots[current];
    current = (current + 1) % Slots;
    slot.fence.wait();
    judge(slot, v.budget);
    if (v.settings.voxel != voxel_) voxel_ = v.settings.voxel, less = calm = 0;   // another cost altogether

    // One internal pixel per GBA pixel is exact, unless something is turned,
    // zoomed or halfway between two pixels, or the view has depth.
    const uint32_t most = dh / ppu::Height;
    const uint32_t scale = set.voxel || (set.smooth && (v.remaining > 0 || ppu::hasAffine(v.video, side))) ? std::max(most - std::min(less, most), 3u) : 1;
    scale_ = scale;
    const ppu::Frame frame = ppu::build(v.video, &v.scene, {scale, set.smooth, side, v.remaining, set.voxel, v.eyeX, v.eyeY}, *slot.uniforms, slot.storage);
    clippedFrames += frame.clipped;
    const ppu::View view = ppu::place({dw, dh, ppu::MaxWidth * MaxScale, ppu::Height * MaxScale, scale, side, frame.filled, set.integer, set.panel, set.grid ? 0.22f : 0.0f});
    const auto& quads = v.overlay.quads();
    if (!quads.empty()) {
        std::memcpy(slot.overlay, quads.data(), quads.size() * sizeof(ui::Quad));
        if (!slot.pictures) std::memcpy(slot.overlay + ui::PaletteOffset, v.overlay.data(), ui::Canvas::DataBytes);
        slot.pictures = true;
    }
    std::memcpy(reinterpret_cast<uint8_t*>(slot.uniforms) + UniformBytes, &view.output, sizeof view.output);

    if (v.interval != interval_) swapchain.setSwapInterval(interval_ = v.interval);
    const int image = queue.acquireImage(swapchain);

    cmd.clear();
    cmd.addMemory(commandMem, slot.commands, CommandBytes);
    // The CPU rewrote this slot behind the GPU's caches.
    cmd.barrier(DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_Shader | DkInvalidateFlags_Descriptors | DkInvalidateFlags_L2Cache);
    cmd.bindImageDescriptorSet(descriptorMem.getGpuAddr(), ImageCount);
    cmd.bindSamplerDescriptorSet(descriptorMem.getGpuAddr() + ImageCount * sizeof(dk::ImageDescriptor), SamplerCount);
    cmd.bindRasterizerState(dk::RasterizerState{}.setCullMode(DkFace_None));
    cmd.bindColorState(dk::ColorState{});
    cmd.bindColorWriteState(dk::ColorWriteState{});
    for (const DkStage stage : {DkStage_Vertex, DkStage_Fragment}) {
        cmd.bindUniformBuffer(stage, 0, slot.uniformsGpu, UniformBytes);
        cmd.bindStorageBuffer(stage, 0, slot.storageGpu, StorageBytes);
    }
    const auto area = [&](uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
        cmd.setViewports(0, DkViewport{float(x), float(y), float(w), float(h), 0.0f, 1.0f});
        cmd.setScissors(0, DkScissor{x, y, w, h});
    };
    const dk::ImageView sprites{spriteImage}, window{windowImage}, depth{depthImage}, picture{pictureImage}, screen{display[image]};

    uint32_t stamps = 0;
    const auto stamp = [&] { cmd.reportCounter(DkCounter_Timestamp, slot.outputGpu + 2 * OutputBytes + 16 * stamps++); };   // Parts + 1 of them
    stamp();
    const auto pass = [&](const dk::ImageView& to, uint32_t w, uint32_t h, const dk::Shader& f, uint32_t from, uint32_t second) {
        area(0, 0, w, h);
        cmd.bindRenderTargets(&to);
        cmd.bindTextures(DkStage_Fragment, 0, {dkMakeTextureHandle(from, NearestId), dkMakeTextureHandle(second, NearestId)});
        cmd.bindShaders(DkStageFlag_GraphicsMask, {&screenV, &f});
        cmd.draw(DkPrimitive_Triangles, 3, 1, 0, 0);
    };
    const auto ready = [&] { cmd.barrier(DkBarrier_Fragments, DkInvalidateFlags_Image); };
    const uint32_t pictureW = (ppu::Width + 2 * side) * scale, pictureH = ppu::Height * scale;

    // 1. Sprites: front one wins through the depth test.
    area(0, 0, pictureW, pictureH);
    cmd.bindRenderTargets(&sprites, &depth);
    cmd.clearColor(0, DkColorMask_RGBA, 0u, 0u, 0u, 0u);
    if (frame.sprites) {
        cmd.clearDepthStencil(true, 1.0f, 0, 0);
        cmd.bindDepthStencilState(dk::DepthStencilState{}.setDepthTestEnable(true).setDepthWriteEnable(true).setDepthCompareOp(DkCompareOp_Less));
        cmd.bindShaders(DkStageFlag_GraphicsMask, {&spriteV, &spriteF});
        cmd.draw(DkPrimitive_TriangleStrip, 4, frame.sprites, 0, 0);
    }
    cmd.bindDepthStencilState(dk::DepthStencilState{}.setDepthTestEnable(false).setDepthWriteEnable(false));

    // Sprite-shaped window.
    if (frame.windowSprites) {
        const uint32_t base = ppu::SpriteBase + frame.sprites * 8;
        cmd.bindRenderTargets(&window);
        cmd.clearColor(0, DkColorMask_RGBA, 0u, 0u, 0u, 0u);
        cmd.pushConstants(slot.uniformsGpu, UniformBytes, 8, sizeof base, &base);
        cmd.bindShaders(DkStageFlag_GraphicsMask, {&spriteV, &windowF});
        cmd.draw(DkPrimitive_TriangleStrip, 4, frame.windowSprites, 0, 0);
    }

    stamp();

    // 2. The text layers one by one, a texel per GBA pixel. Pictures between two
    // game frames move them but do not change them.
    const uint32_t kind = frame.layers | uint32_t(frame.voxel) << 4 | side << 5 | scale << 12 | uint32_t(set.smooth) << 16;
    const bool fresh = v.game != sheetOf || kind != sheetKind;
    if (frame.layers && fresh) {
        const dk::ImageView sheet{sheetImage};
        const uint32_t mx = frame.voxel ? ppu::SheetMarginX : side + 9, my = frame.voxel ? ppu::SheetMarginY : 9;   // no movement is longer
        cmd.bindRenderTargets(&sheet);
        cmd.bindShaders(DkStageFlag_GraphicsMask, {&screenV, &layersF});
        cmd.setViewports(0, DkViewport{0.0f, 0.0f, float(ppu::SheetWidth), float(ppu::SheetHeight), 0.0f, 1.0f});
        for (uint32_t bg = 0; bg < 4; ++bg) {
            if (!(frame.layers >> bg & 1)) continue;
            cmd.setScissors(0, DkScissor{(bg & 1) * ppu::SheetWidth / 2 + ppu::SheetMarginX - mx, (bg >> 1) * ppu::SheetHeight / 2 + ppu::SheetMarginY - my,
                                         ppu::Width + 2 * mx, frame.voxel ? ppu::SheetHeight / 2 : ppu::Height + 2 * my});
            cmd.draw(DkPrimitive_Triangles, 3, 1, 0, 0);
        }
        sheetOf = v.game;
        sheetKind = kind;
    }
    ready();
    stamp();

    if (frame.voxel) {
        // 3a. The voxel view: the shape of figures and blocks, how far the rays go
        // through nothing, and which shader each square of the screen needs.
        constexpr uint32_t halfW = ppu::SheetWidth / 2, halfH = ppu::SheetHeight / 2;
        const uint32_t w = ppu::Width + 2 * side;
        const dk::ImageView grain{grainImage}, rows{rowsImage}, blocks{blockImage}, reliefRows{reliefRowsImage}, relief{reliefImage}, start{startImage}, tiles{tilesImage};
        pass(reliefRows, w, ppu::Height, reliefRowsF, SpriteId, SpriteId);
        if (fresh) pass(grain, halfW, halfH, grainF, SheetId, SheetId);
        ready();
        pass(relief, w, ppu::Height, reliefF, ReliefRowsId, ReliefRowsId);
        if (fresh) {
            pass(rows, halfW, halfH, rowsF, GrainId, GrainId);
            ready();
            pass(blocks, halfW, halfH, reachF, GrainId, RowsId);
        }
        ready();
        pass(start, w, ppu::Height, startF, BlockId, SheetId);
        ready();
        pass(tiles, ppu::TileColumns, ppu::TileRows, tilesF, StartId, ReliefId);
        ready();
        stamp();

        area(0, 0, pictureW, pictureH);
        cmd.bindRenderTargets(&picture);
        cmd.bindTextures(DkStage_Vertex, 0, dkMakeTextureHandle(TilesId, NearestId));
        cmd.bindTextures(DkStage_Fragment, 0, {dkMakeTextureHandle(SpriteId, NearestId), dkMakeTextureHandle(WindowId, NearestId), dkMakeTextureHandle(SheetId, NearestId),
                                                dkMakeTextureHandle(ReliefId, NearestId), dkMakeTextureHandle(SpriteId, NearestId), dkMakeTextureHandle(BlockId, NearestId),
                                                dkMakeTextureHandle(StartId, NearestId)});
        for (const uint32_t k : {2u, 0u, 3u, 1u}) {
            if (k == 3 && !frame.flatLayers) continue;
            cmd.bindShaders(DkStageFlag_GraphicsMask, {&tilesV[k], &voxelF[k]});
            cmd.draw(DkPrimitive_TriangleStrip, 4, ppu::TileColumns * ppu::TileRows, 0, 0);
        }
        if (frame.screenSprites) {
            // Energy and gears, on top of it all.
            const uint32_t base = ppu::SpriteBase + (frame.sprites + frame.windowSprites) * 8;
            cmd.pushConstants(slot.uniformsGpu, UniformBytes, 8, sizeof base, &base);
            cmd.bindColorState(dk::ColorState{}.setBlendEnable(0, true));
            cmd.bindBlendStates(0, dk::BlendState{}.setColorBlendOp(DkBlendOp_Add).setSrcColorBlendFactor(DkBlendFactor_One).setDstColorBlendFactor(DkBlendFactor_SrcAlpha)
                                       .setAlphaBlendOp(DkBlendOp_Add).setSrcAlphaBlendFactor(DkBlendFactor_Zero).setDstAlphaBlendFactor(DkBlendFactor_One));
            cmd.bindShaders(DkStageFlag_GraphicsMask, {&spriteV, &finalF});
            cmd.draw(DkPrimitive_TriangleStrip, 4, frame.screenSprites, 0, 0);
            cmd.bindColorState(dk::ColorState{});
        }
    } else {
        // 3b. Backgrounds, windows and blending.
        stamp();
        area(0, 0, pictureW, pictureH);
        cmd.bindRenderTargets(&picture);
        cmd.bindTextures(DkStage_Fragment, 0, {dkMakeTextureHandle(SpriteId, NearestId), dkMakeTextureHandle(WindowId, NearestId), dkMakeTextureHandle(SheetId, NearestId)});
        cmd.bindShaders(DkStageFlag_GraphicsMask, {&screenV, frame.layers ? &flatF : &composeF});
        cmd.draw(DkPrimitive_Triangles, 3, 1, 0, 0);
    }
    ready();

    stamp();

    // 4. To the display.
    area(0, 0, MaxW, MaxH);
    cmd.bindRenderTargets(&screen);
    if (v.blank || view.x || view.y || view.w < dw || view.h < dh) cmd.clearColor(0, DkColorMask_RGBA, 0.0f, 0.0f, 0.0f, 1.0f);
    if (!v.blank) {
        area(view.x, view.y, view.w, view.h);
        cmd.bindUniformBuffer(DkStage_Fragment, 0, slot.outputGpu, OutputBytes);
        cmd.bindTextures(DkStage_Fragment, 0, dkMakeTextureHandle(PictureId, LinearId));
        cmd.bindShaders(DkStageFlag_GraphicsMask, {&screenV, &presentF});
        cmd.draw(DkPrimitive_Triangles, 3, 1, 0, 0);
    }

    // 5. Menu and messages.
    if (!quads.empty()) {
        const float target[4] = {float(ui::Width), float(ui::Height), float(ui::PaletteOffset / 4), float(ui::AtlasOffset / 4)};
        area(0, 0, dw, dh);
        for (const DkStage stage : {DkStage_Vertex, DkStage_Fragment}) {
            cmd.bindUniformBuffer(stage, 0, slot.outputGpu + OutputBytes, OutputBytes);
            cmd.bindStorageBuffer(stage, 0, slot.overlayGpu, OverlayBytes);
        }
        std::memcpy(reinterpret_cast<uint8_t*>(slot.uniforms) + UniformBytes + OutputBytes, target, sizeof target);
        cmd.bindColorState(dk::ColorState{}.setBlendEnable(0, true));
        cmd.bindBlendStates(0, dk::BlendState{}.setColorBlendOp(DkBlendOp_Add).setSrcColorBlendFactor(DkBlendFactor_SrcAlpha).setDstColorBlendFactor(DkBlendFactor_InvSrcAlpha)
                                   .setAlphaBlendOp(DkBlendOp_Add).setSrcAlphaBlendFactor(DkBlendFactor_Zero).setDstAlphaBlendFactor(DkBlendFactor_One));
        cmd.bindShaders(DkStageFlag_GraphicsMask, {&uiV, &uiF});
        cmd.draw(DkPrimitive_TriangleStrip, 4, uint32_t(quads.size()), 0, 0);
    }
    stamp();
    slot.timed = true;
    cmd.signalFence(slot.fence);

    queue.submitCommands(cmd.finishList());
    queue.presentImage(swapchain, image);
}
