#pragma once
// In-place radix-2 FFT (size must be a power of two). Offline use only.

#include <cmath>
#include <complex>
#include <utility>
#include <vector>

namespace ohm {

using Cx = std::complex<double>;

inline void fft(std::vector<Cx>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2 * 3.141592653589793 / static_cast<double>(len) * (inverse ? 1 : -1);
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

} // namespace ohm
