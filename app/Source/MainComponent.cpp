#include "MainComponent.h"

namespace {
const juce::Colour kBg{0xff131418}, kPanel{0xff1b1d23}, kBrass{0xffd9a944}, kInk{0xffece7dc}, kMute{0xff9b9ca6};
const juce::String kDot = juce::String::fromUTF8("  \xc2\xb7  ");
const char* kKeys[] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
} // namespace

MainComponent::MainComponent()
    : deviceSelector(deviceManager, 0, 2, 0, 2, false, false, true, false)
{
    addAndMakeVisible(deviceSelector);

    playButton.setClickingTogglesState(true);
    playButton.setColour(juce::TextButton::buttonOnColourId, kBrass);
    playButton.onClick = [this] {
        playing.store(playButton.getToggleState());
        playButton.setButtonText(playButton.getToggleState() ? "Stop" : "Play");
    };
    addAndMakeVisible(playButton);

    gainSlider.setRange(0.0, 1.0, 0.001);
    gainSlider.setValue(0.25);
    gainSlider.onValueChange = [this] { targetGain.store(static_cast<float>(gainSlider.getValue())); };
    targetGain.store(0.25f);
    addAndMakeVisible(gainSlider);

    int id = 1;
    for (const auto& t : ohm::builtInTunings())
        tuningBox.addItem(juce::String::fromUTF8(t.name.c_str()), id++);
    tuningBox.setSelectedId(6, juce::dontSendNotification); // Pelog by default
    tuningBox.onChange = [this] { updateFrequency(); };
    addAndMakeVisible(tuningBox);

    for (int k = 0; k < 12; ++k) keyBox.addItem(kKeys[k], k + 1);
    keyBox.setSelectedId(3, juce::dontSendNotification);    // D
    keyBox.onChange = [this] { updateFrequency(); };
    addAndMakeVisible(keyBox);

    degreeSlider.setRange(-7.0, 14.0, 1.0);
    degreeSlider.setValue(0.0);
    degreeSlider.onValueChange = [this] { updateFrequency(); };
    addAndMakeVisible(degreeSlider);

    for (auto* l : {&gainLabel, &degreeLabel, &tuningLabel, &keyLabel, &noteLabel}) {
        l->setColour(juce::Label::textColourId, kMute);
        addAndMakeVisible(l);
    }
    noteLabel.setColour(juce::Label::textColourId, kBrass);

    updateFrequency();
    setSize(980, 640);

    // Ask for the microphone where the OS requires it, then open 2 outputs.
    if (juce::RuntimePermissions::isRequired(juce::RuntimePermissions::recordAudio)
        && !juce::RuntimePermissions::isGranted(juce::RuntimePermissions::recordAudio))
        juce::RuntimePermissions::request(juce::RuntimePermissions::recordAudio,
                                          [this](bool granted) { setAudioChannels(granted ? 2 : 0, 2); });
    else
        setAudioChannels(0, 2);

    startTimerHz(30);
}

MainComponent::~MainComponent()
{
    stopTimer();
    shutdownAudio();
}

void MainComponent::updateFrequency()
{
    const auto& list = ohm::builtInTunings();
    const auto idx = static_cast<size_t>(juce::jlimit(1, static_cast<int>(list.size()), tuningBox.getSelectedId()) - 1);
    const auto& tuning = list[idx];
    const int key = keyBox.getSelectedId() - 1;
    const int degree = static_cast<int>(degreeSlider.getValue());
    const double hz = tuning.frequency(degree, key, 0);
    frequencyHz.store(hz);

    const int n = tuning.notesPerOctave();
    const int i = ((degree % n) + n) % n;
    juce::String step = tuning.degreeNames.empty() ? juce::String(i + 1) : juce::String(tuning.degreeNames[static_cast<size_t>(i)]);
    noteLabel.setText("Step " + step + kDot + juce::String(hz, 2) + " Hz" + kDot + juce::String(tuning.cents[static_cast<size_t>(i)], 0) + " cents",
                      juce::dontSendNotification);
}

void MainComponent::prepareToPlay(int, double sampleRate)
{
    osc.prepare(sampleRate);
    gainSmoother.prepare(sampleRate, 20.0);
    gainSmoother.snap(0.0f);
    meter.prepare(sampleRate);
}

void MainComponent::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    // Real-time thread: atomics only, no allocation, no locks.
    osc.setFrequency(frequencyHz.load(std::memory_order_relaxed));
    gainSmoother.setTarget(playing.load(std::memory_order_relaxed) ? targetGain.load(std::memory_order_relaxed) : 0.0f);

    auto* buffer = info.buffer;
    const int chans = buffer->getNumChannels();
    for (int s = 0; s < info.numSamples; ++s) {
        const float v = osc.next() * gainSmoother.next();
        meter.push(v);
        for (int c = 0; c < chans; ++c)
            buffer->setSample(c, info.startSample + s, v);
    }
    meter.publish();
}

void MainComponent::timerCallback()
{
    meterLevel = meter.read();
    repaint(getLocalBounds().removeFromTop(90));
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(kBg);
    auto top = getLocalBounds().removeFromTop(90).reduced(16, 12);

    g.setColour(kBrass);
    g.fillEllipse(top.getX() + 0.0f, top.getY() + 8.0f, 24.0f, 24.0f);
    g.setColour(kInk);
    g.setFont(juce::FontOptions(26.0f, juce::Font::bold));
    g.drawText("OHMPACKS", top.withTrimmedLeft(34).removeFromTop(40), juce::Justification::centredLeft);
    g.setColour(kMute);
    g.setFont(juce::FontOptions(14.0f));
    g.drawText("Phase 0" + kDot + "audio engine check", top.withTrimmedLeft(34).withTrimmedTop(40), juce::Justification::centredLeft);

    // Level meter.
    auto m = top.removeFromRight(260).withSizeKeepingCentre(260, 14).toFloat();
    g.setColour(kPanel);
    g.fillRoundedRectangle(m, 7.0f);
    const float db = ohm::PeakMeter::toDb(meterLevel);
    const float frac = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff3fd68c), m.getX(), 0, juce::Colour(0xffef4b4f), m.getRight(), 0, false));
    g.fillRoundedRectangle(m.withWidth(m.getWidth() * frac), 7.0f);
    g.setColour(kMute);
    g.drawText(db <= -119.0f ? "-inf dB" : juce::String(db, 1) + " dB", m.translated(0, 16).toNearestInt(), juce::Justification::centredRight);
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced(16);
    area.removeFromTop(90);

    auto controls = area.removeFromTop(170);
    auto row = [&](juce::Label& l, juce::Component& c) {
        auto r = controls.removeFromTop(34);
        l.setBounds(r.removeFromLeft(130));
        c.setBounds(r.removeFromLeft(juce::jmin(420, r.getWidth())));
        controls.removeFromTop(6);
    };
    row(tuningLabel, tuningBox);
    row(keyLabel, keyBox);
    row(degreeLabel, degreeSlider);
    row(gainLabel, gainSlider);

    auto right = area.removeFromTop(40);
    playButton.setBounds(right.removeFromLeft(120).reduced(0, 2));
    noteLabel.setBounds(right.withTrimmedLeft(12));

    area.removeFromTop(10);
    deviceSelector.setBounds(area);
}
