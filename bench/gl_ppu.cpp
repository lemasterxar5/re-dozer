#include "bench.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace {
typedef char GLchar;
typedef ptrdiff_t GLsizeiptr, GLintptr;
#define GLFN(X) \
    X(GLuint, CreateShader, (GLenum)) X(void, ShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
    X(void, CompileShader, (GLuint)) X(void, GetShaderiv, (GLuint, GLenum, GLint*)) \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) X(GLuint, CreateProgram, ()) \
    X(void, AttachShader, (GLuint, GLuint)) X(void, LinkProgram, (GLuint)) X(void, GetProgramiv, (GLuint, GLenum, GLint*)) \
    X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) X(void, UseProgram, (GLuint)) \
    X(void, CreateBuffers, (GLsizei, GLuint*)) X(void, NamedBufferData, (GLuint, GLsizeiptr, const void*, GLenum)) \
    X(void, NamedBufferSubData, (GLuint, GLintptr, GLsizeiptr, const void*)) X(void, BindBufferBase, (GLenum, GLuint, GLuint)) \
    X(void, CreateTextures, (GLenum, GLsizei, GLuint*)) X(void, TextureStorage2D, (GLuint, GLsizei, GLenum, GLsizei, GLsizei)) \
    X(void, TextureParameteri, (GLuint, GLenum, GLint)) X(void, BindTextureUnit, (GLuint, GLuint)) \
    X(void, CreateFramebuffers, (GLsizei, GLuint*)) X(void, NamedFramebufferTexture, (GLuint, GLenum, GLuint, GLint)) \
    X(GLenum, CheckNamedFramebufferStatus, (GLuint, GLenum)) X(void, BindFramebuffer, (GLenum, GLuint)) \
    X(void, ClearNamedFramebufferuiv, (GLuint, GLenum, GLint, const GLuint*)) X(void, ClearNamedFramebufferfv, (GLuint, GLenum, GLint, const GLfloat*)) \
    X(void, ClipControl, (GLenum, GLenum)) X(void, CreateVertexArrays, (GLsizei, GLuint*)) X(void, BindVertexArray, (GLuint)) \
    X(void, DrawArraysInstancedBaseInstance, (GLenum, GLint, GLsizei, GLsizei, GLuint)) \
    X(void, CreateSamplers, (GLsizei, GLuint*)) X(void, SamplerParameteri, (GLuint, GLenum, GLint)) X(void, BindSampler, (GLuint, GLuint)) \
    X(void, GenQueries, (GLsizei, GLuint*)) X(void, BeginQuery, (GLenum, GLuint)) X(void, EndQuery, (GLenum)) X(void, GetQueryObjectui64v, (GLuint, GLenum, uint64_t*)) \
    X(void, Uniform1i, (GLint, GLint)) X(void, GetTextureImage, (GLuint, GLint, GLenum, GLenum, GLsizei, void*))
#define DECL(R, N, A) R(APIENTRY* gl##N) A;
GLFN(DECL)

[[noreturn]] void die(const std::string& s) {
    std::fprintf(stderr, "gl: %s\n", s.c_str());
    std::exit(3);
}
std::string slurp(const std::string& name) {
    const char* other = std::getenv("BENCH_SHADERS");
    std::ifstream f(std::string(other ? other : SHADER_DIR) + "/" + name, std::ios::binary);
    if (!f) die("missing shader " + name);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
GLuint compile(GLenum stage, const std::string& name, const char* define) {
    std::string s = slurp(name);
    const size_t line = s.find('\n') + 1;
    s.insert(line, "#define ON_PC\n");
    if (*define) s.insert(line, std::string("#define ") + define + "\n");
    const std::string mark = "//@PPU@";
    if (const size_t at = s.find(mark); at != std::string::npos) s.replace(at, mark.size(), slurp("ppu.glsl"));
    const GLuint id = glCreateShader(stage);
    const char* text = s.c_str();
    glShaderSource(id, 1, &text, nullptr);
    glCompileShader(id);
    GLint ok = 0;
    glGetShaderiv(id, 0x8B81, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(id, sizeof log, nullptr, log);
        die(name + ": " + log);
    }
    return id;
}
GLuint program(const std::string& v, const std::string& f, const char* define = "", const char* vertexDefine = "") {
    const GLuint id = glCreateProgram();
    glAttachShader(id, compile(0x8B31, v, vertexDefine));
    glAttachShader(id, compile(0x8B30, f, define));
    glLinkProgram(id);
    GLint ok = 0;
    glGetProgramiv(id, 0x8B82, &ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(id, sizeof log, nullptr, log);
        die(f + ": " + log);
    }
    return id;
}
}  // namespace

