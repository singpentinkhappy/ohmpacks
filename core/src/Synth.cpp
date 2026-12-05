#include "ohm/Synth.h"

#include "ohm/Engine.h" // AudioData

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
    tables_ = &wavetables(); // built here, never on the audio thread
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

float Voice::readDelay(const float* buf, int mask, int writePos, float delay) const noexcept
{
    const float rp = static_cast<float>(writePos) - delay;
    const int i0 = static_cast<int>(std::floor(rp));
    const float fr = rp - static_cast<float>(i0);
    const float a = buf[static_cast<size_t>(i0 & mask)], b = buf[static_cast<size_t>((i0 + 1) & mask)];
    return a + fr * (b - a);
}

// ---- modal bank ----------------------------------------------------------
// Each mode is a decaying complex phasor driven by the mallet force. A short,
// hard contact excites the high modes; a long, soft one mostly the low ones,
// which is how real mallets and hands change the tone with velocity.

namespace {
void modeCoeffs(double hz, double decaySec, double sr, float& cr, float& ci)
{
    const double w = kTwoPi * std::min(hz, sr * 0.49) / sr;
    const double r = std::exp(-6.907755 / (std::max(1e-3, decaySec) * sr));
    cr = static_cast<float>(r * std::cos(w));
    ci = static_cast<float>(r * std::sin(w));
}
} // namespace

void Voice::startModes(const Instrument& in, float level) noexcept
{
    numModes_ = 0;
    const size_t count = std::min(in.modeRatios.size(), in.modeAmps.size());
    for (size_t i = 0; i < count && numModes_ < kModes; ++i) {
        const double ratio = in.modeRatios[i];
        const double hz = freq_ * ratio;
        if (hz > sr_ * 0.45) break;
        const double dec = in.decay / (1.0 + in.modeDamping * std::max(0.0, ratio - 1.0));
        const float amp = in.modeAmps[i];
        auto add = [&](double f, float a) {
            if (numModes_ >= kModes) return;
            const int m = numModes_++;
            mHz_[m] = f; mDecay_[m] = dec; mGain_[m] = a;
            mRe_[m] = mIm_[m] = 0;
            modeCoeffs(f, dec, sr_, mCr_[m], mCi_[m]);
        };
        if (in.ombak > 0 && i < 2) { // ombak: two slightly detuned twins beat around the true pitch
            const double half = 0.5 * in.ombak * (i + 1);
            add(hz - half, amp * 0.5f);
            add(hz + half, amp * 0.5f);
        } else add(hz, amp);
    }
    // Mallet: half-sine force pulse. Softer playing = longer contact = darker tone.
    // Contact never lasts longer than a third of a period, or high notes would choke.
    const double ms = std::min(in.mallet * (1.8 - 0.8 * vel_), 1000.0 / (3.0 * freq_));
    malletLen_ = std::max(2, static_cast<int>(ms * 0.001 * sr_));
    malletAmp_ = level * static_cast<float>(kPi / (2.0 * malletLen_)); // pulse area = level
    glideNow_ = 1.0 + in.glide * (0.5 + 0.5 * vel_);
    glideCoeff_ = tau(0.35, sr_);
    appliedGlide_ = 1.0;
    if (glideNow_ != 1.0) retuneModes(glideNow_);
    bloomEnv_ = 0; bloomCoeff_ = tau(0.3, sr_);
}

void Voice::setModeDecays(double maxSeconds) noexcept
{
    for (int m = 0; m < numModes_; ++m) {
        const double dec = std::min(mDecay_[m], maxSeconds);
        const double mag = std::exp(-6.907755 / (std::max(1e-3, dec) * sr_));
        const double w = std::atan2(mCi_[m], mCr_[m]);
        mCr_[m] = static_cast<float>(mag * std::cos(w));
        mCi_[m] = static_cast<float>(mag * std::sin(w));
        mDecay_[m] = dec;
    }
}

void Voice::retuneModes(double ratio) noexcept
{
    appliedGlide_ = ratio;
    for (int m = 0; m < numModes_; ++m) {
        const double mag = std::hypot(static_cast<double>(mCr_[m]), static_cast<double>(mCi_[m]));
        const double w = kTwoPi * std::min(mHz_[m] * ratio, sr_ * 0.49) / sr_;
        mCr_[m] = static_cast<float>(mag * std::cos(w));
        mCi_[m] = static_cast<float>(mag * std::sin(w));
    }
}

