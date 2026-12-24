#pragma once
// The open song: project model, undo history, decoded audio, playback engine
// and file I/O. Lives on the UI thread; the engine is the only thing the
// audio thread touches.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include "ohm/Arrange.h"
#include "ohm/Editing.h"
#include "ohm/Engine.h"
#include "ohm/Composer.h"
#include "ohm/Ensemble.h"
#include "ohm/Project.h"
#include "ohm/Tuning.h"
#include "ohm/Vocal.h"
#include "ohm/Speech.h"
#include "ohm/AmpCapture.h"

#include "NaturalVoices.h"
#include "SoundPacks.h"

#include <functional>
#include <map>
#include <vector>

class Session final : public juce::ChangeBroadcaster {
public:
    Session();
    ~Session() override { *alive = false; }

    ohm::Project project;
    SoundPackManager soundPacks; // recorded instruments (decoded in the background, then the song is rebuilt)
    NaturalVoices naturalVoices; // neural text-to-speech (one download, then offline)
    ohm::Engine engine;
    ohm::AudioPreview preview; // a sound played on its own, over the song (Listen in Speak Text)
    ohm::AudioPool pool;
    juce::File file;     // current .ohm file (empty = never saved)
    // The file changed on disk since it was opened or saved here (another device saved it
    // through a sync service, or another program wrote it).
    bool changedOnDisk() const;
    // Save to `file`, but never over a newer version from elsewhere: then the song goes to
    // "<song> (from <device>).ohm" next to it and becomes the current file. Returns where it went.
    juce::File saveKeepingOthers(const juce::String& device, juce::String& error);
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
    void refreshEngine() { publish(); } // e.g. after the audio device changes its sample rate
    // Decodes the recorded instruments the song uses now (before an export or a test render).
    void loadRecordedInstruments();

