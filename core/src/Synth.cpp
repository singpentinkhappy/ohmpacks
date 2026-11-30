#include "ohm/Synth.h"

#include <algorithm>
#include <cmath>

namespace ohm {

namespace {
constexpr double kTwoPi = 6.283185307179586;
constexpr double kPi = 3.141592653589793;
// Coefficient that makes x *= c fall by 60 dB in `seconds`.
float t60(double seconds, double sr) { return static_cast<float>(std::exp(-6.907755 / (std::max(1e-4, seconds) * sr))); }
// One-pole time constant coefficient.
float tau(double seconds, double sr) { return static_cast<float>(std::exp(-1.0 / (std::max(1e-5, seconds) * sr))); }
} // namespace

void Voice::Resonator::set(double hz, double decaySec, float amp, double sr) noexcept
{
    const double w = kTwoPi * std::min(hz, sr * 0.49) / sr;
    const double r = std::exp(-6.907755 / (std::max(1e-3, decaySec) * sr));
    cr = static_cast<float>(r * std::cos(w));
    ci = static_cast<float>(r * std::sin(w));
    re = amp; // start at phase 0 of a sine: im = 0, re = amp
    im = 0;
}

void Voice::Svf::set(double hz, double q, double sr) noexcept
{
    g = static_cast<float>(std::tan(kPi * std::clamp(hz, 10.0, sr * 0.45) / sr));
    k = static_cast<float>(1.0 / std::max(0.1, q));
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void Voice::Svf::process(float x, float& lp, float& bp) noexcept
{
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2 * v1 - ic1;
    ic2 = 2 * v2 - ic2;
    lp = v2;
    bp = v1;
}

void Voice::prepare(double sampleRate)
{
    sr_ = sampleRate;
    if (!delay_) delay_.reset(new float[kDelaySize]);
    std::fill(delay_.get(), delay_.get() + kDelaySize, 0.0f);
    active_ = false;
}

float Voice::saw(double& phase, double inc) noexcept
{
    // PolyBLEP band-limited sawtooth.
    double v = 2.0 * phase - 1.0;
    if (phase < inc) { const double t = phase / inc; v -= t + t - t * t - 1.0; }
    else if (phase > 1.0 - inc) { const double t = (phase - 1.0) / inc; v -= t * t + t + t + 1.0; }
    phase += inc;
    if (phase >= 1.0) phase -= 1.0;
    return static_cast<float>(v);
}

void Voice::start(const VoiceStart& s)
{
    inst_ = s.instrument;
    if (!inst_) return;
    const Instrument& in = *inst_;
    active_ = true;
    track_ = s.track;
    tag_ = s.tag;
    freq_ = std::clamp(s.frequency, 8.0, sr_ * 0.45);
    vel_ = std::clamp(s.velocity, 0.0f, 1.0f);
    gate_ = s.gateSamples;
    t_ = 0;
    seed_ = 0x9e3779b9u ^ (static_cast<uint32_t>(freq_ * 1000.0) * 2654435761u) ^ s.tag;
    phase_[0] = phase_[1] = phase_[2] = 0;
    vibPhase_ = 0;
    numRes_ = 0;
    f1_ = {}; f2_ = {}; f3_ = {};
    stage_ = Stage::Attack;
    env_ = 0;
    sustain_ = 1;
    holdCoeff_ = 1;
    attackInc_ = 1.0f / static_cast<float>(std::max(1.0, 0.002 * sr_));
    releaseCoeff_ = t60(0.25, sr_);
    const float v = 0.25f * (0.25f + 0.75f * vel_); // output level per voice

    auto attack = [&](double sec) { attackInc_ = 1.0f / static_cast<float>(std::max(1.0, sec * sr_)); };
    auto adsr = [&](double a, double d, float sus, double r) {
        attack(a);
        holdCoeff_ = tau(d / 3.0, sr_);
        sustain_ = sus;
        releaseCoeff_ = t60(r, sr_);
    };

    switch (in.engine) {
        case SoundEngine::Keys: {
            const double base = std::clamp(3.5 * std::sqrt(261.63 / freq_), 0.6, 9.0);
            const double bright = 1.25 - 0.6 * vel_;
            for (int k = 1; k <= 6; ++k) {
                const double hz = freq_ * k * std::sqrt(1.0 + 0.0004 * k * k);
                if (hz > sr_ * 0.45) break;
                res_[numRes_++].set(hz, base / (1.0 + 0.45 * (k - 1)), v * static_cast<float>(std::pow(k, -bright)), sr_);
            }
            attack(0.0015);
            releaseCoeff_ = t60(0.3, sr_);
            break;
        }
        case SoundEngine::EPiano:
            res_[numRes_++].set(freq_, 2.6, v, sr_);
            res_[numRes_++].set(freq_ * 2.0, 1.2, v * 0.22f, sr_);
            if (freq_ * 7.0 < sr_ * 0.45) res_[numRes_++].set(freq_ * 7.0, 0.09, v * 0.35f * vel_, sr_);
            attack(0.001);
            releaseCoeff_ = t60(0.35, sr_);
            break;
        case SoundEngine::Metal:
        case SoundEngine::Angklung: {
            for (int i = 0; i < in.partials && numRes_ < 7; ++i) {
                const double hz = freq_ * in.ratios[static_cast<size_t>(i)];
                if (hz > sr_ * 0.45) break;
                const double dec = (in.engine == SoundEngine::Angklung ? 2.0 : in.decay) / (1.0 + 0.7 * i);
                const float amp = v * in.amps[static_cast<size_t>(i)];
                if (in.ombak > 0 && i < 2) { // ombak: a detuned twin beats against the partial
                    res_[numRes_++].set(hz, dec, amp * 0.5f, sr_);
                    res_[numRes_++].set(hz + in.ombak, dec, amp * 0.5f, sr_);
                } else res_[numRes_++].set(hz, dec, amp, sr_);
            }
            attack(in.attack);
            releaseCoeff_ = t60(in.engine == SoundEngine::Angklung ? 0.35 : std::clamp(in.decay * 0.25, 0.08, 2.0), sr_);
            break;
        }
        case SoundEngine::Pluck: {
            bright_ = in.brightness;
            const double period = sr_ / freq_;
            delaySamples_ = static_cast<float>(std::clamp(period - 0.5 * (1.0 - bright_), 2.0, kDelaySize - 4.0));
            feedback_ = std::pow(in.sustain, 1.0f); // per round trip
            // Excite with a filtered noise burst (brightness and velocity shape the tone).
            const int len = static_cast<int>(std::ceil(delaySamples_)) + 2;
            float lp = 0;
            const float a = 0.15f + 0.8f * bright_ * (0.5f + 0.5f * vel_);
            std::fill(delay_.get(), delay_.get() + kDelaySize, 0.0f);
            for (int i = 0; i < len; ++i) { lp += a * (noise() - lp); delay_[static_cast<size_t>(i)] = lp * v * 2.2f; }
            writePos_ = len;
            attack(0.0005);
            releaseCoeff_ = t60(0.12, sr_);
            break;
        }
        case SoundEngine::Saw:
            adsr(0.005, 0.3, 0.7f, 0.15);
            cutoffEnv_ = 1.0f; cutoffCoeff_ = tau(0.25, sr_);
            break;
        case SoundEngine::Pad:
            adsr(0.6, 1.0, 0.8f, 1.2);
            f1_.set(std::min(1800.0, freq_ * 6.0), 0.7, sr_);
            break;
        case SoundEngine::Bass:
            adsr(0.003, 0.4, 0.6f, 0.08);
            cutoffEnv_ = 1.0f; cutoffCoeff_ = tau(0.18, sr_);
            break;
        case SoundEngine::Flute:
            adsr(0.08, 0.2, 0.85f, 0.12);
            f1_.set(freq_ * 2.0, 2.0, sr_);
            break;
        case SoundEngine::Voice:
            adsr(0.06, 0.2, 0.9f, 0.2);
            f1_.set(800.0 * in.formantShift, 8.0, sr_);
            f2_.set(1150.0 * in.formantShift, 9.0, sr_);
            f3_.set(2900.0 * in.formantShift, 10.0, sr_);
            break;
        case SoundEngine::Noise:
            adsr(0.3, 0.5, 0.8f, 0.8);
            f1_.set(freq_, in.q, sr_);
            break;
        case SoundEngine::Drums: {
            const auto& rows = in.rows;
            static const PercSound silent{};
            const PercSound& p = rows.empty() ? silent : rows[static_cast<size_t>(std::clamp(s.row, 0, static_cast<int>(rows.size()) - 1))]; // no copy on the audio thread
            toneHz_ = p.toneHz; drop_ = p.drop;
            toneAmp_ = p.toneHz > 0 ? v * 1.6f * p.toneLevel : 0.0f;
            toneDecay_ = t60(p.toneDecay, sr_);
            noiseAmp_ = v * 1.4f * p.noiseLevel;
            noiseDecay_ = t60(p.noiseDecay, sr_);
            dropEnv_ = 1.0f; dropCoeff_ = tau(0.035, sr_);
            f1_.set(p.noiseHz, p.noiseQ, sr_);
            attack(0.0003);
            gate_ = -1; // one-shot
            break;
        }
    }
}

void Voice::release() noexcept
{
    if (!active_ || stage_ == Stage::Release) return;
    if (inst_ && inst_->engine == SoundEngine::Drums) return; // one-shots ring out
    stage_ = Stage::Release;
    if (inst_ && inst_->engine == SoundEngine::Pluck) feedback_ *= 0.97f; // fingers damp the string
}

float Voice::envNext() noexcept
{
    switch (stage_) {
        case Stage::Attack:
            env_ += attackInc_;
            if (env_ >= 1.0f) { env_ = 1.0f; stage_ = Stage::Hold; }
            break;
        case Stage::Hold:
            env_ = sustain_ + (env_ - sustain_) * holdCoeff_;
            break;
        case Stage::Release:
            env_ *= releaseCoeff_;
            if (env_ < 1.0e-4f) active_ = false;
            break;
    }
    if (gate_ >= 0 && t_ >= gate_ && stage_ != Stage::Release) release();
    ++t_;
    return env_;
}

void Voice::render(float* out, int n) noexcept
{
    if (!active_ || !inst_) return;
    const Instrument& in = *inst_;
    const double inc = freq_ / sr_;

    switch (in.engine) {
        case SoundEngine::Keys:
        case SoundEngine::EPiano:
        case SoundEngine::Metal: {
            for (int i = 0; i < n && active_; ++i) {
                float s = 0;
                for (int r = 0; r < numRes_; ++r) s += res_[r].tick();
                out[i] += s * envNext();
            }
            // Stop when the partials have rung out.
            float level = 0;
            for (int r = 0; r < numRes_; ++r) level += std::fabs(res_[r].re) + std::fabs(res_[r].im);
            if (level < 1.0e-5f) active_ = false;
            break;
        }
        case SoundEngine::Angklung: {
            const double trem = 11.0 / sr_;
            for (int i = 0; i < n && active_; ++i) {
                float s = 0;
                for (int r = 0; r < numRes_; ++r) s += res_[r].tick();
                vibPhase_ += trem;
                if (vibPhase_ >= 1.0) vibPhase_ -= 1.0;
                const float shake = stage_ == Stage::Release ? 1.0f : 0.35f + 0.65f * static_cast<float>(0.5 + 0.5 * std::sin(kTwoPi * vibPhase_));
                out[i] += s * shake * envNext();
            }
            break;
        }
        case SoundEngine::Pluck: {
            const int mask = kDelaySize - 1;
            const float b = bright_;
            for (int i = 0; i < n && active_; ++i) {
                const float rp = static_cast<float>(writePos_) - delaySamples_;
                const int i0 = static_cast<int>(std::floor(rp));
                const float fr = rp - static_cast<float>(i0);
                const float x0 = delay_[static_cast<size_t>(i0 & mask)];
                const float x1 = delay_[static_cast<size_t>((i0 + 1) & mask)];
                const float xm = delay_[static_cast<size_t>((i0 - 1) & mask)];
                const float cur = x0 + fr * (x1 - x0);        // interpolated tap
                const float prev = xm + fr * (x0 - xm);
                const float y = feedback_ * (0.5f * (1 + b) * cur + 0.5f * (1 - b) * prev);
                delay_[static_cast<size_t>(writePos_ & mask)] = y;
                writePos_ = (writePos_ + 1) & mask;
                out[i] += y * envNext();
            }
            break;
        }
        case SoundEngine::Saw:
        case SoundEngine::Bass: {
            const bool bass = in.engine == SoundEngine::Bass;
            for (int i = 0; i < n && active_; ++i) {
                if ((i & 7) == 0) {
                    const double base = bass ? freq_ * 2.0 : freq_ * 2.5;
                    const double span = bass ? freq_ * (4.0 + 6.0 * vel_) : freq_ * (4.0 + 8.0 * vel_);
                    f1_.set(base + span * cutoffEnv_, bass ? 1.1 : 0.9, sr_);
                }
                cutoffEnv_ *= cutoffCoeff_;
                float x = saw(phase_[0], inc);
                if (bass) x = 0.6f * x + 0.7f * static_cast<float>(std::sin(kTwoPi * phase_[0]));
                float lp, bp;
                f1_.process(x, lp, bp);
                out[i] += lp * 0.22f * (0.4f + 0.6f * vel_) * envNext();
            }
            break;
        }
        case SoundEngine::Pad: {
            const double d = std::pow(2.0, 7.0 / 1200.0);
            for (int i = 0; i < n && active_; ++i) {
                const float x = saw(phase_[0], inc) + saw(phase_[1], inc * d) + saw(phase_[2], inc / d);
                float lp, bp;
                f1_.process(x, lp, bp);
                out[i] += lp * 0.08f * (0.5f + 0.5f * vel_) * envNext();
            }
            break;
        }
        case SoundEngine::Flute:
        case SoundEngine::Voice: {
            const bool flute = in.engine == SoundEngine::Flute;
            const double vr = (flute ? 5.0 : in.vibratoRate) / sr_;
            const double depth = flute ? 0.006 : in.vibratoDepth;
            const int64_t vibStart = static_cast<int64_t>(0.25 * sr_);
            for (int i = 0; i < n && active_; ++i) {
                vibPhase_ += vr;
                if (vibPhase_ >= 1.0) vibPhase_ -= 1.0;
                const double fade = std::min(1.0, std::max(0.0, static_cast<double>(t_ - vibStart) / (0.3 * sr_)));
                const double f = inc * (1.0 + depth * fade * std::sin(kTwoPi * vibPhase_));
                float s;
                if (flute) {
                    phase_[0] += f; if (phase_[0] >= 1.0) phase_[0] -= 1.0;
                    float lp, bp;
                    f1_.process(noise(), lp, bp);
                    s = 0.2f * static_cast<float>(std::sin(kTwoPi * phase_[0]) + 0.15 * std::sin(2.0 * kTwoPi * phase_[0]))
                      + in.breath * 0.25f * bp;
                } else {
                    const float src = saw(phase_[0], f) + 0.05f * noise();
                    float lp, b1, b2, b3;
                    f1_.process(src, lp, b1);
                    f2_.process(src, lp, b2);
                    f3_.process(src, lp, b3);
                    s = 0.09f * (b1 + 0.5f * b2 + 0.25f * b3);
                }
                out[i] += s * (0.4f + 0.6f * vel_) * envNext();
            }
            break;
        }
        case SoundEngine::Noise: {
            for (int i = 0; i < n && active_; ++i) {
                float lp, bp;
                f1_.process(noise(), lp, bp);
                out[i] += bp * 0.35f * (0.4f + 0.6f * vel_) * envNext();
            }
            break;
        }
        case SoundEngine::Drums: {
            for (int i = 0; i < n && active_; ++i) {
                const double hz = toneHz_ * (1.0 + (drop_ - 1.0) * dropEnv_);
                dropEnv_ *= dropCoeff_;
                phase_[0] += hz / sr_;
                if (phase_[0] >= 1.0) phase_[0] -= 1.0;
                float lp, bp;
                f1_.process(noise(), lp, bp);
                const float s = toneAmp_ * static_cast<float>(std::sin(kTwoPi * phase_[0])) + noiseAmp_ * bp;
                toneAmp_ *= toneDecay_;
                noiseAmp_ *= noiseDecay_;
                out[i] += s * envNext();
                if (toneAmp_ + noiseAmp_ < 1.0e-5f) active_ = false;
            }
            break;
        }
    }
}

} // namespace ohm