float Voice::tickModes(float x) noexcept
{
    float out = 0;
    for (int m = 0; m < numModes_; ++m) {
        const float re = mRe_[m] * mCr_[m] - mIm_[m] * mCi_[m] + mGain_[m] * x;
        mIm_[m] = mRe_[m] * mCi_[m] + mIm_[m] * mCr_[m];
        mRe_[m] = re;
        out += mIm_[m];
    }
    return out;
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
    numModes_ = 0;
    malletLen_ = 0;
    f1_ = {}; f2_ = {}; f3_ = {};
    stage_ = Stage::Attack;
    env_ = 0;
    sustain_ = 1;
    holdCoeff_ = 1;
    attackInc_ = 1.0f / static_cast<float>(std::max(1.0, 0.002 * sr_));
    releaseCoeff_ = t60(0.25, sr_);
    const float v = 0.25f * (0.25f + 0.75f * vel_); // output level per voice

    zone_ = nullptr;
    sampling_ = false;
    if (in.sampled && startSample(s)) return; // rows and notes without a sample fall through to synthesis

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
        case SoundEngine::Bar:
            startModes(in, v * 1.3f);
            attack(0.0002);
            releaseCoeff_ = t60(std::max(0.05, in.damp * 2.0), sr_);
            break;
        case SoundEngine::Gong:
            startModes(in, v * 1.3f);
            attack(0.0002);
            releaseCoeff_ = t60(std::max(0.5, in.damp * 2.0), sr_);
            break;
        case SoundEngine::Sampler:
            if (!startSample(s)) active_ = false;
            break;
        case SoundEngine::Pipe: {
            // Bore = feedback delay line tuned to the note (its loss filter's phase delay is
            // subtracted so the pitch stays exact in any tuning), driven by the air jet:
            // a saturated edge tone plus breath noise.
            const double w = kTwoPi * freq_ / sr_;
            const double p = 0.35;
            const double lpDelay = std::atan2(p * std::sin(w), 1.0 - p * std::cos(w)) / w;
            delaySamples_ = static_cast<float>(std::clamp(sr_ / freq_ - lpDelay, 4.0, kDelaySize - 4.0));
            std::fill(delay_.get(), delay_.get() + kDelaySize, 0.0f);
            writePos_ = 0;
            lpState_ = dcX_ = dcY_ = 0;
            breath_ = static_cast<float>(0.6 + 0.4 * vel_);
            adsr(0.05, 0.2, 0.85f, 0.08);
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
            // Plucking position: a string plucked at 1/k of its length has no k-th harmonics.
            const int pos = std::clamp(static_cast<int>(in.pluckPos * delaySamples_), 1, len - 1);
            for (int i = len - 1; i >= pos; --i) delay_[static_cast<size_t>(i)] -= delay_[static_cast<size_t>(i - pos)];
            writePos_ = len;
            if (in.bodyLevel > 0) { body1_ = {}; body2_ = {}; body1_.set(in.bodyHz1, 6.0, sr_); body2_.set(in.bodyHz2, 8.0, sr_); }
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
            startSing(s);
            break;
        case SoundEngine::Noise:
            adsr(0.3, 0.5, 0.8f, 0.8);
            f1_.set(freq_, in.q, sr_);
            break;
        case SoundEngine::Analog:
        case SoundEngine::FM:
        case SoundEngine::Wavetable:
        case SoundEngine::Additive:
        case SoundEngine::Granular: {
            const SynthPatch& p = in.synth;
            adsr(p.a, p.d, p.s, p.r);
            fenv_ = {};
            fenv_.inc = 1.0f / static_cast<float>(std::max(1.0, p.fa * sr_));
            fenv_.dCoeff = tau(p.fd / 3.0, sr_);
            fenv_.sus = p.fs;
            fenv_.rCoeff = t60(p.fr, sr_);
            f1_ = {};
            const int u = std::clamp(p.unison, 1, 3);
            const double cents[3][3] = {{0, 0, 0}, {-0.5, 0.5, 0}, {-1, 0, 1}};
            for (int k = 0; k < 3; ++k) {
                uInc_[k] = freq_ * std::pow(2.0, cents[u - 1][k] * p.detune / 1200.0) / sr_;
                uPhase_[k] = u > 1 ? 0.5 + 0.5 * noise() : 0.0; // free-running unison
            }
            subPhase_ = lfoPhase_ = 0;
            fmPrev_ = 0;
            posEnv_ = idxEnv_ = idx2Env_ = 1;
            posCoeff_ = tau(std::max(0.01f, p.positionDecay) / 3.0, sr_);
            idxCoeff_ = tau(std::max(0.005f, p.indexDecay) / 3.0, sr_);
            idx2Coeff_ = tau(std::max(0.005f, p.index2Decay) / 3.0, sr_);
            if (in.engine == SoundEngine::Additive) {
                // Harmonics as rotating phasors; softer playing rolls off the upper ones.
                numModes_ = 0;
                const float tilt = 0.8f * (1.0f - vel_);
                for (size_t k = 0; k < p.harmonics.size() && numModes_ < kModes; ++k) {
                    const double hz = freq_ * static_cast<double>(k + 1);
                    if (hz > sr_ * 0.45) break;
                    const int m = numModes_++;
                    const double dec = p.harmonicFade > 0 ? p.ring / (1.0 + p.harmonicFade * static_cast<double>(k)) : 1e9;
                    mHz_[m] = hz; mDecay_[m] = dec;
                    modeCoeffs(hz, dec, sr_, mCr_[m], mCi_[m]);
                    if (p.harmonicFade <= 0) { // exactly unit magnitude: sustained
                        const double w = kTwoPi * hz / sr_;
                        mCr_[m] = static_cast<float>(std::cos(w)); mCi_[m] = static_cast<float>(std::sin(w));
                    }
                    mRe_[m] = mGain_[m] = p.harmonics[k] * std::pow(static_cast<float>(k + 1), -tilt);
                    mIm_[m] = 0;
                }
                float sum = 0;
                for (int m = 0; m < numModes_; ++m) sum += std::fabs(mRe_[m]);
                addLevel_ = sum > 0 ? 1.0f / std::max(1.0f, sum * 0.6f) : 0.0f;
            }
            if (in.engine == SoundEngine::Granular) {
                zone_ = in.zones.empty() ? nullptr : &in.zones.front();
                if (!zone_ || !zone_->data || zone_->data->frames() < 64) { active_ = false; break; }
                for (auto& g : grains_) g.on = false;
                scanPos_ = 0.5 + 0.5 * noise() * 0.2;
                grainTimer_ = 0;
            }
            break;
        }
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
            numModes_ = 0;
            if (p.membrane && p.toneHz > 0) { // circular membrane: Bessel-zero mode ratios
                static const float ratios[] = {1.0f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f};
                static const float amps[] = {1.0f, 0.6f, 0.45f, 0.3f, 0.25f, 0.18f, 0.12f, 0.08f};
                freq_ = p.toneHz;
                for (int m = 0; m < 8; ++m) {
                    const double hz = p.toneHz * ratios[m];
                    if (hz > sr_ * 0.45) break;
                    mHz_[m] = hz; mDecay_[m] = p.toneDecay / (1.0 + 0.9 * (ratios[m] - 1.0));
                    mGain_[m] = amps[m]; mRe_[m] = mIm_[m] = 0;
                    modeCoeffs(hz, mDecay_[m], sr_, mCr_[m], mCi_[m]);
                    numModes_ = m + 1;
                }
                const double ms = 1.2 * (1.8 - 0.8 * vel_); // a hand, softer than a stick
                malletLen_ = std::max(2, static_cast<int>(ms * 0.001 * sr_));
                malletAmp_ = toneAmp_ * 1.1f * static_cast<float>(kPi / (2.0 * malletLen_));
                appliedGlide_ = 1.0;
                if (drop_ != 1.0f) retuneModes(drop_);
            }
            attack(0.0003);
            gate_ = -1; // one-shot
            break;
        }
    }
}