    const ohm::Tuning& tuning() const;
    // The instrument a track plays (library instrument or one of the song's samplers).
    const ohm::Instrument& instrumentFor(const ohm::Track& t) const { return ohm::trackInstrument(t, &custom); }
    const ohm::Instrument& instrumentFor(const std::string& instrumentId) const;
    const ohm::CustomInstruments& customInstruments() const { return custom; }
    // Makes a sampler instrument from audio files (root notes and velocity layers are
    // read from the file names, e.g. "Gong C3 ff.wav") and adds a track playing it.
    bool createSampler(const juce::Array<juce::File>& files, juce::String& error);
    // Capture Anything: cut a recording into hits, detect their pitch and make a
    // playable sampler from them on a new track (one undo step).
    bool captureFromClip(int track, int clip, juce::String& error);
    bool captureFromFile(const juce::File& file, juce::String& error);
    bool captureFromAudio(const ohm::AudioData& recording, const std::string& name, juce::String& error);
    // Vocal Fix on an audio clip, in the song's tuning (one undo step each).
    enum class VocalFix { Natural, Medium, Hard };
    bool vocalFix(int track, int clip, VocalFix style, juce::String& error);      // replaces the clip's audio
    bool addHarmony(int track, int clip, int scaleSteps, juce::String& error);    // new track under it
    bool doubleVocal(int track, int clip, juce::String& error);                  // new track under it
    // ---- take lanes and comping (one undo step each) ----
    // A recording placed at `beat`: a new clip, or the newest take of the clip it covers.
    void addRecording(int track, std::shared_ptr<ohm::AudioData> data, double beat, double latencySeconds = 0.0);
    void swipeTake(int track, int clip, double fromBeat, double toBeat, int take); // beats from the clip start
    void removeTake(int track, int clip, int take);
    bool applyBestTakes(int track, int clip); // false when it found nothing to change
    // ---- vocal clean-up, on one clip (one undo step); `summary` says what was found ----
    enum class CleanUp { All, NoiseReduction, DeEsser, BreathReduction, PlosiveRemoval, MouthClickRemoval };
    bool cleanUp(int track, int clip, CleanUp what, juce::String& error, juce::String& summary);
    // ---- pitch editor ----
    struct PitchEdit {
        std::string source;                          // pool name of the unedited audio
        std::shared_ptr<const ohm::AudioData> audio; // the unedited audio
        double offset = 0, seconds = 0;              // the part the clip shows
        ohm::PitchTrack pitch;
        std::vector<ohm::VocalNote> notes;
        std::vector<ohm::NoteEdit> edits;           // one per note
        ohm::VoiceCharacter voice;                  // formants and pitch of the whole clip
    };
    // The edited audio (the whole source; the clip shows `offset..offset+seconds` of it).
    static ohm::AudioData renderPitchEdit(const PitchEdit& edit);
    bool beginPitchEdit(int track, int clip, PitchEdit& out, juce::String& error);
    bool applyPitchEdit(int track, int clip, const PitchEdit& edit, juce::String& error);
    // Other audio tracks that play while this clip does (candidates for a guide vocal).
    std::vector<int> guideTracks(int track, int clip) const;
    // What `guideTrack` plays under this clip, on the pitch edit's own timeline
    // (sample 0 = the start of the edited file).
    bool guideAudio(int track, int clip, int guideTrack, const PitchEdit& edit, ohm::AudioData& out, juce::String& error);
    // Lyrics split into syllables and placed on the track's notes in time order (one undo step).
    void setLyrics(int track, const std::string& text, ohm::Language language = ohm::Language::Indonesian);
    ohm::Language lyricsLanguage(int track) const; // the one last used on this track
    // Text-to-speech: the spoken text as a clip at the playhead on a new audio
    // track (one undo step). The text and settings stay with the track.
    bool addSpeech(const std::string& text, const ohm::SpeechSettings& settings, juce::String& error);
    // The same with audio that is ready (a natural voice speaks in the background first).
    // `details` is what the track keeps besides the text: language, voice, rate...
    bool addSpeechAudio(const std::string& text, std::shared_ptr<const ohm::AudioData> audio, const std::string& voiceName,
                        ohm::Json details, juce::String& error);
    ohm::Track* selectedTrack();
    void addInstrumentTrack(const std::string& instrumentId);
    void addAudioTrack();
    void removeTrack(int index);
    void duplicateTrack(int index);
    void moveTrack(int index, int delta);
    // ---- arrange view: region editing (each a single undo step) ----
    // The arrange selection: a time range over neighbouring tracks. Clicking a
    // clip selects its range; dragging over the lanes selects any range.
    ohm::Selection region;
    bool hasRegion = false;
    bool arrangeFocused = false; // the last click was in the arrange view (edit keys go there)
    void setRegion(const ohm::Selection& sel);
    void clearRegion();
    bool canPaste() const { return !clipboard.empty(); }
    void cutRegion();
    void copyRegion();
    void deleteRegion();
    void duplicateRegion();
    void pasteAt(int track, double beat);
    void pasteAtPlayhead() { pasteAt(selected, ohm::snapBeat(engine.position(), grid > 0 ? grid : 0.25)); }
    int splitAtPlayhead();          // the selected tracks' clips, or every track's
    int splitRegionEdges();         // cut the clips at the selection's start and end
    void insertSpace(double at, double beats);
    void deleteRegionTime();        // remove the selection's time from the whole song
    void selectAll();
    void loopRegion();
    double clipFileSeconds(const ohm::AudioClip& clip) const; // 0 = unknown
    // Crossfades the two clips of `track` meeting nearest `beat` (see ohm::crossfadeAt).
    double crossfade(int track, double beat, double beats);
    // Named regions on instrument tracks: name the selection, rename, remove, select.
    bool selectionHasInstrumentTrack() const;
    void nameSelection(const std::string& name);
    void renameRegion(int track, int index, const std::string& name);
    void removeRegion(int track, int index);
    void selectNamedRegion(int track, int index);
    // Adds the tracks of an ensemble part (bonang, imbal, kotekan...) played from
    // the melody on track `source`, right below it. One undo step.
    void generateEnsemble(int source, ohm::EnsembleStyle style);
    // AI Composer: a whole arrangement (locked tracks are kept), one section again, or one part again.
    void compose(const ohm::ComposeRequest& request);
    bool regenerateSection(int section);
    bool regeneratePart(int track);
    void setLocked(int track, bool locked);

