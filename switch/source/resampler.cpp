#include "resampler.hpp"
#include <algorithm>
#include <cmath>

Resampler::Resampler() {
    constexpr double pi = 3.14159265358979323846;
    constexpr double cutoff = 2.0 * 21000.0 / 65536.0;   // below the 48 kHz Nyquist
    for (int p = 0; p <= Phases; ++p) {
        double sum = 0;
        for (int i = 0; i < Taps; ++i) {
            const double x = i - (Taps / 2 - 1) - double(p) / Phases, a = pi * x * cutoff;
            const double sinc = std::fabs(x) < 1e-9 ? 1.0 : std::sin(a) / a;
            const double w = std::clamp(x / (Taps / 2), -1.0, 1.0);
            const double window = 0.42 + 0.5 * std::cos(pi * w) + 0.08 * std::cos(2 * pi * w);
            filter_[p][i] = float(sinc * window);
            sum += sinc * window;
        }
        for (int i = 0; i < Taps; ++i) filter_[p][i] = float(filter_[p][i] / sum);
    }
}

size_t Resampler::process(const int16_t* in, size_t frames, double step, int16_t* out, size_t room) {
    size_t made = 0;
    for (size_t n = 0; n < frames; ++n) {
        for (int c = 0; c < 2; ++c) history_[c][head_] = history_[c][head_ + Taps] = in[n * 2 + c];
        head_ = (head_ + 1) % Taps;
        for (; position_ < 1.0; position_ += step) {
            if (made == room) continue;
            const double at = position_ * Phases;
            const int phase = int(at);
            const float mix = float(at - phase);
            const float *f0 = filter_[phase], *f1 = filter_[phase + 1];
            for (int c = 0; c < 2; ++c) {
                const float* h = history_[c] + head_;
                float s = 0;
                for (int i = 0; i < Taps; ++i) s += h[i] * (f0[i] + (f1[i] - f0[i]) * mix);
                // The machine mixes to half of the 16-bit range.
                out[made * 2 + c] = int16_t(std::lrint(std::clamp(s * 2.0f, -32768.0f, 32767.0f)));
            }
            ++made;
        }
        position_ -= 1.0;
    }
    return made;
}
