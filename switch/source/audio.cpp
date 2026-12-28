#include "audio.hpp"
#include "app.hpp"
#include <algorithm>
#include <cstring>

bool Audio::init() {
    if (R_FAILED(audoutInitialize())) return false;
    if (R_FAILED(audoutStartAudioOut())) {
        audoutExit();
        return false;
    }
    running_ = true;
    if (R_FAILED(threadCreate(&thread_, entry, this, nullptr, 0x8000, 0x2B, -2)) || R_FAILED(threadStart(&thread_))) {
        running_ = false;
        audoutStopAudioOut();
        audoutExit();
        return false;
    }
    return true;
}

void Audio::exit() {
    if (!running_.exchange(false)) return;
    threadWaitForExit(&thread_);
    threadClose(&thread_);
    audoutStopAudioOut();
    audoutExit();
}

void Audio::push(const int16_t* samples, size_t frames) {
    if (!running_) return;
    const uint32_t w = write_.load(std::memory_order_relaxed), used = w - read_.load(std::memory_order_acquire);
    level_ += (double(used) - level_) * 0.02;
    // 280896 cycles per frame at 60 frames per second instead of 59.73.
    constexpr double base = 65536.0 * 280896.0 * 60.0 / 16777216.0 / 48000.0;
    const double step = base * (1.0 + std::clamp((level_ - Target) / Target * 0.005, -0.005, 0.005));
    static int16_t out[4096 * 2];
    while (frames) {
        const size_t part = std::min<size_t>(frames, 4096);
        const size_t made = resampler_.process(samples, part, step, out, 4096);
        uint32_t at = write_.load(std::memory_order_relaxed);
        const uint32_t room = Ring - (at - read_.load(std::memory_order_acquire));
        const uint32_t n = uint32_t(std::min<size_t>(made, room));
        for (uint32_t i = 0; i < n; ++i) std::memcpy(ring_ + (at + i) % Ring * 2, out + i * 2, 4);
        write_.store(at + n, std::memory_order_release);
        samples += part * 2;
        frames -= part;
    }
}

void Audio::run() {
    int16_t last[2] = {};
    bool primed = false;
    const auto fill = [&](AudioOutBuffer* b) {
        int16_t* out = static_cast<int16_t*>(b->buffer);
        const uint32_t r = read_.load(std::memory_order_relaxed), have = write_.load(std::memory_order_acquire) - r;
        if (!primed && have >= Target) primed = true;
        const uint32_t n = primed ? std::min(have, Chunk) : 0;
        for (uint32_t i = 0; i < n; ++i) std::memcpy(out + i * 2, ring_ + (r + i) % Ring * 2, 4);
        read_.store(r + n, std::memory_order_release);
        if (n) std::memcpy(last, out + (n - 1) * 2, 4);
        for (uint32_t i = n; i < Chunk; ++i)   // fade instead of clicking
            for (int c = 0; c < 2; ++c) out[i * 2 + c] = last[c] = int16_t(last[c] * 31 / 32);
        if (primed && n < Chunk) {
            ++underruns;
            primed = false;
        }
        armDCacheFlush(out, Chunk * 4);
        audoutAppendAudioOutBuffer(b);
    };
    for (uint32_t i = 0; i < Buffers; ++i) {
        buffers_[i].buffer = memory_[i];
        buffers_[i].buffer_size = 0x1000;
        buffers_[i].data_size = Chunk * 4;
        fill(&buffers_[i]);
    }
    while (running_) {
        AudioOutBuffer* released = nullptr;
        u32 count = 0;
        if (R_FAILED(audoutWaitPlayFinish(&released, &count, 100'000'000ull))) continue;
        while (released && count) {
            fill(released);
            released = nullptr;
            if (R_FAILED(audoutGetReleasedAudioOutBuffer(&released, &count))) break;
        }
    }
}
