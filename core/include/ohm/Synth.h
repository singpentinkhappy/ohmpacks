#pragma once
// Synth voices for the built-in instruments. Real-time safe: every buffer is
// allocated in prepare(), nothing allocates or locks while rendering.

#include "ohm/Instruments.h"
#include "ohm/Singing.h"

#include <cstdint>
#include <memory>

namespace ohm {

struct VoiceStart {
    const Instrument* instrument = nullptr;
    double frequency = 261.63;   // Hz (ignored by drums)
    float velocity = 0.8f;       // 0..1
    int row = 0;                 // drum row
    int64_t gateSamples = -1;    // note length, -1 = hold until release()
    int track = 0;               // mixer channel the voice plays into
    uint32_t tag = 0;            // identifies live notes for release()
    // Singing voices
    Syllable syllable;           // what to sing on this note
    double prevFrequency = 0;    // the note sung just before (legato), 0 = none
    double upperFrequency = 0;   // next step up the scale (for ornaments)
};

class Voice {
public:
    static constexpr int kDelaySize = 8192; // Karplus-Strong / bore delay line (power of two)
    static constexpr int kModes = 16;       // modal physical models

    void prepare(double sampleRate);
    void start(const VoiceStart& s);
    void release() noexcept;          // note off
    void kill() noexcept { active_ = false; }
    // Adds this voice's mono output to out[0..n).
    void render(float* out, int n) noexcept;

    bool active() const noexcept { return active_; }
    bool releasing() const noexcept { return stage_ == Stage::Release; }
    int track() const noexcept { return track_; }
    uint32_t tag() const noexcept { return tag_; }
    uint64_t startOrder() const noexcept { return order_; }
    void setStartOrder(uint64_t o) noexcept { order_ = o; }

private:
    enum class Stage { Attack, Hold, Release };
    struct Resonator { // exponentially decaying sine (rotating phasor)
        float re = 0, im = 0, cr = 1, ci = 0;
        void set(double hz, double decaySec, float amp, double sr) noexcept;
        float tick() noexcept { const float r = re * cr - im * ci; im = re * ci + im * cr; re = r; return im; }
    };
    struct Svf { // TPT state-variable filter
        float g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
        void set(double hz, double q, double sr) noexcept;
        void process(float x, float& lp, float& bp) noexcept;
    };

    float envNext() noexcept;
    void startModes(const Instrument& in, float level) noexcept;
    void setModeDecays(double scale) noexcept; // re-tune every mode's decay (damping on release)
    void retuneModes(double ratio) noexcept;     // pitch glide: move every mode, keep its decay
    float tickModes(float x) noexcept;
    float readDelay(const float* buf, int mask, int writePos, float delay) const noexcept;
    float noise() noexcept { seed_ ^= seed_ << 13; seed_ ^= seed_ >> 17; seed_ ^= seed_ << 5; return static_cast<float>(static_cast<int32_t>(seed_)) * 4.6566e-10f; }
    float saw(double& phase, double inc) noexcept;

    double sr_ = 48000.0;
    const Instrument* inst_ = nullptr;
    bool active_ = false;
    int track_ = 0;
    uint32_t tag_ = 0;
    uint64_t order_ = 0;
    uint32_t seed_ = 0x9e3779b9u;

    // Envelope.
    Stage stage_ = Stage::Attack;
    float env_ = 0, attackInc_ = 1, holdCoeff_ = 1, sustain_ = 1, releaseCoeff_ = 0.999f;
    int64_t gate_ = -1, t_ = 0;

    // Engine state.
    double freq_ = 261.63, phase_[3] = {0, 0, 0}, vibPhase_ = 0;
    float vel_ = 0.8f;
    Resonator res_[8];
    int numRes_ = 0;
    Svf f1_, f2_, f3_;
    float cutoffEnv_ = 0, cutoffCoeff_ = 0;
    // Pluck.
    std::unique_ptr<float[]> delay_;
    int writePos_ = 0;
    float delaySamples_ = 100, feedback_ = 0.99f, bright_ = 0.7f;
    // Modal bank (Bar, Gong, membrane drums): z' = p z + g x, output Im(z).
    float mRe_[kModes]{}, mIm_[kModes]{}, mCr_[kModes]{}, mCi_[kModes]{}, mGain_[kModes]{};
    double mHz_[kModes]{}, mDecay_[kModes]{};
    int numModes_ = 0;
    int malletLen_ = 0;           // samples of the mallet force pulse still to feed
    float malletAmp_ = 0;
    double glideNow_ = 1, glideCoeff_ = 1, appliedGlide_ = 1, bloomEnv_ = 0, bloomCoeff_ = 0;
    // Pipe (tuned bore loop driven by the air jet).
    float lpState_ = 0, dcX_ = 0, dcY_ = 0, breath_ = 0;
    // Sampler (user samplers and recorded sound-pack instruments).
    bool startSample(const VoiceStart& s) noexcept; // false: no sample for this note
    void renderSample(float* out, int n) noexcept;
    const SamplerZone* zone_ = nullptr;
    double samplePos_ = 0, sampleInc_ = 1;
    float sampleGain_ = 0;
    bool sampling_ = false; // this note plays a recording
    // Pluck body.
    Svf body1_, body2_;
    // Synth engines.
    struct Adsr { // filter envelope
        int stage = 0; float value = 0, inc = 1, dCoeff = 0, sus = 0, rCoeff = 0;
        float next() noexcept
        {
            if (stage == 0) { value += inc; if (value >= 1) { value = 1; stage = 1; } }
            else if (stage == 1) value = sus + (value - sus) * dCoeff;
            else value *= rCoeff;
            return value;
        }
    };
    struct Grain { double pos = 0, inc = 1; int age = 0, len = 0; bool on = false; };
    static constexpr int kGrains = 24;
    Adsr fenv_;
    double uPhase_[3] = {0, 0, 0}, uInc_[3] = {1, 1, 1}, subPhase_ = 0, lfoPhase_ = 0;
    float fmPrev_ = 0, posEnv_ = 0, posCoeff_ = 0, idxEnv_ = 0, idxCoeff_ = 0, idx2Env_ = 0, idx2Coeff_ = 0;
    float addLevel_ = 0;
    Grain grains_[kGrains];
    double scanPos_ = 0, grainTimer_ = 0;
    const Wavetables* tables_ = nullptr;
    void renderSynth(float* out, int n) noexcept;
    // Singing.
    struct Formant { float a = 0, b = 0, c = 0, y1 = 0, y2 = 0; };
    struct Seg { Ph ph = Ph::None; int64_t len = 0; };
    void startSing(const VoiceStart& s) noexcept;
    void renderSing(float* out, int n) noexcept;
    Formant fm_[5];
    float fCur_[5]{}, bCur_[5]{};
    Seg onset_[8], coda_[8];
    int numOnset_ = 0, numCoda_ = 0;
    int64_t onsetLen_ = 0, codaLen_ = 0, relAt_ = -1;
    Ph vowel_ = Ph::A;
    double prevHz_ = 0, upperHz_ = 0, singPhase_[3] = {0, 0, 0}, driftCents_ = 0, pitchCents_ = 0;
    float voiceAmp_ = 0, noiseAmp_2 = 0, tiltState_[3] = {0, 0, 0}, centsTarget_ = 0;

    // Drums.
    float toneAmp_ = 0, toneDecay_ = 0, noiseAmp_ = 0, noiseDecay_ = 0, dropEnv_ = 0, dropCoeff_ = 0, toneHz_ = 0, drop_ = 1;
};

} // namespace ohm
