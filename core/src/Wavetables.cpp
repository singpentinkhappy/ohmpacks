// Built-in wavetables. Every frame is defined by its harmonic spectrum and stored
// once per octave band with the harmonics that would alias removed (mip levels),
// so any pitch plays clean. Built with an inverse FFT the first time they are used.

#include "ohm/Instruments.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>

namespace ohm {

namespace {
constexpr double kPi = 3.141592653589793;
using Cx = std::complex<double>;

void fft(std::vector<Cx>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2 * kPi / static_cast<double>(len) * (inverse ? 1 : -1);
        const Cx wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            Cx w(1);
            for (size_t j = 0; j < len / 2; ++j) {
                const Cx u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// Spectrum of one frame: coefficient of harmonic k (1-based) as sine (imag) and cosine (real) parts.
using Spectrum = std::function<Cx(int k)>;

Cx sine(int k) { return k == 1 ? Cx(0, 1) : Cx(0); }
Cx triangle(int k) { return (k % 2) ? Cx(0, 8.0 / (kPi * kPi) * (((k - 1) / 2) % 2 ? -1.0 : 1.0) / (k * k)) : Cx(0); }
Cx sawtooth(int k) { return Cx(0, 2.0 / (kPi * k) * ((k % 2) ? 1.0 : -1.0)); }
Cx square(int k) { return (k % 2) ? Cx(0, 4.0 / (kPi * k)) : Cx(0); }
Cx pulse(int k) { const double d = 0.125; return Cx(2.0 / (kPi * k) * std::sin(2 * kPi * k * d), 2.0 / (kPi * k) * (1 - std::cos(2 * kPi * k * d))); }

// Vowel formants (Hz) placed on harmonics of a 130 Hz voice.
Cx vowel(int k, double f1, double f2, double f3)
{
    const double hz = 130.0 * k;
    auto peak = [&](double f, double g) { const double x = std::log2(hz / f) / 0.18; return g * std::exp(-x * x); };
    const double gain = 0.08 + peak(f1, 1.0) + peak(f2, 0.6) + peak(f3, 0.3);
    return sawtooth(k) * gain;
}

Cx digital(int k, double centre, bool oddOnly)
{
    if (oddOnly && k % 2 == 0) return Cx(0);
    const double x = (k - centre) / (1.5 + centre * 0.12);
    return Cx(0, (1.0 / k) * (0.6 + 5.0 * std::exp(-x * x)));
}

Wavetables build()
{
    Wavetables w;
    using W = Wavetables;
    w.data.assign(static_cast<size_t>(W::kTables) * W::kFrames * W::kLevels * (W::kLen + 1), 0.0f);
    auto mix = [](Spectrum a, Spectrum b, double t) -> Spectrum { return [=](int k) { return a(k) * (1 - t) + b(k) * t; }; };
    const struct { double f1, f2, f3; } vowels[] = {
        {800, 1150, 2900}, {650, 1600, 2700}, {400, 2000, 2600}, {280, 2250, 2900},
        {350, 1300, 2500}, {450, 800, 2830}, {325, 700, 2530}, {300, 600, 2400}};
    for (int t = 0; t < W::kTables; ++t)
        for (int f = 0; f < W::kFrames; ++f) {
            Spectrum sp;
            if (t == 0) {
                const Spectrum keys[] = {sine, mix(sine, triangle, 0.5), triangle, mix(triangle, sawtooth, 0.5),
                                         sawtooth, mix(sawtooth, square, 0.5), square, pulse};
                sp = keys[f];
            } else if (t == 1) {
                const auto v = vowels[f];
                sp = [v](int k) { return vowel(k, v.f1, v.f2, v.f3); };
            } else {
                const double centre = 2.0 + 46.0 * f / (W::kFrames - 1);
                const bool odd = f >= W::kFrames / 2;
                sp = [centre, odd](int k) { return digital(k, centre, odd); };
            }
            float norm = 0;
            for (int l = 0; l < W::kLevels; ++l) {
                const int maxH = 512 >> l;
                std::vector<Cx> bins(W::kLen, Cx(0));
                for (int k = 1; k <= maxH; ++k) {
                    // x[n] = sum Re(c) cos + Im(c) sin  =>  bin k = (Re - i Im) / 2, bin N-k = conj
                    const Cx c = sp(k);
                    bins[static_cast<size_t>(k)] = Cx(c.real(), -c.imag()) * 0.5;
                    bins[static_cast<size_t>(W::kLen - k)] = Cx(c.real(), c.imag()) * 0.5;
                }
                fft(bins, true);
                float* dst = const_cast<float*>(w.frame(t, f, l));
                for (int i = 0; i < W::kLen; ++i) dst[i] = static_cast<float>(bins[static_cast<size_t>(i)].real());
                if (l == 0) { // same scale for every level, so a frame keeps its loudness across octaves
                    for (int i = 0; i < W::kLen; ++i) norm = std::max(norm, std::fabs(dst[i]));
                    norm = norm > 0 ? 1.0f / norm : 1.0f;
                }
                for (int i = 0; i < W::kLen; ++i) dst[i] *= norm;
                dst[W::kLen] = dst[0]; // guard sample for interpolation
            }
        }
    return w;
}
} // namespace

const Wavetables& wavetables()
{
    static const Wavetables w = build();
    return w;
}

} // namespace ohm
