#include "ohm/Loudness.h"

#include <algorithm>
#include <cmath>

namespace ohm {

namespace {
// K-weighting for any sample rate (the same design libebur128 uses).
void kWeighting(double sr, double shelf[5], double hp[5])
{
    constexpr double kPi = 3.141592653589793;
    double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
    double K = std::tan(kPi * f0 / sr);
    const double Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
    double a0 = 1.0 + K / Q + K * K;
    shelf[0] = (Vh + Vb * K / Q + K * K) / a0;
    shelf[1] = 2.0 * (K * K - Vh) / a0;
    shelf[2] = (Vh - Vb * K / Q + K * K) / a0;
    shelf[3] = 2.0 * (K * K - 1.0) / a0;
    shelf[4] = (1.0 - K / Q + K * K) / a0;
    f0 = 38.13547087602444; Q = 0.5003270373238773;
    K = std::tan(kPi * f0 / sr);
    a0 = 1.0 + K / Q + K * K;
    hp[0] = 1.0; hp[1] = -2.0; hp[2] = 1.0;
    hp[3] = 2.0 * (K * K - 1.0) / a0;
    hp[4] = (1.0 - K / Q + K * K) / a0;
}

double toLufs(double meanSquare) { return meanSquare > 1e-20 ? -0.691 + 10.0 * std::log10(meanSquare) : -200.0; }
} // namespace

double LoudnessMeter::Stage::run(double x) noexcept
{
    const double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
}

void LoudnessMeter::prepare(double sampleRate)
{
    double shelf[5], hp[5];
    kWeighting(sampleRate, shelf, hp);
    for (int c = 0; c < 2; ++c) {
        auto& s = k_[static_cast<size_t>(c * 2)];
        auto& h = k_[static_cast<size_t>(c * 2 + 1)];
        s.b0 = shelf[0]; s.b1 = shelf[1]; s.b2 = shelf[2]; s.a1 = shelf[3]; s.a2 = shelf[4];
        h.b0 = hp[0]; h.b1 = hp[1]; h.b2 = hp[2]; h.a1 = hp[3]; h.a2 = hp[4];
    }
    blockLen_ = std::max(1, static_cast<int>(sampleRate * 0.1));
    reset();
}

void LoudnessMeter::reset() noexcept
{
    for (auto& s : k_) s.z1 = s.z2 = 0;
    inBlock_ = 0; acc_ = 0; head_ = 0; filled_ = 0;
    blocks_.fill(0.0);
    momentary_.store(-200.0f); shortTerm_.store(-200.0f);
}

void LoudnessMeter::push(float left, float right) noexcept
{
    const double l = k_[1].run(k_[0].run(left)), r = k_[3].run(k_[2].run(right));
    acc_ += l * l + r * r;
    if (++inBlock_ < blockLen_) return;
    blocks_[static_cast<size_t>(head_)] = acc_ / blockLen_;
    head_ = (head_ + 1) % static_cast<int>(blocks_.size());
    filled_ = std::min(filled_ + 1, static_cast<int>(blocks_.size()));
    acc_ = 0; inBlock_ = 0;
    auto mean = [&](int count) {
        double s = 0;
        const int c = std::min(count, filled_);
        for (int i = 1; i <= c; ++i) s += blocks_[static_cast<size_t>((head_ - i + 30) % 30)];
        return c > 0 ? s / count : 0.0;
    };
    momentary_.store(static_cast<float>(toLufs(mean(4))), std::memory_order_relaxed);
    shortTerm_.store(static_cast<float>(toLufs(mean(30))), std::memory_order_relaxed);
}

double integratedLufs(const std::vector<float>& left, const std::vector<float>& right, double sampleRate)
{
    // 100 ms blocks of K-weighted power, then 400 ms windows with 75 % overlap.
    double shelf[5], hp[5];
    kWeighting(sampleRate, shelf, hp);
    struct S { double b0, b1, b2, a1, a2, z1 = 0, z2 = 0; double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; } };
    S f[4] = {{shelf[0], shelf[1], shelf[2], shelf[3], shelf[4]}, {hp[0], hp[1], hp[2], hp[3], hp[4]},
              {shelf[0], shelf[1], shelf[2], shelf[3], shelf[4]}, {hp[0], hp[1], hp[2], hp[3], hp[4]}};
    const size_t block = std::max<size_t>(1, static_cast<size_t>(sampleRate * 0.1));
    std::vector<double> sub;
    double acc = 0;
    const bool stereo = right.size() == left.size();
    for (size_t i = 0; i < left.size(); ++i) {
        const double l = f[1].run(f[0].run(left[i]));
        const double r = stereo ? f[3].run(f[2].run(right[i])) : l;
        acc += l * l + r * r;
        if ((i + 1) % block == 0) { sub.push_back(acc / static_cast<double>(block)); acc = 0; }
    }
    std::vector<double> windows;
    for (size_t i = 3; i < sub.size(); ++i) windows.push_back((sub[i] + sub[i - 1] + sub[i - 2] + sub[i - 3]) / 4.0);
    auto gatedMean = [&](double gate) {
        double s = 0; size_t n = 0;
        for (double w : windows) if (toLufs(w) > gate) { s += w; ++n; }
        return n ? s / static_cast<double>(n) : 0.0;
    };
    const double abs = gatedMean(-70.0);
    if (abs <= 0) return -200.0;
    return toLufs(gatedMean(toLufs(abs) - 10.0));
}

} // namespace ohm