void Voice::release() noexcept
{
    if (!active_ || stage_ == Stage::Release) return;
    if (inst_ && (inst_->engine == SoundEngine::Drums || ((inst_->engine == SoundEngine::Sampler || sampling_) && inst_->oneShot))) return; // one-shots ring out
    stage_ = Stage::Release;
    if (inst_ && inst_->engine == SoundEngine::Pluck) feedback_ *= 0.97f; // fingers damp the string
    if (inst_ && (inst_->engine == SoundEngine::Bar || inst_->engine == SoundEngine::Gong)) setModeDecays(inst_->damp); // hand on the bar
    fenv_.stage = 2;
    relAt_ = t_;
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

bool Voice::startSample(const VoiceStart& s) noexcept
{
    // Pick the zone: drums by row, pitched notes by key range and nearest root; the
    // velocity picks the layer. Several equal candidates take turns (round robin) so
    // repeated notes are not identical.
    const Instrument& in = *inst_;
    const bool drum = in.isDrum();
    const float key = static_cast<float>(69.0 + 12.0 * std::log2(freq_ / 440.0));
    const int v127 = std::clamp(static_cast<int>(std::lround(vel_ * 127.0f)), 1, 127);
    const SamplerZone* cand[16];
    int count = 0;
    double bestDist = 1e9;
    for (int pass = 0; pass < 2 && count == 0; ++pass) { // pass 1 ignores the ranges (drums: the velocity)
        bestDist = 1e9;
        for (const auto& z : in.zones) {
            if (!z.data || z.data->frames() < 2) continue;
            double d = 0;
            if (drum) {
                if (z.row != s.row) continue;
                if (pass == 0 && (v127 < z.loVel || v127 > z.hiVel)) continue;
                if (pass == 1) d = v127 < z.loVel ? z.loVel - v127 : (v127 > z.hiVel ? v127 - z.hiVel : 0);
            } else {
                if (z.row >= 0) continue;
                if (pass == 0 && (key < z.loKey || key > z.hiKey || v127 < z.loVel || v127 > z.hiVel)) continue;
                d = std::fabs(12.0 * std::log2(freq_ / z.rootHz));
            }
            if (d < bestDist - 1e-6) { bestDist = d; count = 0; }
            if (std::fabs(d - bestDist) <= 1e-6 && count < 16) cand[count++] = &z;
        }
    }
    if (count == 0) return false;
    const SamplerZone* best = cand[0];
    if (count > 1 && in.roundRobin)
        best = cand[in.roundRobin->fetch_add(1, std::memory_order_relaxed) % static_cast<uint32_t>(count)];
    zone_ = best;
    sampling_ = true;
    samplePos_ = 0;
    const double rate = best->data->sampleRate / sr_;
    sampleInc_ = drum ? rate : (freq_ / best->rootHz) * rate;
    if (in.sampled) // recorded instruments: normalized packs, about the level of the synthesized voices
        sampleGain_ = best->gain * 0.32f * ((1.0f - in.velTrack) + in.velTrack * vel_);
    else
        sampleGain_ = best->gain * (0.3f + 0.7f * vel_) * 0.8f;
    attackInc_ = 1.0f / static_cast<float>(std::max(1.0, static_cast<double>(in.attack) * sr_));
    releaseCoeff_ = t60(in.release, sr_);
    if (in.oneShot || drum) gate_ = -1;
    return true;
}

void Voice::renderSample(float* out, int n) noexcept
{
    if (!zone_) { active_ = false; return; }
    const AudioData& d = *zone_->data;
    const size_t frames = d.frames();
    const bool stereo = d.right.size() == frames;
    const bool loops = zone_->loopEnd > zone_->loopStart && zone_->loopStart >= 0;
    const double loopEnd = loops ? static_cast<double>(zone_->loopEnd) : 0.0;
    const double loopLen = loops ? static_cast<double>(zone_->loopEnd - zone_->loopStart) : 0.0;
    const size_t loopEndI = loops ? static_cast<size_t>(zone_->loopEnd) : 0, loopLenI = loops ? static_cast<size_t>(loopLen) : 0;
    auto at = [&](size_t k) {
        if (loops) while (k >= loopEndI) k -= loopLenI; // read across the loop seam
        const size_t j = std::min(k, frames - 1);
        return stereo ? 0.5f * (d.left[j] + d.right[j]) : d.left[j];
    };
    for (int i = 0; i < n && active_; ++i) {
        if (loops) while (samplePos_ >= loopEnd) samplePos_ -= loopLen;
        const size_t i0 = static_cast<size_t>(samplePos_);
        if (!loops && i0 + 1 >= frames) { active_ = false; break; }
        const float fr = static_cast<float>(samplePos_ - static_cast<double>(i0));
        // 4-point Hermite interpolation.
        const float xm = at(i0 == 0 ? 0 : i0 - 1), x0 = at(i0), x1 = at(i0 + 1), x2 = at(i0 + 2);
        const float c1 = 0.5f * (x1 - xm), c2 = xm - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm) + 1.5f * (x0 - x1);
        const float y = ((c3 * fr + c2) * fr + c1) * fr + x0;
        samplePos_ += sampleInc_;
        out[i] += y * sampleGain_ * envNext();
    }
}