struct GlPpu::Impl {
    HWND window{};
    HDC dc{};
    HGLRC rc{};
    GLuint spriteProgram{}, windowProgram{}, composeProgram{}, layersProgram{}, reliefProgram{}, grainProgram{}, startProgram{}, rowsProgram{}, reachProgram{}, reliefRowsProgram{}, flatProgram{}, voxelFlatProgram{}, voxelProgram{}, tilesProgram{}, finalProgram{}, frontProgram{}, wallProgram{}, presentProgram{}, uiProgram{}, uiStorage{};
    GLuint outputs{}, sampler{};
    GLuint uniforms{}, storage{}, vao{};
    GLuint spriteTex{}, windowTex{}, depthTex{}, colourTex{};
    GLuint startTex{}, startFb{}, blockTex{}, blockFb{}, tilesTex{}, tilesFb{}, grainTex{}, grainFb{}, rowsTex{}, rowsFb{}, reliefRowsTex{}, reliefRowsFb{}, sheetTex{}, reliefTex{}, screenTex{}, sheetFb{}, reliefFb{}, screenFb{};
    GLuint spriteFb{}, windowFb{}, composeFb{};
    ppu::Uniforms cpuUniforms;
    std::vector<uint8_t> cpuStorage = std::vector<uint8_t>(ppu::StorageBytes);
};

