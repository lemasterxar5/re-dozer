#include "pace.hpp"
#include "app.hpp"
#include "audio.hpp"
#include "cheats.hpp"
#include "dozer.h"
#include "files.hpp"
#include "language.hpp"
#include "refresh.hpp"
#include "renderer.hpp"
#include "saltynx.hpp"
#include "save.hpp"
#include "states.hpp"
#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <strings.h>
#include <vector>

namespace app {
std::string folder = "sdmc:/switch/drilldozer/";
namespace {
void append(const char* format, va_list args) {
    static Mutex lock;
    mutexLock(&lock);
    if (FILE* f = std::fopen((folder + "drilldozer.log").c_str(), "a")) {
        std::vfprintf(f, format, args);
        std::fputc('\n', f);
        std::fclose(f);
    }
    mutexUnlock(&lock);
}
}  // namespace
void log(const char* format, ...) {
    va_list args;
    va_start(args, format);
    append(format, args);
    va_end(args);
}
void fatal(const char* format, ...) {
    va_list args;
    va_start(args, format);
    append(format, args);
    va_end(args);
    diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_ShouldNotHappen));
}
}  // namespace app

extern "C" [[noreturn]] void dozer_host_panic(const char* message) { app::fatal("core: %s", message); }

namespace {
// Drill Dozer (Europe), the image the recompiled code was made from.
constexpr size_t RomBytes = 8388608;
constexpr uint8_t RomHash[32] = {0xe6, 0xcc, 0x0b, 0x52, 0x12, 0xab, 0x52, 0xd5, 0x92, 0xb8, 0xee, 0x6a, 0x53, 0x6c, 0x22, 0x87,
                                 0x59, 0xfb, 0xf7, 0x83, 0xc4, 0xda, 0x3b, 0x7b, 0xfe, 0x72, 0x60, 0x99, 0xb2, 0xfc, 0x20, 0xb3};

// GBA keys in KEYINPUT order.
enum : uint16_t { A = 1, B = 2, Select = 4, Start = 8, Right = 16, Left = 32, Up = 64, Down = 128, R = 256, L = 512 };

bool readRom(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.resize(RomBytes);
    const bool whole = std::fread(out.data(), 1, RomBytes, f) == RomBytes && std::fgetc(f) == EOF;
    std::fclose(f);
    uint8_t hash[32];
    if (whole) sha256CalculateHash(hash, out.data(), out.size());
    return whole && !std::memcmp(hash, RomHash, sizeof hash);
}

// Any .gba in the folder that is the right game.
bool findRom(std::vector<uint8_t>& out) {
    DIR* dir = opendir(app::folder.c_str());
    if (!dir) return false;
    bool found = false;
    while (dirent* e = found ? nullptr : readdir(dir)) {
        const std::string name = e->d_name;
        if (name.size() > 4 && !strcasecmp(name.c_str() + name.size() - 4, ".gba")) found = readRom(app::folder + name, out);
    }
    closedir(dir);
    return found;
}

void explainMissingRom(PadState& pad) {
    consoleInit(nullptr);
    std::printf("\n  Drill Dozer\n\n  Falta la ROM original (Europa, 8 MB). / The original ROM (Europe) is missing.\n\n"
                "  Copia tu archivo .gba en / Copy your .gba file to:\n    %s\n\n"
                "  SHA-256 e6cc0b5212ab52d5...b2fc20b3\n\n  + : salir / exit\n", app::folder.c_str());
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
        consoleUpdate(nullptr);
    }
    consoleExit(nullptr);
}