void Voice::render(float* out, int n) noexcept
{
    if (!active_ || !inst_) return;
    if (sampling_) { renderSample(out, n); return; }
    const Instrument& in = *inst_;
    const double inc = freq_ / sr_;

    switch (in.engine) {
        case SoundEngine::Analog:
        case SoundEngine::FM:
        case SoundEngine::Wavetable:
        case SoundEngine::Additive:
        case SoundEngine::Granular:
            renderSynth(out, n);
            break;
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
        case SoundEngine::Bar:
        case SoundEngine::Gong: {
            const bool gong = in.engine == SoundEngine::Gong;
            for (int i = 0; i < n && active_; ++i) {
                float x = 0;
                if (t_ < malletLen_) x = malletAmp_ * static_cast<float>(std::sin(kPi * (static_cast<double>(t_) + 0.5) / malletLen_));
                if ((t_ & 31) == 0 && std::fabs(glideNow_ - 1.0) > 1e-6) {
                    glideNow_ = 1.0 + (glideNow_ - 1.0) * std::pow(static_cast<double>(glideCoeff_), 32.0);
                    retuneModes(glideNow_);
                }
                float y = tickModes(x);
                if (gong && in.bloom > 0 && numModes_ > 0) { // the fundamental swells after the strike
                    bloomEnv_ = 1.0 - (1.0 - bloomEnv_) * bloomCoeff_;
                    y += in.bloom * static_cast<float>(bloomEnv_) * mIm_[0];
                }
                out[i] += y * envNext();
            }
            if (t_ > malletLen_) {
                float level = 0;
                for (int m = 0; m < numModes_; ++m) level += std::fabs(mRe_[m]) + std::fabs(mIm_[m]);
                if (level < 1.0e-5f) active_ = false;
            }
            break;
        }
        case SoundEngine::Sampler:
            renderSample(out, n);
            break;
        case SoundEngine::Pipe: {
            const int mask = kDelaySize - 1;
            const double vr = in.vibratoRate / sr_;
            const float pole = 0.35f, fb = 0.96f;
            const float jetGain = 1.0f - in.breath * 0.6f; // breathier pipes: less edge tone, more air
            const int64_t vibStart = static_cast<int64_t>(0.25 * sr_);
            for (int i = 0; i < n && active_; ++i) {
                vibPhase_ += vr;
                if (vibPhase_ >= 1.0) vibPhase_ -= 1.0;
                const double fade = std::clamp(static_cast<double>(t_ - vibStart) / (0.3 * sr_), 0.0, 1.0);
                const double f = freq_ * (1.0 + in.vibratoDepth * fade * std::sin(kTwoPi * vibPhase_)) / sr_;
                phase_[0] += f;
                if (phase_[0] >= 1.0) phase_[0] -= 1.0;
                const float env = envNext();
                const float edge = std::tanh(2.2f * static_cast<float>(std::sin(kTwoPi * phase_[0])));
                const float excite = breath_ * env * (jetGain * edge + in.breath * 1.2f * noise());
                const float boreOut = readDelay(delay_.get(), mask, writePos_, delaySamples_);
                lpState_ = (1.0f - pole) * boreOut + pole * lpState_;   // wall and open-end losses
                const float y = excite * 0.08f + fb * lpState_;
                delay_[static_cast<size_t>(writePos_ & mask)] = y;
                writePos_ = (writePos_ + 1) & mask;
                const float dc = y - dcX_ + 0.995f * dcY_;                // output DC blocker
                dcX_ = y; dcY_ = dc;
                out[i] += 0.22f * dc;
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
                float o = y;
                if (in.bodyLevel > 0) { // wooden body resonances
                    float lp, b1, b2;
                    body1_.process(y, lp, b1);
                    body2_.process(y, lp, b2);
                    o += in.bodyLevel * (b1 + 0.6f * b2);
                }
                out[i] += o * envNext();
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
        case SoundEngine::Voice:
            renderSing(out, n);
            break;
        case SoundEngine::Flute: {
            const bool flute = true;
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
                float body;
                if (numModes_ > 0) { // membrane: modes, pitch falling as the skin relaxes
                    if ((t_ & 31) == 0) retuneModes(1.0 + (drop_ - 1.0) * dropEnv_);
                    const float x = t_ < malletLen_ ? malletAmp_ * static_cast<float>(std::sin(kPi * (static_cast<double>(t_) + 0.5) / malletLen_)) : 0.0f;
                    body = tickModes(x);
                } else body = toneAmp_ * static_cast<float>(std::sin(kTwoPi * phase_[0]));
                const float s = body + noiseAmp_ * bp;
                toneAmp_ *= toneDecay_;
                noiseAmp_ *= noiseDecay_;
                out[i] += s * envNext();
                if (toneAmp_ + noiseAmp_ < 1.0e-5f && t_ > malletLen_) {
                    float level = 0;
                    for (int m = 0; m < numModes_; ++m) level += std::fabs(mRe_[m]) + std::fabs(mIm_[m]);
                    if (level < 1.0e-5f) active_ = false;
                }
            }
            break;
        }
    }
}

// ---- singing voice ---------------------------------------------------------
// A glottal source (band-limited pulse with spectral tilt, breath noise and slow
// pitch drift) through five cascaded formant resonators that glide between the
// phonemes of the syllable. Onset consonants sound at the start of the note, the
// vowel holds, coda consonants sound when the note ends. Pitch carries the style:
// legato glide from the previous note (luk), scoops, gregel/cengkok turns to the
// upper neighbour, delayed vibrato.

void Voice::startSing(const VoiceStart& s) noexcept
{
    const Instrument& in = *inst_;
    prevHz_ = s.prevFrequency;
    upperHz_ = s.upperFrequency > freq_ ? s.upperFrequency : freq_ * 1.122;
    numOnset_ = numCoda_ = 0;
    onsetLen_ = codaLen_ = 0;
    relAt_ = -1;
    vowel_ = Ph::A;
    const Syllable& syl = s.syllable;
    bool seen = false;
    for (int k = 0; k < syl.count; ++k) {
        const Ph p = syl.ph[static_cast<size_t>(k)];
        if (!seen && isVowel(p)) { vowel_ = p; seen = true; continue; }
        const int64_t len = static_cast<int64_t>(phonemeSound(p).ms * 0.001 * sr_ * (isVowel(p) ? 2.0 : 1.0));
        if (!seen) { onset_[numOnset_++] = {p, len}; onsetLen_ += len; }
        else { coda_[numCoda_++] = {p, std::max<int64_t>(len, static_cast<int64_t>(0.06 * sr_))}; codaLen_ += coda_[numCoda_ - 1].len; }
    }
    if (syl.count == 0) vowel_ = Ph::A;
    // Start the formants on the first sound (legato notes start from their vowel).
    const PhonemeSound& first = phonemeSound(numOnset_ > 0 ? onset_[0].ph : vowel_);
    const float fs = in.formantShift;
    const float f[5] = {first.f1 * fs, first.f2 * fs, first.f3 * fs, 3500.0f * fs, 4500.0f * fs};
    const float b[5] = {first.b1, first.b2, first.b3, 250.0f, 300.0f};
    for (int k = 0; k < 5; ++k) { fCur_[k] = f[k]; bCur_[k] = b[k]; fm_[k] = {}; }
    for (double& ph : singPhase_) ph = 0.5 + 0.5 * noise();
    tiltState_[0] = tiltState_[1] = tiltState_[2] = 0;
    voiceAmp_ = 0; noiseAmp_2 = 0; driftCents_ = 0;
    f2_ = {};
    // Legato notes connect smoothly; others start with a short swell.
    attackInc_ = 1.0f / static_cast<float>(std::max(1.0, (prevHz_ > 0 ? 0.012 : 0.03) * sr_));
    holdCoeff_ = tau(0.1, sr_);
    sustain_ = 0.92f;
    releaseCoeff_ = t60(0.12 + static_cast<double>(codaLen_) / sr_, sr_);
}

void Voice::renderSing(float* out, int n) noexcept
{
    const Instrument& in = *inst_;
    const float fs = in.formantShift;
    const float smooth = tau(0.022, sr_);    // articulators move in about 20 ms
    const float ampSmooth = tau(0.008, sr_);
    const float tiltA = 1.0f - static_cast<float>(std::exp(-kTwoPi * (500.0 + 2000.0 * vel_) / sr_)); // louder = brighter
    const int singers = std::clamp(in.singers, 1, 3);
    const double upperCents = 1200.0 * std::log2(upperHz_ / freq_);
    const double prevCents = prevHz_ > 0 ? std::clamp(1200.0 * std::log2(prevHz_ / freq_), -1200.0, 1200.0) : 0.0;
    float target[5], targetB[5];
    for (int i = 0; i < n && active_; ++i) {
        // Which sound now: onset consonants, the vowel, or (after release) the coda.
        Ph ph = vowel_;
        double local = 0; // 0..1 through a consonant
        if (relAt_ >= 0 && numCoda_ > 0) {
            int64_t at = t_ - relAt_;
            for (int k = 0; k < numCoda_; ++k) {
                if (at < coda_[k].len) { ph = coda_[k].ph; local = static_cast<double>(at) / static_cast<double>(coda_[k].len); break; }
                at -= coda_[k].len;
                ph = Ph::None;
            }
        } else if (t_ < onsetLen_) {
            int64_t at = t_;
            for (int k = 0; k < numOnset_; ++k) {
                if (at < onset_[k].len) { ph = onset_[k].ph; local = static_cast<double>(at) / static_cast<double>(onset_[k].len); break; }
                at -= onset_[k].len;
            }
        }
        const PhonemeSound& ps = phonemeSound(ph);
        // Pitch (every 16 samples): glide or scoop, gregel turns, vibrato, drift.
        if ((t_ & 15) == 0) {
            const double sec = static_cast<double>(t_) / sr_;
            double c = 0;
            if (prevHz_ > 0) c += prevCents * std::exp(-sec / std::max(0.01f, in.portamento));
            else c -= in.scoop * std::exp(-sec / 0.05);
            if (in.gregel > 0)
                for (int k = 0; k < std::max(1, in.gregelTurns); ++k) {
                    const double t0 = 0.1 + 0.16 * k, len = 0.11;
                    if (sec > t0 && sec < t0 + len) { const double x = std::sin(kPi * (sec - t0) / len); c += in.gregel * upperCents * x * x * (k == 0 ? 1.0 : 0.6); }
                }
            const double fade = std::clamp((sec - 0.22) / 0.3, 0.0, 1.0);
            vibPhase_ += 16.0 * in.vibratoRate / sr_;
            if (vibPhase_ >= 1.0) vibPhase_ -= 1.0;
            c += 1200.0 * in.vibratoDepth * fade * std::sin(kTwoPi * vibPhase_);
            driftCents_ += (3.0 * noise() - driftCents_) * 0.01;
            pitchCents_ = c + driftCents_;
            // Formant targets follow the sound.
            target[0] = ps.f1 * fs; target[1] = ps.f2 * fs; target[2] = ps.f3 * fs; target[3] = 3500.0f * fs; target[4] = 4500.0f * fs;
            targetB[0] = ps.b1; targetB[1] = ps.b2; targetB[2] = ps.b3; targetB[3] = 250.0f; targetB[4] = 300.0f;
            if (ph == Ph::None || ph == Ph::Glottal) for (int k = 0; k < 5; ++k) { target[k] = fCur_[k]; targetB[k] = bCur_[k]; }
            const float k16 = std::pow(smooth, 16.0f);
            for (int k = 0; k < 5; ++k) {
                fCur_[k] = target[k] + (fCur_[k] - target[k]) * k16;
                bCur_[k] = targetB[k] + (bCur_[k] - targetB[k]) * k16;
                const double r = std::exp(-kPi * bCur_[k] / sr_);
                const double w = kTwoPi * std::min(static_cast<double>(fCur_[k]), sr_ * 0.45) / sr_;
                fm_[k].b = static_cast<float>(2.0 * r * std::cos(w));
                fm_[k].c = static_cast<float>(-r * r);
                fm_[k].a = 1.0f - fm_[k].b - fm_[k].c;
            }
            if (ps.noise > 0 && ps.noiseHz > 0) f2_.set(ps.noiseHz * (0.85 + 0.15 * fs), ps.noiseQ, sr_);
        }
        // Source levels for this sound. Stops: closure, burst, then aspiration.
        float voiceT = ps.voice, noiseT = ps.noise;
        if (ph >= Ph::P && ph <= Ph::J) {
            if (local < 0.6) noiseT = 0.0f;
            else if (local < 0.75) noiseT = ps.noise * 1.6f;
            else { noiseT = ps.noise * 0.5f; voiceT = isVoiced(ph) ? 0.8f : 0.0f; }
        }
        if (ph == Ph::R) voiceT *= 0.55f + 0.45f * static_cast<float>(std::cos(kTwoPi * 26.0 * static_cast<double>(t_) / sr_)); // trill
        voiceAmp_ = voiceT + (voiceAmp_ - voiceT) * ampSmooth;
        noiseAmp_2 = noiseT + (noiseAmp_2 - noiseT) * ampSmooth;

        // Glottal source: band-limited pulse, tilted, with breath.
        float src = 0;
        const double hz = freq_ * std::exp2(pitchCents_ / 1200.0);
        for (int v = 0; v < singers; ++v) {
            const double det = singers == 1 ? 1.0 : std::exp2((v - 1) * 9.0 / 1200.0);
            const double inc = hz * det / sr_;
            const float pulse = saw(singPhase_[v], inc);
            tiltState_[v] += tiltA * (pulse - tiltState_[v]);
            src += tiltState_[v];
        }
        src /= static_cast<float>(singers);
        const float breathNoise = noise() * in.breath * 0.35f * (singPhase_[0] < 0.5 ? 1.0f : 0.4f);
        const float aspiration = ph == Ph::H || (ph >= Ph::P && ph <= Ph::J && noiseT > 0 && local > 0.75) ? noise() * noiseAmp_2 * 1.5f : 0.0f;
        float x = src * voiceAmp_ + breathNoise * voiceAmp_ + aspiration;
        for (auto& f : fm_) { const float y = f.a * x + f.b * f.y1 + f.c * f.y2; f.y2 = f.y1; f.y1 = y; x = y; }
        float fric = 0;
        if (noiseAmp_2 > 1e-4f && ph != Ph::H) { float lp, bp; f2_.process(noise(), lp, bp); fric = bp * noiseAmp_2 * 0.5f; }
        out[i] += (x * 0.065f + fric * 0.15f) * (0.35f + 0.65f * vel_) * envNext();
    }
}

namespace {
// PolyBLEP residual for a discontinuity at phase 0.
inline double blep(double t, double dt) noexcept
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0; }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return t * t + t + t + 1.0; }
    return 0.0;
}
inline double wrap(double x) noexcept { return x - std::floor(x); }
} // namespace