GlPpu::GlPpu(uint32_t scale, bool smooth, uint32_t side) : p(new Impl), scale_(scale), smooth_(smooth), side_(side) {
    WNDCLASSA wc{};
    wc.style = CS_OWNDC;
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "dozer-bench";
    RegisterClassA(&wc);
    p->window = CreateWindowA("dozer-bench", "bench", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, wc.hInstance, nullptr);
    p->dc = GetDC(p->window);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof pfd;
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.cColorBits = 32;
    SetPixelFormat(p->dc, ChoosePixelFormat(p->dc, &pfd), &pfd);
    HGLRC boot = wglCreateContext(p->dc);
    wglMakeCurrent(p->dc, boot);
    typedef HGLRC(WINAPI * Create)(HDC, HGLRC, const int*);
    auto create = reinterpret_cast<Create>(reinterpret_cast<void*>(wglGetProcAddress("wglCreateContextAttribsARB")));
    if (!create) die("no modern OpenGL driver");
    const int attribs[] = {0x2091, 4, 0x2092, 5, 0x9126, 1, 0};
    p->rc = create(p->dc, nullptr, attribs);
    if (!p->rc) die("OpenGL 4.5 core is not available");
    wglMakeCurrent(p->dc, p->rc);
    wglDeleteContext(boot);
#define LOAD(R, N, A) \
    gl##N = reinterpret_cast<decltype(gl##N)>(reinterpret_cast<void*>(wglGetProcAddress("gl" #N))); \
    if (!gl##N) die("missing gl" #N);
    GLFN(LOAD)
    renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));

    p->spriteProgram = program("sprite.vert.glsl", "sprite.frag.glsl");
    p->windowProgram = program("sprite.vert.glsl", "sprite.frag.glsl", "SPRITE_WINDOW");
    p->composeProgram = program("screen.vert.glsl", "compose.frag.glsl");
    p->layersProgram = program("screen.vert.glsl", "layers.frag.glsl");
    p->grainProgram = program("screen.vert.glsl", "grain.frag.glsl");
    p->startProgram = program("screen.vert.glsl", "start.frag.glsl");
    p->rowsProgram = program("screen.vert.glsl", "reach.frag.glsl", "REACH_ROWS");
    p->reachProgram = program("screen.vert.glsl", "reach.frag.glsl");
    p->reliefRowsProgram = program("screen.vert.glsl", "relief.frag.glsl", "RELIEF_ROWS");
    p->flatProgram = program("screen.vert.glsl", "flat.frag.glsl");
    p->voxelFlatProgram = program("tiles.vert.glsl", "voxel.frag.glsl", "VOXEL_FLAT", "KIND 3u");
    p->reliefProgram = program("screen.vert.glsl", "relief.frag.glsl");
    p->voxelProgram = program("tiles.vert.glsl", "voxel.frag.glsl", "", "KIND 0u");
    p->frontProgram = program("tiles.vert.glsl", "voxel.frag.glsl", "VOXEL_FRONT", "KIND 1u");
    p->wallProgram = program("tiles.vert.glsl", "voxel.frag.glsl", "VOXEL_WALL", "KIND 2u");
    p->tilesProgram = program("screen.vert.glsl", "tiles.frag.glsl");
    p->finalProgram = program("sprite.vert.glsl", "sprite.frag.glsl", "SPRITE_FINAL");
    p->presentProgram = program("screen.vert.glsl", "present.frag.glsl");
    p->uiProgram = program("ui.vert.glsl", "ui.frag.glsl");
    glCreateBuffers(1, &p->uiStorage);
    glNamedBufferData(p->uiStorage, ui::StorageBytes, nullptr, 0x88E8);
    glCreateBuffers(1, &p->outputs);
    glNamedBufferData(p->outputs, sizeof(ppu::Output), nullptr, 0x88E8);
    glCreateSamplers(1, &p->sampler);
    glSamplerParameteri(p->sampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glSamplerParameteri(p->sampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glCreateBuffers(1, &p->uniforms);
    glNamedBufferData(p->uniforms, sizeof(ppu::Uniforms), nullptr, 0x88E8);
    glCreateBuffers(1, &p->storage);
    glNamedBufferData(p->storage, ppu::StorageBytes, nullptr, 0x88E8);
    glCreateVertexArrays(1, &p->vao);
    const GLsizei w = (240 + 2 * side) * scale, h = 160 * scale;
    auto texture = [&](GLuint& t, GLenum format, GLsizei w, GLsizei h) {
        glCreateTextures(GL_TEXTURE_2D, 1, &t);
        glTextureStorage2D(t, 1, format, w, h);
        glTextureParameteri(t, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(t, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    };
    texture(p->spriteTex, 0x8236, w, h);   // R32UI
    texture(p->windowTex, 0x8232, w, h);   // R8UI
    texture(p->depthTex, 0x81A5, w, h);    // DEPTH_COMPONENT16
    texture(p->colourTex, 0x8058, w, h);   // RGBA8
    auto target = [&](GLuint& fb, GLuint colour, GLuint depth) {
        glCreateFramebuffers(1, &fb);
        glNamedFramebufferTexture(fb, 0x8CE0, colour, 0);
        if (depth) glNamedFramebufferTexture(fb, 0x8D00, depth, 0);
        if (glCheckNamedFramebufferStatus(fb, 0x8D40) != 0x8CD5) die("incomplete framebuffer");
    };
    target(p->spriteFb, p->spriteTex, p->depthTex);
    target(p->windowFb, p->windowTex, 0);
    target(p->composeFb, p->colourTex, 0);
    texture(p->screenTex, 0x8236, w, h);
    texture(p->sheetTex, 0x8236, ppu::SheetWidth, ppu::SheetHeight);
    texture(p->reliefTex, 0x8232, 240 + 2 * side, 160);
    target(p->screenFb, p->screenTex, p->depthTex);
    target(p->sheetFb, p->sheetTex, 0);
    texture(p->blockTex, 0x8236, ppu::SheetWidth / 2, ppu::SheetHeight / 2);
    target(p->blockFb, p->blockTex, 0);
    texture(p->grainTex, 0x8236, ppu::SheetWidth / 2, ppu::SheetHeight / 2);
    target(p->grainFb, p->grainTex, 0);
    texture(p->rowsTex, 0x8232, ppu::SheetWidth / 2, ppu::SheetHeight / 2);
    target(p->rowsFb, p->rowsTex, 0);
    texture(p->startTex, 0x8232, 240 + 2 * side, 160);
    target(p->startFb, p->startTex, 0);
    texture(p->tilesTex, 0x8232, ppu::TileColumns, ppu::TileRows);
    target(p->tilesFb, p->tilesTex, 0);
    texture(p->reliefRowsTex, 0x8232, 240 + 2 * side, 160);
    target(p->reliefRowsFb, p->reliefRowsTex, 0);
    target(p->reliefFb, p->reliefTex, 0);
    glClipControl(0x8CA2, 0x935F);   // upper left, zero to one
    pixels_.resize(size_t(w) * h);
}

GlPpu::~GlPpu() {
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(p->rc);
    ReleaseDC(p->window, p->dc);
    DestroyWindow(p->window);
}

void GlPpu::render(const DozerVideo& video, const Scene* scene, float remaining) {
    last_ = ppu::build(video, scene, {scale_, smooth_, side_, remaining, voxel, eyeX, eyeY}, p->cpuUniforms, p->cpuStorage.data());
    glNamedBufferSubData(p->uniforms, 0, sizeof(ppu::Uniforms), &p->cpuUniforms);
    glNamedBufferSubData(p->storage, 0, last_.bytes, p->cpuStorage.data());
    glBindBufferBase(0x8A11, 0, p->uniforms);
    glBindBufferBase(0x90D2, 0, p->storage);
    glBindVertexArray(p->vao);
    glViewport(0, 0, (240 + 2 * side_) * scale_, 160 * scale_);
    glDisable(GL_DITHER);
    const GLuint zero[4] = {};
    const GLfloat one = 1.0f;

    mark("sprites");
    glBindFramebuffer(0x8D40, p->spriteFb);
    glClearNamedFramebufferuiv(p->spriteFb, 0x1800, 0, zero);
    glDepthMask(GL_TRUE);
    glClearNamedFramebufferfv(p->spriteFb, 0x1801, 0, &one);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glUseProgram(p->spriteProgram);
    if (last_.sprites) glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, last_.sprites, 0);
    glDisable(GL_DEPTH_TEST);
    if (last_.windowSprites) {
        // gl_InstanceID ignores the base instance, so shift the sprite base.
        const uint32_t base = ppu::SpriteBase + last_.sprites * 8;
        glNamedBufferSubData(p->uniforms, 8, 4, &base);
        glBindFramebuffer(0x8D40, p->windowFb);
        glClearNamedFramebufferuiv(p->windowFb, 0x1800, 0, zero);
        glUseProgram(p->windowProgram);
        glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, last_.windowSprites, 0);
    }
    const auto pass = [&](GLuint fb, GLsizei w, GLsizei h, GLuint program, GLuint from, GLuint second = 0) {
        glBindFramebuffer(0x8D40, fb);
        glViewport(0, 0, w, h);
        glBindTextureUnit(0, from);
        if (second) glBindTextureUnit(1, second);
        glUseProgram(program);
        glDrawArraysInstancedBaseInstance(GL_TRIANGLES, 0, 3, 1, 0);
    };
    if (last_.layers) {
        mark("layers");
        glEnable(GL_SCISSOR_TEST);
        const GLint mx = last_.voxel ? 48 : GLint(side_) + 9, my = last_.voxel ? 24 : 9;   // no movement is longer
        for (uint32_t bg = 0; bg < 4; ++bg) {
            if (!(last_.layers >> bg & 1)) continue;
            glScissor(GLint(bg & 1) * 336 + 48 - mx, GLint(bg >> 1) * 224 + 24 - my, 240 + 2 * mx, last_.voxel ? 224 : 160 + 2 * my);
            pass(p->sheetFb, ppu::SheetWidth, ppu::SheetHeight, p->layersProgram, p->spriteTex);
        }
        glDisable(GL_SCISSOR_TEST);
    }
    if (last_.voxel) {
        mark("relief");
        pass(p->reliefRowsFb, 240 + 2 * side_, 160, p->reliefRowsProgram, p->spriteTex);
        pass(p->reliefFb, 240 + 2 * side_, 160, p->reliefProgram, p->reliefRowsTex);
        mark("grain");
        constexpr GLsizei w = ppu::SheetWidth / 2, h = ppu::SheetHeight / 2;
        pass(p->grainFb, w, h, p->grainProgram, p->sheetTex);
        pass(p->rowsFb, w, h, p->rowsProgram, p->grainTex);
        pass(p->blockFb, w, h, p->reachProgram, p->grainTex, p->rowsTex);
        mark("start");
        pass(p->startFb, 240 + 2 * side_, 160, p->startProgram, p->blockTex, p->sheetTex);
        pass(p->tilesFb, ppu::TileColumns, ppu::TileRows, p->tilesProgram, p->startTex, p->reliefTex);
        glBindTextureUnit(6, p->startTex);
        glBindTextureUnit(3, p->reliefTex);
        glBindTextureUnit(5, p->blockTex);
    }
    glViewport(0, 0, (240 + 2 * side_) * scale_, 160 * scale_);
    glBindTextureUnit(2, p->sheetTex);
    glBindFramebuffer(0x8D40, p->composeFb);
    glBindTextureUnit(0, p->spriteTex);
    glBindTextureUnit(1, p->windowTex);
    if (last_.voxel) {
        // Vertex and fragment stages share GL's texture units; deko3d's do not.
        glBindTextureUnit(7, p->tilesTex);
        const std::pair<const char*, GLuint> kinds[] = {{"v wall", p->wallProgram}, {"v any", p->voxelProgram}, {"v flat layers", p->voxelFlatProgram}, {"v front", p->frontProgram}};
        for (const auto& [name, id] : kinds) {
            if (id == p->voxelFlatProgram && !last_.flatLayers) continue;
            mark(name);
            glUseProgram(id);
            glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, ppu::TileColumns * ppu::TileRows, 0);
        }
        if (last_.screenSprites) {
            mark("screen sprites");
            const uint32_t base = ppu::SpriteBase + (last_.sprites + last_.windowSprites) * 8;
            glNamedBufferSubData(p->uniforms, 8, 4, &base);
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_SRC_ALPHA);
            glUseProgram(p->finalProgram);
            glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, last_.screenSprites, 0);
            glDisable(GL_BLEND);
        }
        return;
    }
    mark("compose");
    glUseProgram(last_.layers ? p->flatProgram : p->composeProgram);
    glDrawArraysInstancedBaseInstance(GL_TRIANGLES, 0, 3, 1, 0);
}

