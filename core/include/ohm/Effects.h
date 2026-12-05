#pragma once
// Insert effects and the amp rig. Every effect has a plain, generic name
// (Overdrive, Delay, Clean Amp, 4x12 Closed Back...). Effects run on the audio
// thread inside a track's chain; their parameters are atomics, so turning a
// knob never rebuilds the chain or cuts a delay or reverb tail.

#include "ohm/Instruments.h"
#include "ohm/Project.h"

#include <array>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ohm {

constexpr int kMaxFxParams = 8;
struct AudioData; // Engine.h
using AudioPool = std::map<std::string, std::shared_ptr<const AudioData>>;

struct FxParamInfo {
    std::string id, name;
    float min = 0, max = 1, def = 0;
    std::string unit;                 // "dB", "ms", "Hz", "s", "%", "x" or ""
    std::vector<std::string> choices; // a choice parameter: value = index
    bool isChoice() const noexcept { return !choices.empty(); }
    // Frequencies and times move in ratios (log scale) under modulation.
    bool isLog() const noexcept { return min > 0 && (unit == "Hz" || unit == "ms" || unit == "s"); }
};

struct FxInfo {
    std::string id, name, category; // Dynamics, EQ, Drive, Filter, Amp, Color, Modulation, Time, Utility
    std::string description;
    std::vector<FxParamInfo> params;
    int paramIndex(std::string_view id) const noexcept;
};

// Every effect OHMPACKS has, in menu order.
const std::vector<FxInfo>& fxCatalog();
const FxInfo* findFx(std::string_view id) noexcept;

// A slot with every parameter of its effect (defaults for the missing ones).
FxSlot makeFxSlot(std::string_view id);
double fxParam(const FxSlot& slot, std::string_view param); // value or the default

// A ready-made chain with a generic name ("Crunch Rhythm", "Vocal Chain"...).
struct FxPreset {
    std::string name, description;
    std::vector<FxSlot> chain;
    std::string group = "Guitar"; // "Guitar", "Mix" or "Master"
};
const std::vector<FxPreset>& fxPresets();
// The chain a new track gets (the amp rig for guitars, empty for most instruments).
std::vector<FxSlot> defaultChainFor(const Instrument& instrument);

// ---------------------------------------------------------------- modulators

const std::vector<std::string>& lfoShapeNames(); // Sine, Triangle, Square, Saw Up, Saw Down, Random, Smooth Random
const std::vector<std::string>& lfoSyncNames();  // Free, 4 Bars ... 1/8 triplet
double lfoSyncBeats(int sync) noexcept;          // length of one cycle in beats, 0 = free
// One LFO cycle: phase 0..1 -> -1..1. Random shapes step from `held` to `next`.
float lfoShape(int shape, double phase, float held, float next) noexcept;
constexpr int kMaxModulators = 8;
constexpr int kMaxFxMods = 4; // modulation routes per effect

// ---------------------------------------------------------------- processing

class FxUnit {
public:
    virtual ~FxUnit() = default;
    virtual void prepare(double sampleRate) = 0;              // UI thread: allocates
    virtual void process(float* l, float* r, int n) noexcept = 0;
    virtual void reset() noexcept {}
    // UI thread, after prepare(): effects that need more than knobs (an impulse
    // response) read the slot's file and choices here. The pool may be null.
    virtual void load(const FxSlot&, const AudioPool*) {}

    std::array<std::atomic<float>, kMaxFxParams> params{};
    std::atomic<bool> enabled{true};
    const std::atomic<double>* tempo = nullptr; // the song's BPM, for synced delays
    float fade = 1.0f;                           // audio thread: bypass crossfade

    // Modulation. Routes are set on the UI thread; `mod` is the audio thread's
    // current offset per parameter, as a fraction of its range.
    struct Route {
        std::atomic<int> param{-1}, source{-1};
        std::atomic<float> amount{0.0f};
    };
    std::array<Route, kMaxFxMods> routes{};
    std::array<float, kMaxFxParams> mod{};
    std::array<float, kMaxFxParams> lo{}, hi{};
    std::array<bool, kMaxFxParams> logScale{};
    // The value the effect uses: the knob plus its modulation, within range.
    float param(int i) const noexcept
    {
        const size_t k = static_cast<size_t>(i);
        const float v = params[k].load(std::memory_order_relaxed);
        if (std::fabs(mod[k]) < 1e-9f || hi[k] <= lo[k]) return v;
        if (logScale[k]) return std::clamp(v * std::exp(mod[k] * std::log(hi[k] / lo[k])), lo[k], hi[k]);
        return std::clamp(v + mod[k] * (hi[k] - lo[k]), lo[k], hi[k]);
    }
protected:
    float p(int i) const noexcept { return param(i); }
    double sr = 48000.0;
};
std::unique_ptr<FxUnit> makeFxUnit(std::string_view id);
// The shared send reverb: a hall that outputs only the reverb.
std::unique_ptr<FxUnit> makeSendReverb(double sampleRate);

// Impulse responses. Built-in cabinets are the Cabinet effect's models
// captured as IRs; spaces are synthesized rooms with generic names.
const std::vector<std::string>& irCabinetModels(); // the cabinets, "User IR", then the recorded cabinets
constexpr int kIrCabUser = 6;          // IR Cabinet model: the song's own IR file
constexpr int kIrCabRecorded = 7;      // first recorded cabinet (sound pack "cabinets"); 6 of them
// Recorded cabinet k (0-based) as an impulse at this rate; empty when its sound pack is missing.
std::vector<float> recordedCabinetImpulse(int k, double sampleRate);
const std::vector<std::string>& reverbSpaces();    // Small Room ... then "User IR"
std::vector<float> cabinetImpulse(int model, int mic, double sampleRate);
void spaceImpulse(int space, double sampleRate, std::vector<float>& left, std::vector<float>& right);
// A user IR from the pool at the given rate (mono: the channels averaged), peak-safe; empty if missing.
std::vector<float> poolImpulse(const AudioPool* pool, const std::string& file, double sampleRate, int channel = -1);

// The effects of one track, in order.
class FxChain {
public:
    FxChain(const std::vector<FxSlot>& slots, double sampleRate, const AudioPool* pool = nullptr);
    // UI thread: new parameter values for the same chain (same effect ids in the same order).
    // modulatorIds: the song's modulators in order, to resolve the slots' routes.
    void update(const std::vector<FxSlot>& slots, double bpm, const std::vector<std::string>& modulatorIds = {});
    // Audio thread: the modulators' current values (count may be 0), before process().
    void modulate(const float* values, int count) noexcept;
    void process(float* l, float* r, int n) noexcept;
    const std::string& signature() const noexcept { return signature_; }
    static std::string signatureOf(const std::vector<FxSlot>& slots, double sampleRate);
    size_t size() const noexcept { return units_.size(); }
private:
    std::vector<std::unique_ptr<FxUnit>> units_;
    std::atomic<double> tempo_{120.0};
    std::string signature_;
};

// Chains kept between compiles so that editing never resets an effect.
struct FxCache {
    double sampleRate = 48000.0;
    const AudioPool* pool = nullptr; // user impulse responses
    std::vector<std::pair<std::string, std::shared_ptr<FxChain>>> chains; // by track id
    std::shared_ptr<FxChain> chainFor(const std::string& trackId, const std::vector<FxSlot>& slots, double bpm,
                                      const std::vector<std::string>& modulatorIds = {});
};

// A whole buffer through a chain (offline, tests and rendering).
void processOffline(FxChain& chain, std::vector<float>& left, std::vector<float>& right);

} // namespace ohm
