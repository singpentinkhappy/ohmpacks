#pragma once
// Loudness in LUFS (ITU-R BS.1770 / EBU R128): K-weighting, momentary (400 ms),
// short-term (3 s) and integrated (gated) loudness.

#include <array>
#include <atomic>
#include <vector>

namespace ohm {

class LoudnessMeter {
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    // Audio thread.
    void push(float left, float right) noexcept;
    // Any thread. -inf (as -200) when silent.
    float momentary() const noexcept { return momentary_.load(std::memory_order_relaxed); }
    float shortTerm() const noexcept { return shortTerm_.load(std::memory_order_relaxed); }

private:
    struct Stage { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0; double run(double x) noexcept; };
    std::array<Stage, 4> k_{}; // shelf + high-pass, per channel
    int blockLen_ = 4800, inBlock_ = 0;
    double acc_ = 0;
    std::array<double, 30> blocks_{}; // last 30 blocks of 100 ms
    int head_ = 0, filled_ = 0;
    std::atomic<float> momentary_{-200.0f}, shortTerm_{-200.0f};
};

// Integrated loudness of a whole stereo buffer (gated, -70 LUFS absolute, -10 LU relative).
double integratedLufs(const std::vector<float>& left, const std::vector<float>& right, double sampleRate);

} // namespace ohm
