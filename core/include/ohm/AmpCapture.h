#pragma once
// Amp captures: a small neural network learns how a real amp (or pedal, or a
// whole rig with its cabinet and mic) changes a dry guitar signal, from a dry
// recording and the same performance through the amp. The model is a
// multilayer perceptron over the last few milliseconds of input plus slow
// level and tone states (so it learns gain, clipping, sag and bright or dark
// voicing), followed by a short FIR filter fitted by least squares for the
// cabinet's tone. It runs as the "Amp Capture" effect.

#include "ohm/Json.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ohm {

class FxUnit; // Effects.h

struct CaptureModel {
    static constexpr int kWindow = 24;  // raw input samples seen
    static constexpr int kStates = 4;   // three low-passed inputs and a level envelope
    static constexpr int kInputs = kWindow + kStates;
    static constexpr int kHidden1 = 16, kHidden2 = 8;
    static constexpr int kFir = 256;

    std::string name;
    double sampleRate = 48000.0;
    float inputScale = 1.0f;   // dry signal -> network input
    float outputScale = 1.0f;  // network output -> level
    std::vector<float> w1, b1, w2, b2, w3; // weights (row-major: out x in)
    float b3 = 0.0f;
    std::vector<float> fir;    // kFir taps
    double trainError = 1.0;   // error-to-signal ratio on the recording (0 = perfect)

    bool valid() const noexcept;
    Json toJson() const;
    static bool fromJson(const Json& j, CaptureModel& out);
};

// Runs a model, one sample at a time (also what the effect uses).
class CaptureRunner {
public:
    explicit CaptureRunner(std::shared_ptr<const CaptureModel> model = nullptr);
    void reset() noexcept;
    float process(float x) noexcept;
    bool ready() const noexcept { return model_ != nullptr; }
private:
    std::shared_ptr<const CaptureModel> model_;
    std::vector<float> window_, firBuf_;
    size_t firPos_ = 0;
    float lp1_ = 0, lp2_ = 0, lp3_ = 0, env_ = 0;
    float c1_ = 0, c2_ = 0, c3_ = 0, ce_ = 0;
};

struct CaptureOptions {
    double seconds = 12.0;   // how long to train (the result improves for longer)
    int seed = 1;
};

// Finds the delay (in samples, 0..maxLag) of `wet` behind `dry`.
int captureLatency(const std::vector<float>& dry, const std::vector<float>& wet, int maxLag);

// Trains a capture from a dry signal and the same signal through the amp, both
// mono at `sampleRate` and lined up (see captureLatency). `progress` (0..1)
// may return false to cancel; then the result is not valid.
CaptureModel trainCapture(const std::vector<float>& dry, const std::vector<float>& wet, double sampleRate,
                          const CaptureOptions& options = {}, const std::function<bool(double)>& progress = {});

// A signal to send through an amp to capture it (about 40 s): plucked notes
// and chords at every level, palm-muted chugs, sweeps and silence.
std::vector<float> captureTestSignal(double sampleRate);

// The song's captures, by name, for the effects to find (set by the app when a
// song loads or a capture is made).
void setCaptureLibrary(std::map<std::string, std::shared_ptr<const CaptureModel>> library);
std::shared_ptr<const CaptureModel> findCapture(const std::string& name);

// The "Amp Capture" effect: the capture named by the slot's file.
std::unique_ptr<FxUnit> makeCaptureUnit();

} // namespace ohm
