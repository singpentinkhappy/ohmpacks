#pragma once
// Small real-time safe DSP blocks: no allocation, no locks, no I/O.

#include <atomic>
#include <cmath>

namespace ohm {

// One-pole parameter smoother: prevents clicks when a fader moves.
class Smoother {
public:
    void prepare(double sampleRate, double timeMs = 20.0) noexcept
    {
        coeff_ = static_cast<float>(std::exp(-1.0 / (0.001 * timeMs * sampleRate)));
    }
    void setTarget(float v) noexcept { target_ = v; }
    void snap(float v) noexcept { target_ = current_ = v; }
    float next() noexcept { current_ = target_ + coeff_ * (current_ - target_); return current_; }
    float current() const noexcept { return current_; }
private:
    float coeff_ = 0.0f, target_ = 0.0f, current_ = 0.0f;
};

// Phase-accumulating sine oscillator.
class SineOsc {
public:
    void prepare(double sampleRate) noexcept { sr_ = sampleRate; }
    void setFrequency(double hz) noexcept { inc_ = hz / sr_; }
    float next() noexcept
    {
        const float s = static_cast<float>(std::sin(6.283185307179586 * phase_));
        phase_ += inc_;
        if (phase_ >= 1.0) phase_ -= 1.0;
        return s;
    }
private:
    double sr_ = 48000.0, inc_ = 0.0, phase_ = 0.0;
};

// Peak meter written on the audio thread and read by the UI thread.
class PeakMeter {
public:
    void prepare(double sampleRate, double releaseMs = 300.0) noexcept
    {
        release_ = static_cast<float>(std::exp(-1.0 / (0.001 * releaseMs * sampleRate)));
    }
    void push(float sample) noexcept
    {
        const float a = std::fabs(sample);
        env_ = a > env_ ? a : env_ * release_;
    }
    void publish() noexcept { shared_.store(env_, std::memory_order_relaxed); }
    float read() const noexcept { return shared_.load(std::memory_order_relaxed); }
    static float toDb(float v) noexcept { return v > 1.0e-6f ? 20.0f * std::log10(v) : -120.0f; }
private:
    float env_ = 0.0f, release_ = 0.99f;
    std::atomic<float> shared_{0.0f};
};

} // namespace ohm
