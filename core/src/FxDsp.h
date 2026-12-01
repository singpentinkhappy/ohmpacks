#pragma once
// DSP building blocks shared by the effect units (internal to ohm_core).

#include "ohm/Effects.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace ohm::fxdsp {

constexpr double kPi = 3.141592653589793;
constexpr double kTwoPi = 6.283185307179586;


struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;
    float run(float x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return static_cast<float>(y);
    }
    void reset() noexcept { z1 = z2 = 0; }
    void set(double nb0, double nb1, double nb2, double a0, double na1, double na2) noexcept
    {
        b0 = nb0 / a0; b1 = nb1 / a0; b2 = nb2 / a0; a1 = na1 / a0; a2 = na2 / a0;
    }
    void lowPass(double sr, double hz, double q = 0.7071) noexcept
    {
        const double w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void highPass(double sr, double hz, double q = 0.7071) noexcept
    {
        const double w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
    }
    void bandPass(double sr, double hz, double q) noexcept
    {
        const double w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set(al, 0, -al, 1 + al, -2 * c, 1 - al);
    }
    void peak(double sr, double hz, double q, double db) noexcept
    {
        const double A = std::pow(10.0, db / 40.0), w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), al = std::sin(w) / (2 * q);
        set(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowShelf(double sr, double hz, double db) noexcept
    {
        const double A = std::pow(10.0, db / 40.0), w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), s = std::sin(w);
        const double al = s / 2 * std::sqrt(2.0), sa = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) - (A - 1) * c + sa), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sa),
            (A + 1) + (A - 1) * c + sa, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sa);
    }
    void highShelf(double sr, double hz, double db) noexcept
    {
        const double A = std::pow(10.0, db / 40.0), w = kTwoPi * std::min(hz, sr * 0.49) / sr, c = std::cos(w), s = std::sin(w);
        const double al = s / 2 * std::sqrt(2.0), sa = 2 * std::sqrt(A) * al;
        set(A * ((A + 1) + (A - 1) * c + sa), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sa),
            (A + 1) - (A - 1) * c + sa, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sa);
    }
};

// One-pole low-pass for smoothing and tone.
struct OnePole {
    float a = 0, z = 0;
    void setHz(double sr, double hz) noexcept { a = static_cast<float>(std::exp(-kTwoPi * hz / sr)); }
    float run(float x) noexcept { z = x + a * (z - x); return z; }
};

// 2x oversampling around a waveshaper, against aliasing.
struct Oversampler {
    Biquad up1, up2, dn1, dn2;
    void prepare(double sr) noexcept
    {
        const double osr = 2 * sr, fc = 0.45 * sr;
        up1.lowPass(osr, fc, 0.5412); up2.lowPass(osr, fc, 1.3066); // 4th-order Butterworth
        dn1.lowPass(osr, fc, 0.5412); dn2.lowPass(osr, fc, 1.3066);
    }
    template <typename F> float run(float x, F&& shape) noexcept
    {
        const float a = up2.run(up1.run(2.0f * x)), b = up2.run(up1.run(0.0f));
        dn2.run(dn1.run(shape(a)));
        return dn2.run(dn1.run(shape(b)));
    }
    void reset() noexcept { up1.reset(); up2.reset(); dn1.reset(); dn2.reset(); }
};

// Fractional delay line.
struct DelayLine {
    std::vector<float> buf;
    size_t w = 0;
    void prepare(size_t size) { buf.assign(size + 4, 0.0f); w = 0; }
    void push(float x) noexcept { buf[w] = x; w = (w + 1) % buf.size(); }
    float read(double delay) const noexcept // samples ago (>= 1)
    {
        delay = std::clamp(delay, 1.0, static_cast<double>(buf.size() - 3));
        const double pos = static_cast<double>(w) - delay + static_cast<double>(buf.size());
        const size_t i = static_cast<size_t>(pos) % buf.size();
        const float f = static_cast<float>(pos - std::floor(pos));
        const float a = buf[i], b = buf[(i + 1) % buf.size()];
        return a + f * (b - a);
    }
    void clear() noexcept { std::fill(buf.begin(), buf.end(), 0.0f); }
};

inline float dbToGain(float db) noexcept { return std::pow(10.0f, db / 20.0f); }

// Values that only change when a knob moves: recompute filters only then.
struct Watch {
    std::array<float, kMaxFxParams> last{};
    bool first = true;
    bool changed(const FxUnit& u) noexcept
    {
        bool c = first;
        for (size_t i = 0; i < last.size(); ++i) {
            const float v = u.param(static_cast<int>(i)); // includes modulation
            if (std::fabs(v - last[i]) > 1e-7f) { c = true; last[i] = v; }
        }
        first = false;
        return c;
    }
};

// The mixing and mastering effects (MixEffects.cpp); null for other ids.
std::unique_ptr<FxUnit> makeMixUnit(std::string_view id);
std::unique_ptr<FxUnit> makeIrUnit(std::string_view id); // IrEffects.cpp

} // namespace ohm::fxdsp
