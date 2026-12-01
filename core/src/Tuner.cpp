#include "ohm/Tuner.h"

#include <algorithm>
#include <cmath>

namespace ohm {

double tunerPitch(const float* x, size_t n, double sr, double* clarity)
{
    if (clarity) *clarity = 0;
    const size_t minLag = static_cast<size_t>(sr / 1500.0), maxLag = std::min(n / 2, static_cast<size_t>(sr / 30.0));
    if (n < 64 || maxLag <= minLag + 2) return 0;
    double energy = 0;
    for (size_t i = 0; i < n; ++i) energy += static_cast<double>(x[i]) * x[i];
    if (energy / static_cast<double>(n) < 1e-7) return 0; // silence (below about -70 dBFS)
    const size_t w = n - maxLag;
    std::vector<double> d(maxLag + 1, 0.0), cmnd(maxLag + 1, 1.0);
    for (size_t lag = 1; lag <= maxLag; ++lag) {
        double s = 0;
        for (size_t i = 0; i < w; ++i) { const double e = static_cast<double>(x[i]) - x[i + lag]; s += e * e; }
        d[lag] = s;
    }
    double run = 0;
    for (size_t lag = 1; lag <= maxLag; ++lag) {
        run += d[lag];
        cmnd[lag] = run > 0 ? d[lag] * static_cast<double>(lag) / run : 1.0;
    }
    size_t best = 0;
    for (size_t lag = std::max<size_t>(minLag, 2); lag < maxLag; ++lag)
        if (cmnd[lag] < 0.15) {
            while (lag + 1 < maxLag && cmnd[lag + 1] < cmnd[lag]) ++lag;
            best = lag;
            break;
        }
    if (best == 0) { // no dip under the threshold: the global minimum, if it is clear enough
        best = std::max<size_t>(minLag, 2);
        for (size_t lag = best; lag < maxLag; ++lag) if (cmnd[lag] < cmnd[best]) best = lag;
        if (cmnd[best] > 0.35) return 0;
    }
    // Parabolic interpolation around the dip.
    double lag = static_cast<double>(best);
    const double a = cmnd[best - 1], b = cmnd[best], c = cmnd[best + 1];
    const double den = a - 2 * b + c;
    if (std::fabs(den) > 1e-12) lag += 0.5 * (a - c) / den;
    if (clarity) *clarity = std::clamp(1.0 - b, 0.0, 1.0);
    return sr / lag;
}

TunerReading readTuner(double hz, const std::vector<double>& steps)
{
    TunerReading r;
    if (!(hz > 0)) return r;
    r.hz = hz;
    const double cents = 1200.0 * std::log2(hz / 440.0);
    const double semis = cents / 100.0 + 69.0;
    r.midi = static_cast<int>(std::lround(semis));
    r.cents = (semis - r.midi) * 100.0;
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    r.note = std::string(names[((r.midi % 12) + 12) % 12]) + std::to_string(r.midi / 12 - 1);
    r.stepCents = r.cents;
    if (!steps.empty()) {
        const auto it = std::lower_bound(steps.begin(), steps.end(), cents);
        size_t i = static_cast<size_t>(it - steps.begin());
        if (i == steps.size() || (i > 0 && cents - steps[i - 1] < steps[i] - cents)) --i;
        r.step = static_cast<int>(i);
        r.stepCents = cents - steps[i];
    }
    return r;
}

} // namespace ohm