const std::vector<uint32_t>& GlPpu::draw(const DozerVideo& video, const Scene* scene, float remaining) {
    render(video, scene, remaining);
    glGetTextureImage(p->colourTex, 0, GL_RGBA, GL_UNSIGNED_BYTE, GLsizei(pixels_.size() * 4), pixels_.data());
    if (const GLenum e = glGetError()) die("error " + std::to_string(e));
    return pixels_;
}

const std::vector<uint32_t>& GlPpu::present(uint32_t w, uint32_t h, bool integer, bool panel, float grid, const ui::Canvas* overlay) {
    const ppu::View v = ppu::place({w, h, (240 + 2 * side_) * scale_, 160 * scale_, scale_, side_, last_.filled, integer, panel, grid});
    GLuint texture, fb;
    glCreateTextures(GL_TEXTURE_2D, 1, &texture);
    glTextureStorage2D(texture, 1, 0x8058, w, h);
    glCreateFramebuffers(1, &fb);
    glNamedFramebufferTexture(fb, 0x8CE0, texture, 0);
    const GLfloat black[4] = {0, 0, 0, 1};
    glClearNamedFramebufferfv(fb, 0x1800, 0, black);
    glBindFramebuffer(0x8D40, fb);
    glViewport(v.x, v.y, v.w, v.h);
    glNamedBufferSubData(p->outputs, 0, sizeof v.output, &v.output);
    glBindBufferBase(0x8A11, 0, p->outputs);
    glBindTextureUnit(0, p->colourTex);
    glBindSampler(0, p->sampler);
    mark("present");
    glUseProgram(p->presentProgram);
    glDrawArraysInstancedBaseInstance(GL_TRIANGLES, 0, 3, 1, 0);
    glBindSampler(0, 0);
    mark(nullptr);
    if (overlay && !overlay->quads().empty()) {
        const float target[4] = {float(ui::Width), float(ui::Height), float(ui::PaletteOffset / 4), float(ui::AtlasOffset / 4)};
        glNamedBufferSubData(p->outputs, 0, sizeof target, target);
        glNamedBufferSubData(p->uiStorage, 0, GLsizeiptr(overlay->quads().size() * sizeof(ui::Quad)), overlay->quads().data());
        glNamedBufferSubData(p->uiStorage, ui::PaletteOffset, GLsizeiptr(ui::Canvas::DataBytes), overlay->data());
        glBindBufferBase(0x90D2, 0, p->uiStorage);
        glViewport(0, 0, w, h);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(p->uiProgram);
        glDrawArraysInstancedBaseInstance(GL_TRIANGLE_STRIP, 0, 4, GLsizei(overlay->quads().size()), 0);
        glDisable(GL_BLEND);
    }
    screen_.resize(size_t(w) * h);
    glGetTextureImage(texture, 0, GL_RGBA, GL_UNSIGNED_BYTE, GLsizei(screen_.size() * 4), screen_.data());
    glDeleteTextures(1, &texture);
    if (const GLenum e = glGetError()) die("present error " + std::to_string(e));
    return screen_;
}

