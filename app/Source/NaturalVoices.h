#pragma once
// The natural (neural) voices of Speak Text: Supertonic 3, a text-to-speech
// model that runs on this computer with ONNX Runtime. The voices are one
// download (about 129 MB, once); after that nothing leaves the computer.
//
// Builds without ONNX Runtime (iPhone, iPad, Android) have supported() == false
// and Speak Text offers only the built-in formant voice there.

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include "ohm/Engine.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>

struct NaturalSpeechSettings {
    std::string language = "id";     // ohm::naturalLanguages() code
    std::string voice = "woman-1";   // ohm::naturalVoices() id
    double rate = 1.0;               // 0.5 (slow) .. 2 (fast)
    double pitch = 0.0;              // semitones from the voice's own
};

class NaturalVoices final : private juce::Thread {
public:
    NaturalVoices();
    ~NaturalVoices() override;

    static bool supported() noexcept;
    static juce::File folder();                  // where the download is installed
    static bool installedIn(const juce::File& dir);
    bool installed() const { return installedIn(folder()); }
    static juce::int64 downloadBytes() noexcept;
    static juce::String licenseSummary();        // shown before the download
    static juce::String licenseUrl();

    // One job at a time, in the background; callbacks come on the message thread
    // (and not at all after this object is gone). False when a job is running.
    bool download(std::function<void(float)> progress, std::function<void(bool ok, juce::String error)> done);
    bool speak(const std::string& text, const NaturalSpeechSettings& settings, std::function<void(float)> progress,
               std::function<void(std::shared_ptr<ohm::AudioData>, juce::String error)> done);
    void cancel();   // the running job ends with an error ("Cancelled.")
    bool busy() const noexcept { return working.load(); }
    bool remove();   // deletes the download
    void unload();   // frees the model's memory (loads again when needed)

    // Checks and unpacks a downloaded archive into `target` (any thread).
    static bool install(const juce::File& archive, const juce::File& target, const std::atomic<bool>& stop, juce::String& error);
    // Downloads and installs on the calling thread.
    bool downloadNow(const juce::File& target, const std::function<void(float)>& progress, juce::String& error);
    // Speaks on the calling thread. Null and an error when it cannot.
    std::shared_ptr<ohm::AudioData> speakNow(const juce::File& voices, const std::string& text, const NaturalSpeechSettings& settings,
                                             const std::function<void(float)>& progress, juce::String& error);

private:
    struct Model;
    void run() override;
    bool start(std::function<void()> work);
    bool fetch(const juce::File& to, const std::function<void(float)>& progress, juce::String& error);

    std::function<void()> job;               // set while no job runs, taken by the thread
    std::atomic<bool> working{false}, stopping{false};
    juce::CriticalSection modelLock;
    std::shared_ptr<Model> model;
    juce::CriticalSection streamLock;
    juce::WebInputStream* stream = nullptr;  // the download in progress, so cancel() can interrupt it
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
};
