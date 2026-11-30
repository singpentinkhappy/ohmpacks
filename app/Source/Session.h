#pragma once
// The open song: project model, undo history, decoded audio, playback engine
// and file I/O. Lives on the UI thread; the engine is the only thing the
// audio thread touches.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "ohm/Editing.h"
#include "ohm/Engine.h"
#include "ohm/Project.h"
#include "ohm/Tuning.h"

#include <functional>
#include <map>
#include <vector>

class Session final : public juce::ChangeBroadcaster {
public:
    Session();
    ~Session() override { *alive = false; }

    ohm::Project project;
    ohm::Engine engine;
    ohm::AudioPool pool;
    juce::File file;     // current .ohm file (empty = never saved)
    bool dirty = false;
    int selected = 0;    // selected track index
    double grid = 0.25;  // piano roll snap, in beats

    // ---- editing ----
    // Every change goes through edit(): it records undo (unless the edit is
    // the continuation of a mouse drag), applies the change, republishes the
    // song to the audio thread and tells the views.
    void edit(const std::function<void(ohm::Project&)>& change, bool recordUndo = true);
    void beginGesture() { history.push(project); }
    void undo();
    void redo();
    bool canUndo() const { return history.canUndo(); }
    bool canRedo() const { return history.canRedo(); }
    void select(int index);

    const ohm::Tuning& tuning() const;
    ohm::Track* selectedTrack();
    void addInstrumentTrack(const std::string& instrumentId);
    void addAudioTrack();
    void removeTrack(int index);
    void duplicateTrack(int index);
    void moveTrack(int index, int delta);

    // ---- sound ----
    void previewNote(int track, int degree, float velocity = 0.8f, int milliseconds = 350);
    uint32_t liveNoteOn(int track, int degree, float velocity);
    void liveNoteOff(uint32_t tag) { engine.noteOff(tag); }
    void togglePlay();
    void stopAndRewind();
    void setPosition(double beats) { engine.setPosition(beats); }

    // ---- recording (mic into the selected audio track) ----
    bool startAudioRecording(juce::String& whyNot);
    void stopAudioRecording();
    bool isRecordingAudio() const { return recordingAudio; }
    bool countIn = true;            // one bar of clicks before recording from a stop
    double beginCountIn();          // seeks back a bar if needed; returns the beat recording starts at
    void pollRecording();          // UI timer: drain the engine's recording ring
    double inputLatencySeconds = 0; // input + output latency, set by the audio device

    // Waveform overview for drawing clips (peak per 256 samples).
    const std::vector<float>& overview(const std::string& file);

    // ---- files ----
    void newProject();
    bool save(const juce::File& target, juce::String& error);
    bool load(const juce::File& source, juce::String& error);
    // Autosave: a copy of unsaved work in the app data folder, for crash recovery.
    static juce::File autosaveFile();
    void autosave();                   // call every minute; writes only when something changed
    bool recoverAutosave(juce::String& error);
    bool exportWav(const juce::File& target, juce::String& error);
    bool importAudio(const juce::File& source, juce::String& error); // onto the selected audio track at the playhead
    juce::String displayName() const;

private:
    void publish();
    bool writeOhm(const juce::File& target, juce::String& error);
    std::shared_ptr<ohm::AudioData> readAudio(juce::InputStream* stream, juce::String& error); // takes ownership
    std::string uniqueAudioName(const juce::String& stem) const;

    ohm::History history;
    juce::AudioFormatManager formats;
    std::map<std::string, std::vector<float>> overviews;
    uint32_t nextTag = 1;
    uint64_t editVersion = 0, autosavedVersion = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true); // guards delayed note-offs
    bool recordingAudio = false;
    int recordingTrack = -1;
    std::vector<float> take;
};
