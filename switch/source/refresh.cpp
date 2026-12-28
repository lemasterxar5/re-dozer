#include "refresh.hpp"
#include "app.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <switch.h>

// libnx's default window, made here with the same calls: only its display gives
// the refresh event, and a second one cannot be opened on the console.
// Defining the three functions leaves libnx's own out of the program.
namespace {
ViDisplay display;
ViLayer layer;
NWindow window;
}  // namespace

extern "C" {
NWindow* nwindowGetDefault(void) { return &window; }

void __nx_win_init(void) {
    if (R_SUCCEEDED(viInitialize(ViServiceType_Default))) {
        if (R_SUCCEEDED(viOpenDefaultDisplay(&display))) {
            if (R_SUCCEEDED(viCreateLayer(&display, &layer))) {
                if (R_SUCCEEDED(viSetLayerScalingMode(&layer, ViScalingMode_FitToLayer)) && R_SUCCEEDED(nwindowCreateFromLayer(&window, &layer))) {
                    nwindowSetDimensions(&window, 1280, 720);
                    return;
                }
                viCloseLayer(&layer);
            }
            viCloseDisplay(&display);
        }
        viExit();
    }
    diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_BadGfxInit));
}

void __nx_win_exit(void) {
    nwindowClose(&window);
    viCloseLayer(&layer);
    viCloseDisplay(&display);
    viExit();
}
}

namespace refresh {
namespace {
Thread thread;
Event event;
bool threaded = false;
std::atomic<bool> running{false};
std::atomic<float> rate{0};

void run(void*) {
    constexpr uint32_t Count = 15;
    float times[Count];
    uint32_t at = 0;
    uint64_t last = 0;
    while (running) {
        if (R_FAILED(eventWait(&event, 100'000'000))) {   // asleep
            last = 0;
            svcSleepThread(1'000'000);
            continue;
        }
        eventClear(&event);
        const uint64_t now = armGetSystemTick(), gap = armTicksToNs(now - last);
        if (last && gap < 3'000'000) {   // the event did not clear: do not spin
            svcSleepThread(1'000'000);
            continue;
        }
        if (last) times[at++ % Count] = float(gap);
        last = now;
        if (at < Count) continue;
        // The middle one: a wake-up that came late says nothing.
        float t[Count];
        std::copy(times, times + Count, t);
        std::nth_element(t, t + Count / 2, t + Count);
        const float hz = 1e9f / t[Count / 2];
        const auto near = [&](float r) { return std::fabs(hz - r) < r * 0.03f; };
        rate = near(60) ? 60 : near(120) ? 120 : std::clamp(hz, 30.0f, 240.0f);
    }
}
}  // namespace

void start() {
    if (R_FAILED(viGetDisplayVsyncEvent(&display, &event))) {
        app::log("no refresh event from the display");
        return;
    }
    running = true;
    // Away from the game's core when there is another.
    threaded = R_SUCCEEDED(threadCreate(&thread, run, nullptr, nullptr, 0x4000, 0x2B, 2)) || R_SUCCEEDED(threadCreate(&thread, run, nullptr, nullptr, 0x4000, 0x2B, -2));
    if (threaded && R_FAILED(threadStart(&thread))) {
        threadClose(&thread);
        threaded = false;
    }
    if (!threaded) {
        running = false;
        eventClose(&event);
    }
}

void stop() {
    if (!threaded) return;
    running = false;
    threadWaitForExit(&thread);
    threadClose(&thread);
    eventClose(&event);
    threaded = false;
}

float hertz() { return rate; }
}  // namespace refresh
