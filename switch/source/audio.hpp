#pragma once
#include "resampler.hpp"
#include <switch.h>
#include <atomic>

// Sound output. The picture is locked to the display, so the pitch follows it
// by a fraction of a percent to keep the queue at a constant level.
class Audio {
public:
    bool init();
    void exit();
    void push(const int16_t* samples, size_t frames);   // 65536 Hz stereo
    std::atomic<uint32_t> underruns{0};

private:
    static constexpr uint32_t Ring = 16384, Chunk = 480, Buffers = 4, Target = 1600;
    static void entry(void* self) { static_cast<Audio*>(self)->run(); }
    void run();
    Resampler resampler_;
    Thread thread_{};
    std::atomic<bool> running_{false};
    std::atomic<uint32_t> read_{0}, write_{0};
    double level_ = Target;
    int16_t ring_[Ring * 2];
    alignas(0x1000) uint8_t memory_[Buffers][0x1000];
    AudioOutBuffer buffers_[Buffers]{};
};
