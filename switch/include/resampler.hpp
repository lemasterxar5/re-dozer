// 65536 Hz machine audio to 48 kHz with a windowed-sinc filter.
#pragma once
#include <cstddef>
#include <cstdint>

class Resampler {
public:
    static constexpr int Taps = 32, Phases = 128;
    Resampler();
    // Consumes all `frames` stereo inputs; writes at most `room` stereo outputs
    // and returns how many. `step` is input frames per output frame.
    size_t process(const int16_t* in, size_t frames, double step, int16_t* out, size_t room);

private:
    float filter_[Phases + 1][Taps];
    float history_[2][Taps * 2] = {};   // written twice so a window is contiguous
    int head_ = 0;
    double position_ = 0;               // of the next output, relative to the newest input
};