uint16_t readKeys(const PadState& pad) {
    const u64 b = padGetButtons(&pad);
    const HidAnalogStickState s = padGetStickPos(&pad, 0);
    constexpr int dead = 12000;
    uint16_t k = 0;
    if (b & HidNpadButton_A) k |= A;
    if (b & (HidNpadButton_B | HidNpadButton_Y)) k |= B;
    if (b & HidNpadButton_Plus) k |= Start;
    if (b & HidNpadButton_Minus) k |= Select;
    if (b & (HidNpadButton_R | HidNpadButton_ZR)) k |= R;
    if (b & (HidNpadButton_L | HidNpadButton_ZL)) k |= L;
    if ((b & HidNpadButton_Right) || s.x > dead) k |= Right;
    if ((b & HidNpadButton_Left) || s.x < -dead) k |= Left;
    if ((b & HidNpadButton_Up) || s.y > dead) k |= Up;
    if ((b & HidNpadButton_Down) || s.y < -dead) k |= Down;
    // The original pad cannot press opposite directions.
    if ((k & (Left | Right)) == (Left | Right)) k &= ~(Left | Right);
    if ((k & (Up | Down)) == (Up | Down)) k &= ~(Up | Down);
    return k;
}

// The cartridge's motor on the controllers.
class Rumble {
public:
    void init() {
        hidInitializeVibrationDevices(handles_[0], 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
        hidInitializeVibrationDevices(handles_[1], 2, HidNpadIdType_No1, HidNpadStyleTag_NpadFullKey);
        hidInitializeVibrationDevices(handles_[2], 2, HidNpadIdType_No1, HidNpadStyleTag_NpadJoyDual);
    }
    void set(float duty, const PadState& pad) {
        const u32 style = padGetStyleSet(&pad);
        const int target = padIsHandheld(&pad) ? 0 : style & HidNpadStyleTag_NpadFullKey ? 1 : style & HidNpadStyleTag_NpadJoyDual ? 2 : -1;
        const float amount = std::clamp(duty, 0.0f, 1.0f);
        if (target == target_ && amount == amount_) return;
        if (target != target_) send(target_, 0);
        send(target, amount);
        target_ = target;
        amount_ = amount;
    }

private:
    void send(int target, float amount) {
        if (target < 0) return;
        const HidVibrationValue v{amount * 0.55f, 160.0f, amount * 0.25f, 320.0f}, both[2] = {v, v};
        hidSendVibrationValues(handles_[target], both, 2);
    }
    HidVibrationDeviceHandle handles_[3][2]{};
    int target_ = -1;
    float amount_ = 0;
};

// Menu navigation: a held direction repeats.
class Navigator {
public:
    Menu::Input read(const PadState& pad) {
        const u64 down = padGetButtonsDown(&pad), held = padGetButtons(&pad) & Directions;
        repeat_ = held && held == last_ ? repeat_ + 1 : 0;
        last_ = held;
        const u64 b = down | (repeat_ >= 24 && repeat_ % 6 == 0 ? held : 0);
        return {(b & HidNpadButton_AnyUp) != 0, (b & HidNpadButton_AnyDown) != 0, (b & HidNpadButton_AnyLeft) != 0, (b & HidNpadButton_AnyRight) != 0,
                (down & HidNpadButton_A) != 0, (down & HidNpadButton_B) != 0, (down & HidNpadButton_X) != 0,
                (down & (HidNpadButton_L | HidNpadButton_ZL)) != 0, (down & (HidNpadButton_R | HidNpadButton_ZR)) != 0,
                (down & (HidNpadButton_StickL | HidNpadButton_StickR)) != 0};
    }

private:
    static constexpr u64 Directions = HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
    u64 last_ = 0;
    uint32_t repeat_ = 0;
};

// What the console is set to, or English.
language::Id consoleLanguage() {
    u64 code = 0;
    SetLanguage l = SetLanguage_ENUS;
    if (R_SUCCEEDED(setInitialize())) {
        if (R_FAILED(setGetSystemLanguage(&code)) || R_FAILED(setMakeLanguage(code, &l))) l = SetLanguage_ENUS;
        setExit();
    }
    switch (l) {
    case SetLanguage_ES:
    case SetLanguage_ES419: return language::Spanish;
    case SetLanguage_DE: return language::German;
    case SetLanguage_FR:
    case SetLanguage_FRCA: return language::French;
    case SetLanguage_IT: return language::Italian;
    default: return language::English;
    }
}

#ifdef DOZER_REPLAY
// Test builds only: buttons from replay.pad, one u32 per displayed picture.
void replay(PadState& pad) {
    static std::vector<uint8_t> all;
    static size_t at = 0;
    if (!at) files::read(app::folder + "replay.pad", all, 16 << 20);
    uint32_t b = 0;
    if (at + 4 <= all.size()) std::memcpy(&b, all.data() + at, 4);
    at += 4;
    static uint32_t before = 0;
    pad.buttons_old = before;
    pad.buttons_cur = before = b;
}
#endif

struct Timing {
    uint64_t sum = 0, worst = 0;
    uint32_t count = 0;
    void add(uint64_t ticks) {
        sum += ticks;
        worst = std::max(worst, ticks);
        ++count;
    }
    double mean() const { return count ? armTicksToNs(sum) / 1e6 / count : 0; }
    double peak() const { return armTicksToNs(worst) / 1e6; }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc > 0 && argv[0] && std::strncmp(argv[0], "sdmc:/", 6) == 0) app::folder.assign(argv[0], std::strrchr(argv[0], '/') + 1);
    std::remove((app::folder + "drilldozer.log").c_str());
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    std::vector<uint8_t> rom;
    if (!findRom(rom)) {
        app::log("ROM not found in %s", app::folder.c_str());
        explainMissingRom(pad);
        return 0;
    }
    saltynx::start();
    if (R_FAILED(romfsInit())) app::fatal("romfs is missing");
    appletLockExit();   // closing from HOME still lets the save be written
    appletSetMediaPlaybackState(false);