void GlPpu::use() { wglMakeCurrent(p->dc, p->rc); }

void GlPpu::mark(const char* name) {
    if (!timing_) return;
    if (!marks_.empty() && marks_.back().first) glEndQuery(0x88BF);
    else if (!name) return;
    GLuint q = 0;
    if (name) glFinish(), glGenQueries(1, &q), glBeginQuery(0x88BF, q);
    marks_.push_back({name, q});
}

double GlPpu::time(const DozerVideo& video, const Scene* scene, float remaining) {
    double best = 0;
    timing_ = true;
    for (int i = 0; i < 6; ++i) {
        marks_.clear();
        render(video, scene, remaining);
        present(scale_ > 4 ? 1920 : 1280, scale_ > 4 ? 1080 : 720, false, false, 0);
        mark(nullptr);
        std::vector<std::pair<const char*, double>> now;
        for (const auto& [name, q] : marks_) {
            if (!name) continue;
            uint64_t ns = 0;
            glGetQueryObjectui64v(q, 0x8866, &ns);
            now.push_back({name, double(ns) / 1e6});
        }
        // Each pass at its best: other programs and the clock disturb single ones.
        if (!i) passes = now;
        best = 0;
        for (size_t k = 0; k < now.size(); ++k) passes[k].second = std::min(passes[k].second, now[k].second), best += passes[k].second;
    }
    timing_ = false;
    return best;
}

std::string GlPpu::kinds() {
    std::vector<uint8_t> k(ppu::TileColumns * ppu::TileRows), st((240 + 2 * side_) * 160 + 64), rel(st.size());
    glPixelStorei(0x0D05, 1);
    glGetTextureImage(p->tilesTex, 0, 0x8D94, GL_UNSIGNED_BYTE, GLsizei(k.size()), k.data());
    std::string out = "flags " + std::to_string(p->cpuUniforms.back[3]);
    uint32_t n[4] = {}, windows = 0;
    for (uint8_t v : k) ++n[v & 3];
    for (const auto& l : p->cpuUniforms.lines) windows += (l.dispcnt & 0xE000) != 0;
    out += " any " + std::to_string(n[0]) + " front " + std::to_string(n[1]) + " wall " + std::to_string(n[2]) + " pane " + std::to_string(n[3]) + " windowed lines " + std::to_string(windows);
    for (uint32_t y = 0; y < ppu::TileRows; ++y) {
        out += "\n  ";
        for (uint32_t x = 0; x < ppu::TileColumns; ++x) out += ".#-P"[k[y * ppu::TileColumns + x] & 3];
    }
    return out;
}
