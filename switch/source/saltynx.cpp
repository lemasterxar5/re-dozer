#include "saltynx.hpp"
#include "app.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <switch.h>

// SaltyNX does not inject NX-FPS into homebrew, and NX-FPS would not see deko3d's
// presents anyway, so the port publishes the same blocks itself.
// Overlays find a block in the page by its magic, and take the game as running
// when pluginActive is true again within 100 ms of them clearing it.
namespace saltynx {
namespace {
struct __attribute__((packed)) FpsBlock {
    uint32_t magic;
    uint8_t fps;
    float average;
    bool active;
    uint8_t locked, mode, zeroSync, patched, api;
    uint32_t ticks[10];
    uint8_t buffers, setBuffers, activeBuffers, setActiveBuffers, displaySync;
    struct __attribute__((packed)) { uint16_t width, height, calls; } render[8], viewport[8];
    bool forceOriginalRefresh, dontForce60Docked, forceSuspend;
    uint8_t refresh;
    float readSpeed;
    uint8_t lockedDocked;
    uint64_t frames;
    int8_t expectedBuffers;
};
static_assert(offsetof(FpsBlock, ticks) == 15 && offsetof(FpsBlock, render) == 60 && offsetof(FpsBlock, frames) == 165 && sizeof(FpsBlock) == 174);
struct __attribute__((packed)) ModeBlock {
    uint32_t magic;
    bool docked, original, active;
    uint8_t resolution;
    bool used;
};
static_assert(sizeof(ModeBlock) == 9);
constexpr uint32_t FpsMagic = 0x465053, ModeMagic = 0x5452584E;
constexpr uint64_t PageBytes = 0x1000, FpsReserve = 310, ModeReserve = 12;

SharedMemory page;
uint8_t* base = nullptr;
volatile FpsBlock* fps = nullptr;               // the thread's, once it runs
std::atomic<volatile ModeBlock*> mode{nullptr};
Thread thread;
bool threaded = false;
UEvent quit;

// Written by the main loop.
std::atomic<uint64_t> frames{0}, last{0};
std::array<std::atomic<uint32_t>, 10> times{};
std::atomic<uint32_t> size{0};

template <class Block> volatile Block* find(uint32_t magic) {
    for (size_t at = 0; base && at + sizeof(Block) <= PageBytes; at += 4) {
        uint32_t value;
        std::memcpy(&value, base + at, 4);
        if (value == magic) return reinterpret_cast<volatile Block*>(base + at);
    }
    return nullptr;
}

template <class Block> volatile Block* reserve(Service& service, uint64_t bytes) {
    uint64_t at = ~0ull;
    if (R_FAILED(serviceDispatchInOut(&service, 6, bytes, at, .in_send_pid = true)) || at > PageBytes - bytes || at % 4) return nullptr;
    std::memset(base + at, 0, bytes);
    return reinterpret_cast<volatile Block*>(base + at);
}

// Connecting to the port fails when the process has used all its sessions.
// True: still full, a session has to be given back first.
bool sessionsFull() {
    u64 raw = 0;
    if (R_FAILED(svcGetInfo(&raw, InfoType_ResourceLimit, INVALID_HANDLE, 0)) || !raw) return false;
    const Handle limit = Handle(raw);
    s64 used = 0, most = 0;
    bool full = R_SUCCEEDED(svcGetResourceLimitCurrentValue(&used, limit, LimitableResource_Sessions)) &&
                R_SUCCEEDED(svcGetResourceLimitLimitValue(&most, limit, LimitableResource_Sessions)) && used >= most;
    if (full && envIsSyscallHinted(0x7E) && R_SUCCEEDED(svcSetResourceLimitLimitValue(limit, LimitableResource_Sessions, most + 4))) full = false;
    svcCloseHandle(limit);
    return full;
}

void attach(bool early) {
    const bool lend = sessionsFull() && early;
    if (lend) smExit();
    Handle port = INVALID_HANDLE;
    const Result rc = svcConnectToNamedPort(&port, "SaltySD");
    if (R_SUCCEEDED(rc)) {
        Service service{};
        serviceCreate(&service, port);
        if (!base) {
            Handle memory = INVALID_HANDLE;
            if (R_SUCCEEDED(serviceDispatch(&service, 7, .in_send_pid = true, .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = &memory)) && memory != INVALID_HANDLE) {
                shmemLoadRemote(&page, memory, PageBytes, Perm_Rw);
                if (R_SUCCEEDED(shmemMap(&page))) base = static_cast<uint8_t*>(shmemGetAddr(&page));
                else shmemClose(&page);
            }
        }
        if (base && !(fps = find<FpsBlock>(FpsMagic)) && (fps = reserve<FpsBlock>(service, FpsReserve))) {
            fps->refresh = 60;
            fps->magic = FpsMagic;
        }
        if (base && !mode.load()) {
            volatile ModeBlock* m = find<ModeBlock>(ModeMagic);
            if (!m && (m = reserve<ModeBlock>(service, ModeReserve))) {
                m->original = true;
                m->docked = appletGetOperationMode() == AppletOperationMode_Console;
                m->magic = ModeMagic;
            }
            mode.store(m, std::memory_order_release);
        }
        // The port takes one session at a time: leave it to the overlays.
        const uint64_t zero = 0;
        serviceDispatchIn(&service, 0, zero, .in_send_pid = true);
        svcCloseHandle(port);
    }
    if (lend) smInitialize();
    if (early || fps) app::log("SaltyNX: port %x, page %s, counter %s, mode %s", rc, base ? "yes" : "no", fps ? "yes" : "no", mode.load() ? "yes" : "no");
}

void publish() {
    if (!fps || fps->magic != FpsMagic) return;
    const uint64_t second = armGetSystemTickFreq(), at = last.load(std::memory_order_acquire), now = armGetSystemTick();
    const bool running = at && (now < at || now - at < second);
    uint64_t sum = 0;
    uint32_t count = 0;
    for (const auto& t : times)
        if (const uint32_t v = t.load(std::memory_order_relaxed)) {
            sum += v;
            ++count;
        }
    const float average = running && sum ? float(double(second) * count / double(sum)) : 0.0f;
    const uint32_t rounded = uint32_t(average + 0.5f);
    for (size_t i = 0; i < times.size(); ++i) {
        const uint32_t v = times[i].load(std::memory_order_relaxed);
        fps->ticks[i] = running && v ? v : uint32_t(second / std::max(rounded, 1u));
    }
    fps->fps = uint8_t(std::min(rounded, 255u));
    fps->average = average;
    fps->api = 0;   // none of NVN, EGL, Vulkan
    fps->frames = frames.load(std::memory_order_relaxed);
    const uint32_t s = size.load(std::memory_order_relaxed);
    for (auto* list : {&fps->render[0], &fps->viewport[0]}) {
        for (int i = 1; i < 8; ++i) list[i].calls = 0;
        list[0].width = uint16_t(s >> 16);
        list[0].height = uint16_t(s);
        list[0].calls = uint16_t(std::max(rounded, 1u));
    }
    fps->active = running;
}

void run(void*) {
    // SaltyNX may come up later, or its port be busy with an overlay.
    for (uint32_t n = 1; R_FAILED(waitSingle(waiterForUEvent(&quit), 50'000'000)); ++n) {
        if ((!fps || fps->magic != FpsMagic) && n % 40 == 0 && n <= 40 * 60) attach(false);
        publish();
    }
}
}  // namespace

void start() {
    attach(true);
    ueventCreate(&quit, false);
    threaded = R_SUCCEEDED(threadCreate(&thread, run, nullptr, nullptr, 0x8000, 0x3B, -2));
    if (threaded && R_FAILED(threadStart(&thread))) {
        threadClose(&thread);
        threaded = false;
    }
}

void presented(uint32_t width, uint32_t height) {
    const uint64_t now = armGetSystemTick(), before = last.load(std::memory_order_relaxed);
    const uint64_t n = frames.fetch_add(1, std::memory_order_relaxed);
    if (before && now - before < armGetSystemTickFreq()) times[n % times.size()].store(uint32_t(now - before), std::memory_order_relaxed);
    else for (auto& t : times) t.store(0, std::memory_order_relaxed);   // back from a pause
    size.store(width << 16 | height, std::memory_order_relaxed);
    last.store(now, std::memory_order_release);
}

bool docked(bool real) {
    volatile ModeBlock* m = mode.load(std::memory_order_acquire);
    if (!m || m->magic != ModeMagic) return real;
    m->active = true;
    m->used = true;
    if (!m->original) return m->docked;
    m->docked = real;
    return real;
}

void stop() {
    if (threaded) {
        ueventSignal(&quit);
        threadWaitForExit(&thread);
        threadClose(&thread);
        threaded = false;
    }
    if (fps && fps->magic == FpsMagic) {
        fps->active = false;
        fps->fps = 0;
        fps->average = 0;
    }
    if (volatile ModeBlock* m = mode.exchange(nullptr); m && m->magic == ModeMagic) m->active = false;
    fps = nullptr;
    if (base) shmemClose(&page);
    base = nullptr;
}
}  // namespace saltynx