    Dozer* game = dozer_create(rom.data(), rom.size(), dozer_blocks, dozer_blocks_count);
    rom = {};
    app::log("%llu recompiled blocks", static_cast<unsigned long long>(dozer_block_count(game)));

    static Save save;
    save.init(game, app::folder + "drilldozer.sav");
    static Renderer renderer;
    renderer.init();
    static Audio audio;
    if (!audio.init()) app::log("no audio output");
    static Rumble rumble;
    rumble.init();

    static ui::Canvas canvas;
    canvas.load(dozer_rom(game), dozer_rom_len(game));

    Settings settings;
    const std::string settingsPath = app::folder + "drilldozer.cfg";
    if (std::vector<uint8_t> text; files::read(settingsPath, text, 4096)) settings.read({text.begin(), text.end()});
    Settings stored = settings;
    const auto keep = [&] {
        if (settings == stored) return;
        const std::string text = settings.write();
        if (files::write(settingsPath, text.data(), text.size())) stored = settings;
        else app::log("settings not saved");
    };
    static States states;
    states.init(app::folder);
    static Scene scene;
    const language::Id console = consoleLanguage();
    const auto chosen = [&](uint32_t setting) { return setting ? language::Id(setting - 1) : console; };
    if (!language::boot(game, chosen(settings.gameLanguage))) app::log("the language screen did not go away");
    Menu menu;
    menu.speak(chosen(settings.menuLanguage));
    Navigator navigator;
    Pace pace;
    uint64_t shownAt = armGetSystemTick();
    DozerVideo video;
    menu.notify(menu.say("Pulsa L3 o R3 para abrir el menú", "Press L3 or R3 for the menu"));

