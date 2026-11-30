#pragma once
// Phase 0 "hello audio": choose an audio device, play a tuned sine through a
// smoothed gain fader, show a level meter. Proves the audio path, the
// threading model (atomics only between UI and audio thread) and the tuning
// engine (Pelog, Slendro, Maqam...) on every platform.

#include <juce_audio_utils/juce_audio_utils.h>

#include "ohm/Dsp.h"
#include "ohm/Tuning.h"

class MainComponent final : public juce::AudioAppComponent,
                            private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override;
    void releaseResources() override {}

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void updateFrequency();

    // Shared with the audio thread (written by UI, read by audio).
    std::atomic<float> targetGain{0.0f};
    std::atomic<double> frequencyHz{261.6256};
    std::atomic<bool> playing{false};

    // Audio-thread state.
    ohm::SineOsc osc;
    ohm::Smoother gainSmoother;
    ohm::PeakMeter meter;

    // UI.
    juce::AudioDeviceSelectorComponent deviceSelector;
    juce::TextButton playButton{"Play"};
    juce::Slider gainSlider, degreeSlider;
    juce::ComboBox tuningBox, keyBox;
    juce::Label gainLabel{{}, "Volume"}, degreeLabel{{}, "Scale step"}, tuningLabel{{}, "Scale / Tuning"},
                keyLabel{{}, "Key"}, noteLabel;
    float meterLevel = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