void Voice::renderSynth(float* out, int n) noexcept
{
    const Instrument& in = *inst_;
    const SynthPatch& p = in.synth;
    const float level = 0.4f + 0.6f * vel_;
    const int u = std::clamp(p.unison, 1, 3);
    const float uNorm = 1.0f / std::sqrt(static_cast<float>(u));
    const double keyScale = std::pow(freq_ / 261.63, static_cast<double>(p.keyTrack));
    const float envDepth = p.envAmount * (0.4f + 0.6f * vel_);
    auto filterStep = [&](int i, float fe) {
        if ((i & 7) == 0) f1_.set(p.cutoff * keyScale * std::exp2(static_cast<double>(envDepth * fe)), p.resonance, sr_);
    };

    switch (in.engine) {
        case SoundEngine::Analog: {
            const double pw = std::clamp(static_cast<double>(p.pulseWidth), 0.05, 0.95);
            for (int i = 0; i < n && active_; ++i) {
                const float fe = fenv_.next();
                filterStep(i, fe);
                double osc = 0;
                for (int k = 0; k < u; ++k) {
                    const double t = uPhase_[k], dt = uInc_[k];
                    if (p.saw != 0) osc += p.saw * (2.0 * t - 1.0 - blep(t, dt));
                    if (p.square != 0) osc += p.square * ((t < pw ? 1.0 : -1.0) + blep(t, dt) - blep(wrap(t + 1.0 - pw), dt));
                    uPhase_[k] = wrap(t + dt);
                }
                float x = static_cast<float>(osc) * uNorm;
                if (p.sub != 0) { x += p.sub * static_cast<float>(std::sin(kTwoPi * subPhase_)); subPhase_ = wrap(subPhase_ + 0.5 * uInc_[0]); }
                if (p.noise != 0) x += p.noise * noise();
                float lp, bp;
                f1_.process(x, lp, bp);
                out[i] += std::tanh(lp * 0.9f) * 0.3f * level * envNext();
            }
            break;
        }
        case SoundEngine::Wavetable: {
            using W = Wavetables;
            const double maxH = sr_ * 0.45 / freq_;
            const int lvl = maxH >= 512 ? 0 : std::clamp(static_cast<int>(std::ceil(std::log2(512.0 / std::max(1.0, maxH)))), 0, W::kLevels - 1);
            const int table = std::clamp(p.table, 0, W::kTables - 1);
            const double lfoInc = p.lfoRate / sr_;
            for (int i = 0; i < n && active_; ++i) {
                const float fe = fenv_.next();
                if (p.filter) filterStep(i, fe);
                const double pos = std::clamp(p.position + p.positionEnv * posEnv_ + p.lfoDepth * std::sin(kTwoPi * lfoPhase_), 0.0, 1.0) * (W::kFrames - 1);
                posEnv_ *= posCoeff_;
                lfoPhase_ = wrap(lfoPhase_ + lfoInc);
                const int f0 = std::min(static_cast<int>(pos), W::kFrames - 2);
                const float ff = static_cast<float>(pos - f0);
                const float* a = tables_->frame(table, f0, lvl);
                const float* b = tables_->frame(table, f0 + 1, lvl);
                float x = 0;
                for (int k = 0; k < u; ++k) {
                    const double idx = uPhase_[k] * W::kLen;
                    const int j = static_cast<int>(idx);
                    const float fr = static_cast<float>(idx - j);
                    const float va = a[j] + fr * (a[j + 1] - a[j]);
                    const float vb = b[j] + fr * (b[j + 1] - b[j]);
                    x += va + ff * (vb - va);
                    uPhase_[k] = wrap(uPhase_[k] + uInc_[k]);
                }
                x *= uNorm;
                if (p.filter) { float lp, bp; f1_.process(x, lp, bp); x = lp; }
                out[i] += x * 0.26f * level * envNext();
            }
            break;
        }
        case SoundEngine::FM: {
            const double inc = freq_ / sr_;
            for (int i = 0; i < n && active_; ++i) {
                const float idx = p.index * (p.indexSustain + (1.0f - p.indexSustain) * idxEnv_) * (0.4f + 0.6f * vel_);
                idxEnv_ *= idxCoeff_;
                const float m = static_cast<float>(std::sin(kTwoPi * phase_[1] + p.feedback * fmPrev_));
                fmPrev_ = m;
                float m2 = 0;
                if (p.ratio2 > 0) {
                    m2 = p.index2 * idx2Env_ * vel_ * static_cast<float>(std::sin(kTwoPi * phase_[2]));
                    idx2Env_ *= idx2Coeff_;
                    phase_[2] = wrap(phase_[2] + inc * p.ratio2);
                }
                const float c = static_cast<float>(std::sin(kTwoPi * phase_[0] + idx * m + m2));
                phase_[0] = wrap(phase_[0] + inc);
                phase_[1] = wrap(phase_[1] + inc * p.ratio);
                out[i] += c * 0.18f * level * envNext();
            }
            break;
        }
        case SoundEngine::Additive: {
            const bool sustained = p.harmonicFade <= 0;
            for (int i = 0; i < n && active_; ++i) {
                float s = 0;
                for (int m = 0; m < numModes_; ++m) {
                    const float re = mRe_[m] * mCr_[m] - mIm_[m] * mCi_[m];
                    mIm_[m] = mRe_[m] * mCi_[m] + mIm_[m] * mCr_[m];
                    mRe_[m] = re;
                    s += mIm_[m];
                }
                if (sustained && (t_ & 255) == 0) // keep the phasors from drifting in level
                    for (int m = 0; m < numModes_; ++m) {
                        const float now = std::hypot(mRe_[m], mIm_[m]);
                        if (now > 0) { mRe_[m] *= mGain_[m] / now; mIm_[m] *= mGain_[m] / now; }
                    }
                out[i] += s * addLevel_ * 0.22f * level * envNext();
            }
            break;
        }
        case SoundEngine::Granular: {
            const AudioData& d = *zone_->data;
            const size_t frames = d.frames();
            const bool stereo = d.right.size() == frames;
            const double inc = (freq_ / zone_->rootHz) * (d.sampleRate / sr_);
            const int len = std::max(16, static_cast<int>(p.grainMs * 0.001 * sr_));
            const double span = static_cast<double>(len) * inc + 4.0;
            if (span >= static_cast<double>(frames)) { active_ = false; break; }
            const double interval = sr_ / std::max(1.0f, p.density);
            const float norm = 1.0f / std::sqrt(std::max(1.0f, p.density * p.grainMs * 0.001f));
            const double scanInc = p.scan / sr_;
            for (int i = 0; i < n && active_; ++i) {
                grainTimer_ -= 1.0;
                if (grainTimer_ <= 0) {
                    grainTimer_ += interval * (0.75 + 0.25 * noise());
                    for (auto& g : grains_)
                        if (!g.on) {
                            const double at = wrap(scanPos_ + p.spray * 0.5 * noise());
                            g.pos = at * (static_cast<double>(frames) - span);
                            g.inc = inc * (1.0 + 0.002 * noise());
                            g.age = 0; g.len = len; g.on = true;
                            break;
                        }
                }
                scanPos_ = wrap(scanPos_ + scanInc);
                float s = 0;
                for (auto& g : grains_) {
                    if (!g.on) continue;
                    const size_t j = static_cast<size_t>(g.pos);
                    const float fr = static_cast<float>(g.pos - static_cast<double>(j));
                    const float x0 = stereo ? 0.5f * (d.left[j] + d.right[j]) : d.left[j];
                    const float x1 = stereo ? 0.5f * (d.left[j + 1] + d.right[j + 1]) : d.left[j + 1];
                    const float w = 0.5f - 0.5f * static_cast<float>(std::cos(kTwoPi * g.age / g.len));
                    s += (x0 + fr * (x1 - x0)) * w;
                    g.pos += g.inc;
                    if (++g.age >= g.len) g.on = false;
                }
                out[i] += s * norm * zone_->gain * 0.9f * level * envNext();
            }
            break;
        }
        default: break;
    }
}

} // namespace ohm
