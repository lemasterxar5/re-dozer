// How far the game goes on with each displayed picture. The game runs at 60
// frames a second whatever the display does: 60 Hz normally, up to 120 when the
// user's system sets the output to it, or anything between.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

class Pace {
public:
    // Time between this presented picture and the one before, in nanoseconds.
    void presented(uint64_t ns) {
        times_[at_++ % Count] = float(std::min<uint64_t>(ns, 100'000'000));
        if (at_ < Count) return;
        // The middle one: single late pictures say nothing about the display.
        float t[Count];
        std::copy(times_, times_ + Count, t);
        std::nth_element(t, t + Count / 2, t + Count);
        const float hz = 1e9f / std::max(t[Count / 2], 1e6f);
        // Steady at the usual rates; the measure trembles a little.
        const auto near = [&](float rate) { return std::fabs(hz - rate) < rate * 0.03f; };
        hz_ = near(60) ? 60 : near(120) ? 120 : std::clamp(hz, 30.0f, 240.0f);
    }
    // The rate is about to change on purpose: do not wait to measure it.
    void expect(float hz) {
        hz_ = std::clamp(hz, 30.0f, 240.0f);
        std::fill(times_, times_ + Count, 1e9f / hz_);
        at_ = Count;
    }
    // For the next picture: how many game frames to run before it.
    uint32_t steps() {
        time_ += 60.0f / hz_;
        const uint32_t n = uint32_t(std::ceil(time_ - 0.001f));
        time_ -= float(n);
        return n;
    }
    // How much of the last game frame has passed when this picture shows, 0..1].
    float sub() const { return std::clamp(1.0f + time_, 0.0f, 1.0f); }
    uint32_t hertz() const { return uint32_t(std::lround(hz_)); }

private:
    static constexpr uint32_t Count = 31;
    float times_[Count] = {}, hz_ = 60, time_ = 0;   // time_: ahead of the display by -time_ game frames
    uint32_t at_ = 0;
};