    // ---- effects, modulators and MIDI learn ----
    // The chain an effects target names: a track id, or "master".
    static std::vector<ohm::FxSlot>* effectsOf(ohm::Project& p, const std::string& target);
    static const std::vector<ohm::FxSlot>* effectsOf(const ohm::Project& p, const std::string& target);
    std::string addModulator(ohm::Modulator::Kind kind); // one undo step; "" when full
    void removeModulator(const std::string& id);         // and every route from it
    struct KnobRef {
        std::string target; // track id or "master"
        int slot = 0;
        std::string param;
        bool operator==(const KnobRef& o) const { return target == o.target && slot == o.slot && param == o.param; }
    };
    void beginMidiLearn(const KnobRef& knob) { learning = knob; learningActive = true; sendChangeMessage(); }
    void cancelMidiLearn() { learningActive = false; sendChangeMessage(); }
    bool isLearning(const KnobRef& knob) const { return learningActive && learning == knob; }
    int midiCcFor(const KnobRef& knob) const; // -1 = none
    void forgetMidi(const KnobRef& knob);
    // A controller moved (message thread): learns it, or turns the knobs mapped to it.
    void midiController(int channel, int cc, int value);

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
    juce::Time fileTime;
    juce::int64 fileSize = -1;
    bool load(const juce::File& source, juce::String& error);
    // Autosave: a copy of unsaved work in the app data folder, for crash recovery.
    static juce::File autosaveFile();
    void autosave();                   // call every minute; writes only when something changed
    bool recoverAutosave(juce::String& error);
    bool exportWav(const juce::File& target, juce::String& error);
    // ---- export (Phase 7a) ----
    enum class ExportKind { Mixdown, Stems, Midi, GarageBand, Kepatihan, MusicXml };
    struct ExportOptions {
        ExportKind kind = ExportKind::Mixdown;
        juce::String format = "wav"; // wav, aiff, flac, ogg, mp3
        int mp3Kbps = 320;           // MP3 constant bit rate
        int bits = 24;               // 16, 24, or 32 (32-bit float WAV, 32-bit AIFF)
        double sampleRate = 48000;
        std::string loudness;        // a master target id ("spotify"...), empty = as mixed
        bool dither = true;          // TPDF dither when going to 16 or 24 bits
        bool stemEffects = true;     // stems keep each track's effects and reverb send
        bool midiOneTrack = false;   // MIDI type 0
    };
    static juce::String exportExtension(const ExportOptions& o); // ".wav", ".mid", ".txt", or "" for a folder
    // Mixdown, MIDI and Kepatihan write the file `target`; Stems and GarageBand
    // write a folder `target` (made if missing). `written` lists the files made.
    bool exportSong(const juce::File& target, const ExportOptions& options, juce::String& error, juce::Array<juce::File>* written = nullptr);
    bool hasKepatihan() const;
    bool hasScore() const; // melodic tracks for MusicXML
    // ---- import (Phase 7b) ----
    // A MIDI file as new instrument tracks, snapped to the song's scale. Takes the
    // file's tempo when the song has no notes yet. `report` says what came in.
    bool importMidi(const juce::File& source, juce::String& error, juce::String* report = nullptr);
    // Audio files (stems from GarageBand or another DAW) as new audio tracks at bar 1.
    bool importAudioTracks(const juce::Array<juce::File>& sources, juce::String& error);
    bool importAudio(const juce::File& source, juce::String& error); // onto the selected audio track at the playhead
    // An impulse response for an IR Cabinet or Convolution Reverb ("ir/<name>.wav"), saved inside the .ohm.
    bool importImpulse(const juce::File& source, const std::string& target, int slot, juce::String& error);
    // ---- amp captures ----
    // A new audio track holding the capture test signal (to play through an amp while recording it).
    int addCaptureTestTrack();
    // A track's audio over the song (mono, at the pool's rate), for capturing.
    bool trackAudioMono(int track, std::vector<float>& out, double& sampleRate, juce::String& error) const;
    // The dry and amp recordings of two tracks, lined up and trimmed (at most 60 s).
    bool captureSources(int dryTrack, int ampTrack, std::vector<float>& dry, std::vector<float>& amp, double& sampleRate, juce::String& error) const;
    // Keeps the capture in the song (under a fresh name) and adds an Amp Capture effect for it
    // to `track`'s chain (or none when track < 0). One undo step. Returns the name used.
    std::string storeCapture(ohm::CaptureModel model, int track);
    std::vector<std::string> captureNames() const;
    juce::String displayName() const;

private:
    struct ClipSource { std::shared_ptr<const ohm::AudioData> audio; double offset = 0; std::string name; };
    // The audio a clip plays (its comp rendered into one file when it has takes).
    bool clipSource(int track, int clip, ClipSource& out, juce::String& error);
    // A finished recording: a new clip, or a new take of the clip it was recorded over.
    void placeRecording(ohm::Project& p, int track, std::shared_ptr<ohm::AudioData> data, double beat, double latency);
    void publish();
    void refreshCustomInstruments();
    void refreshCaptures();
    std::string capturesShown;
    static std::vector<std::string> referencedAudio(const ohm::Project& p); // clips and sampler zones
    bool writeOhm(const juce::File& target, juce::String& error);
    std::shared_ptr<ohm::AudioData> readAudio(juce::InputStream* stream, juce::String& error); // takes ownership
    std::string uniqueAudioName(const juce::String& stem) const;

    ohm::History history;
    ohm::Clipboard clipboard; // arrange view Cut/Copy
    void checkRegion() { if (hasRegion && !region.valid(project)) hasRegion = false; }
    juce::AudioFormatManager formats;
    std::map<std::string, std::vector<float>> overviews;
    ohm::CustomInstruments custom;
    ohm::FxCache fxCache;
    KnobRef learning;
    bool learningActive = false; // effect chains kept between edits, so tails and knobs carry on
    std::vector<std::shared_ptr<const ohm::Instrument>> retiredInstruments; // voices may still play them
    std::string customSignature;
    uint32_t nextTag = 1;
    uint64_t editVersion = 0, autosavedVersion = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true); // guards delayed note-offs
    bool recordingAudio = false;
    int recordingTrack = -1;
    std::vector<float> take;
};