    static int16_t samples[4096 * 2];
    Timing core, whole;
    uint64_t fallback = 0, late = 0, previous = armGetSystemTick();
    uint32_t minus = 0, loadLines = 0;
    uint16_t ignored = 0;   // buttons that closed the menu, until they are released
    float eyeX = 0, eyeY = 0;
    uint64_t ran = 0, sinceLoad = 0;
    uint32_t interval = 1;
    refresh::start();
    bool running = true;
    while (running && appletMainLoop()) {
        padUpdate(&pad);
#ifdef DOZER_REPLAY
        const uint64_t loopStart = armGetSystemTick();
        replay(pad);
#endif
        const uint16_t keys = readKeys(pad);
        const bool docked = saltynx::docked(appletGetOperationMode() == AppletOperationMode_Console);
        // 120 pictures a second are for the 2D view. The voxel one stays at 60 on
        // such a display, with twice the time and all its resolution.
        const float display = refresh::hertz();
        const uint32_t each = settings.voxel && display >= 100 ? 2 : 1;
        if (each != interval) pace.expect(display / float(interval = each));
        // 60 game frames a second: at 120 Hz one every other picture; below 60, sometimes two.
        const uint32_t steps = pace.steps();

        const uint32_t spoken = settings.gameLanguage;
        if (menu.isOpen()) {
            switch (menu.input(navigator.read(pad), settings, states.slots(), states.canUndo())) {
            case Menu::Action::Save:
                if (states.save(game, menu.slot())) menu.notify(menu.say("Estado guardado", "State saved"));
                else menu.notify(menu.say("No se pudo guardar en la tarjeta SD", "Could not write to the SD card"), true);
                break;
            case Menu::Action::Load:
                if (states.load(game, menu.slot())) {
                    ++ran;   // another picture without a game frame
                    language::set(game, chosen(settings.gameLanguage));
                    scene.cut();
                    menu.close();
                    menu.notify(menu.say("Estado cargado", "State loaded"));
                } else {
                    menu.notify(menu.say("Ese estado está dañado o es de otra versión", "That state is damaged or from another version"), true);
                }
                break;
            case Menu::Action::Undo:
                if (states.undo(game)) {
                    ++ran;   // another picture without a game frame
                    language::set(game, chosen(settings.gameLanguage));
                    scene.cut();
                    menu.close();
                    menu.notify(menu.say("Has vuelto a donde estabas", "Back to where you were"));
                }
                break;
            case Menu::Action::Quit: running = false; break;
            default: break;
            }
            menu.speak(chosen(settings.menuLanguage));
            if (settings.gameLanguage != spoken) language::set(game, chosen(settings.gameLanguage));
            if (!menu.isOpen()) {
                keep();
                ignored = keys;
            }
        } else {
            // Minus held for a second does it too, for controllers without stick buttons.
            minus = padGetButtons(&pad) & HidNpadButton_Minus ? minus + 1 : 0;
            if ((padGetButtonsDown(&pad) & (HidNpadButton_StickL | HidNpadButton_StickR)) || minus == pace.hertz()) {
                menu.open();
                rumble.set(0, pad);
            }
        }

        for (uint32_t i = 0; i < steps && !menu.isOpen(); ++i) {
            ignored &= keys;
            const uint16_t pressed = keys & ~ignored;
            cheats::apply(settings.cheats, dozer_ewram(game), dozer_iwram(game), pressed);
            const uint64_t start = armGetSystemTick();
            DozerStats stats;
            dozer_run_frame(game, pressed, &stats);
            ++ran;
            core.add(armGetSystemTick() - start);
            fallback += stats.fallback_steps;
            dozer_video(game, &video);
            scene.observe(game, video);

            audio.push(samples, dozer_audio(game, samples, 4096));
            rumble.set(dozer_rumble(game), pad);
            save.poll();
        }
        for (uint32_t i = 0; i < steps; ++i) menu.tick();
        canvas.begin();
        if (menu.isOpen()) menu.draw(canvas, settings, states.slots(), states.canUndo(), pace.hertz());
        menu.drawNotice(canvas);
        const float remaining = settings.fluid && !menu.isOpen() ? scene.remaining(pace.sub()) : 0.0f;
#ifdef DOZER_REPLAY
        const uint64_t drawStart = armGetSystemTick();
#endif
        // The right stick turns the voxel view; let go, it comes back.
        const HidAnalogStickState look = padGetStickPos(&pad, 1);
        const auto lean = [&](float& eye, int32_t stick) {
            const float to = std::abs(stick) > 4000 && !menu.isOpen() ? std::clamp(float(stick) / 30000.0f, -1.0f, 1.0f) : 0.0f;
            eye += (to - eye) * std::min(1.0f, 8.0f / float(pace.hertz()));
        };
        lean(eyeX, look.x);
        lean(eyeY, look.y);
        renderer.draw({video, scene, settings, remaining, ran, eyeX, eyeY, 1000.0f * float(each) / (display > 0 ? display : float(pace.hertz())), each, docked, dozer_sleeping(game) != 0, canvas});
#ifdef DOZER_REPLAY
        static Timing frameWork, drawing;
        static uint32_t shown = 0;
        drawing.add(armGetSystemTick() - drawStart);
        frameWork.add(drawStart - loopStart);
        if (++shown % 120 == 0) {
            app::log("[%u] menu %d docked %d: %u Hz, %u steps, core %.2f; work %.2f (worst %.1f) draw+wait %.2f (worst %.1f) ms", shown, menu.isOpen(), docked, pace.hertz(), steps, core.mean(), frameWork.mean(), frameWork.peak(), drawing.mean(), drawing.peak());
            frameWork = drawing = {};
        }
#endif
        // What the voxel view costs here, every half minute, for the log.
        if (++sinceLoad >= 30 * pace.hertz()) {
            const Renderer::Load l = renderer.load();
            if (loadLines < 40) ++loadLines, app::log("GPU %.2f ms mean, %.2f ms worst at %u of %.0f Hz; voxel %d, docked %d, scale %u; sprites %.2f, layers %.2f, shapes %.2f, picture %.2f, display %.2f",
                                                      l.mean, l.worst, pace.hertz(), display, settings.voxel, docked, l.scale, l.parts[0], l.parts[1], l.parts[2], l.parts[3], l.parts[4]);
            sinceLoad = 0;
        }
        pace.presented(armTicksToNs(armGetSystemTick() - shownAt));
        shownAt = armGetSystemTick();
        saltynx::presented(docked ? 1920 : 1280, docked ? 1080 : 720);

        const uint64_t now = armGetSystemTick(), frame = now - previous;
        previous = now;
        if (core.count > 60) {   // the first frames include loading
            whole.add(frame);
            late += armTicksToNs(frame) > 25'000'000;
        }
        if (steps && core.count == 1800) app::log("first 30 s: core %.2f ms mean, %.2f ms worst; %llu late frames", core.mean(), core.peak(), static_cast<unsigned long long>(late));
    }

    rumble.set(0, pad);
    save.exit();
    audio.exit();
    refresh::stop();
    renderer.exit();
    saltynx::stop();
    keep();
    app::log("movement: %u updates, %u cuts, sprites %u matched, %u new; %u level layers rejected; game steps of 1/2/3/4/more frames: %u %u %u %u %u", scene.updates, scene.cuts,
             scene.matched, scene.unmatched, scene.rejected, scene.periods[0], scene.periods[1], scene.periods[2], scene.periods[3], scene.periods[4]);
    app::log("%u frames; core %.2f ms mean, %.2f ms worst; frame %.2f ms mean, %.2f ms worst, %llu late; %llu interpreted instructions; %u audio gaps; %u clipped frames",
             core.count, core.mean(), core.peak(), whole.mean(), whole.peak(), static_cast<unsigned long long>(late),
             static_cast<unsigned long long>(fallback), audio.underruns.load(), renderer.clippedFrames);
    uint32_t missing[64];
    for (size_t i = 0, n = dozer_missing(game, missing, 64); i < n; ++i) app::log("no recompiled block at %08x", missing[i]);
    dozer_destroy(game);
    romfsExit();
    appletUnlockExit();
    return 0;
}
