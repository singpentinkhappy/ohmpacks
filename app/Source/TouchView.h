#pragma once
// Touch Instruments: the selected track played with fingers (or the mouse).
//   Keys     scale-locked keys in the song's tuning, slide for a glissando
//   Bars     gamelan and bells: a bar rings until a second finger damps it
//   Pads     drums and hand drums (kendang, tabla...): one pad per sound
//   Strings  swipe across the strings of the chosen chord to strum
// The chord strip plays the song's chords (held while pressed on keys, strummed
// on strings). Rec Notes writes what is played into the track while the song plays.

#include "Session.h"
#include "Theme.h"

#include "ohm/Touch.h"

#include <map>

class TouchView final : public juce::Component,
                        private juce::ChangeListener,
                        private juce::Timer {
public:
    explicit TouchView(Session& session);
    ~TouchView() override;
    void resized() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    // Also used by the self-test.
    const ohm::TouchLayout& layout() const { return lay; }
    juce::Rectangle<float> padBounds(int index) const;
    juce::Rectangle<float> stringBounds(int index) const;
    int ringingCount() const { return static_cast<int>(ringing.size()); }
    void playChord(int index, bool down);
    int chordCount() const { return static_cast<int>(chords.size()); }
    bool recordNotes = false;
    // Angklung: rattles the bars held down now (a hand's shake, or the tremolo while held).
    // Returns how many bars sounded.
    int rattle(float velocity);
    // Feeds one accelerometer reading (in g) as if from the device; for the self-test too.
    int motionReading(double seconds, float x, float y, float z); // bars rattled

private:
    struct Voice { uint32_t tag = 0; int pad = -1; int degree = 0; double start = 0; float velocity = 0.8f; };
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();
    juce::Rectangle<int> playArea() const;
    int padAt(juce::Point<float> p) const;
    int stringAt(float y) const;
    Voice strike(int pad, int degree, float velocity);
    void release(const Voice& v);
    void damp(int pad);
    void dampAll();
    void writeNote(int degree, double start, double end, float velocity);
    float velocityAt(juce::Point<float> p, int pad) const;

    Session& session;
    ohm::TouchLayout lay;
    std::vector<ohm::TouchChord> chords;
    int chord = 0;
    std::string signature;
    std::map<int, Voice> fingers;       // touch source -> the note it holds (keys, pads)
    std::map<int, Voice> ringing;       // pad -> ringing bar
    std::map<int, int> lastString;      // touch source -> the last string crossed
    std::vector<uint32_t> stringVoices; // strings still sounding (muted by the next strum)
    juce::Label title;
    juce::String titleText, titleHint;
    juce::TextButton octDown{"-"}, octUp{"+"}, dampButton{"Damp All"}, recButton{"Rec Notes"};
    juce::OwnedArray<juce::TextButton> chordButtons;
    int octave = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    ohm::ShakeDetector shake;
    bool motionOn = false;
    double lastRattle = 0;
};
