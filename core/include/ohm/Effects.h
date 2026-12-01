#pragma once
// Insert effects and the amp rig. Every effect has a plain, generic name
// (Overdrive, Delay, Clean Amp, 4x12 Closed Back...). Effects run on the audio
// thread inside a track's chain; their parameters are atomics, so turning a
// knob never rebuilds the chain or cuts a delay or reverb tail.

#include "ohm/Instruments.h"
#include "ohm/Project.h"

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ohm {

constexpr int kMaxFxParams = 8;

struct FxParamInfo {
    std::string id, name;
    float min = 0, max = 1, def = 0;
    std::string unit;                 // "dB", "ms", "Hz", "%" or ""
    std::vector<std::string> choices; // a choice parameter: value = index
    bool isChoice() const noexcept { return !choices.empty(); }
};

struct FxInfo {
    std::string id, name, category; // category: Dynamics, EQ, Drive, Amp, Modulation, Time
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
};
const std::vector<FxPreset>& fxPresets();
// The chain a new track gets (the amp rig for guitars, empty for most instruments).
std::vector<FxSlot> defaultChainFor(const Instrument& instrument);

// ---------------------------------------------------------------- processing

class FxUnit {
public:
    virtual ~FxUnit() = default;
    virtual void prepare(double sampleRate) = 0;              // UI thread: allocates
    virtual void process(float* l, float* r, int n) noexcept = 0;
    virtual void reset() noexcept {}

    std::array<std::atomic<float>, kMaxFxParams> params{};
    std::atomic<bool> enabled{true};
    const std::atomic<double>* tempo = nullptr; // the song's BPM, for synced delays
    float fade = 1.0f;                           // audio thread: bypass crossfade
protected:
    float p(int i) const noexcept { return params[static_cast<size_t>(i)].load(std::memory_order_relaxed); }
    double sr = 48000.0;
};
std::unique_ptr<FxUnit> makeFxUnit(std::string_view id);
// The shared send reverb: a hall that outputs only the reverb.
std::unique_ptr<FxUnit> makeSendReverb(double sampleRate);

// The effects of one track, in order.
class FxChain {
public:
    FxChain(const std::vector<FxSlot>& slots, double sampleRate);
    // UI thread: new parameter values for the same chain (same effect ids in the same order).
    void update(const std::vector<FxSlot>& slots, double bpm);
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
    std::vector<std::pair<std::string, std::shared_ptr<FxChain>>> chains; // by track id
    std::shared_ptr<FxChain> chainFor(const std::string& trackId, const std::vector<FxSlot>& slots, double bpm);
};

// A whole buffer through a chain (offline, tests and rendering).
void processOffline(FxChain& chain, std::vector<float>& left, std::vector<float>& right);

} // namespace ohm
