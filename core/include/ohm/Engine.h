#pragma once
// Playback engine: sequencer, synth voices, audio clips, mixer, metronome and
// recording tap. The UI thread edits an ohm::Project, compiles it into an
// immutable Song and publishes it; the audio thread only reads Songs.

#include "ohm/Dsp.h"
#include "ohm/Effects.h"
#include "ohm/Instruments.h"
#include "ohm/Singing.h"
#include "ohm/Lockfree.h"
#include "ohm/Loudness.h"
#include "ohm/Project.h"
#include "ohm/Synth.h"

#include <array>
#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ohm {

// Decoded audio for clips (recordings and imports).
struct AudioData {
    double sampleRate = 48000.0;
    std::vector<float> left, right; // right empty = mono
    size_t frames() const noexcept { return left.size(); }
    double seconds() const noexcept { return sampleRate > 0 ? static_cast<double>(frames()) / sampleRate : 0.0; }
};

// Plays one sound on its own, mixed over whatever the engine plays.
class AudioPreview {
public:
    // UI thread.
    void play(std::shared_ptr<const AudioData> audio);
    void stop() { play(nullptr); }
    bool isPlaying() const noexcept { return playing_.load(std::memory_order_acquire) == asked_; }
    // Audio thread: adds to left/right (the same pointer for a mono device).
    void process(float* left, float* right, int n, double sampleRate) noexcept;
private:
    struct Sound { std::shared_ptr<const AudioData> audio; uint32_t id = 0; };
    SnapshotExchange<Sound> sounds_;
    uint32_t asked_ = 0;                // UI thread: the sound last asked for (0 = none)
    uint32_t next_ = 0;
    static constexpr uint32_t kEnded = 0xFFFFFFFFu;
    std::atomic<uint32_t> playing_{kEnded}; // the newest sound, until it ends
    uint32_t current_ = 0;              // audio thread
    double at_ = 0;
};

using AudioPool = std::map<std::string, std::shared_ptr<const AudioData>>; // key = AudioClip::file

struct SongNote {
    double start = 0, end = 0;
    double frequency = 0;
    float velocity = 0.8f;
    int row = 0;
    Syllable syllable;            // singing voices: what to sing
    double prevFrequency = 0;     // legato: the previous note's pitch, 0 = none
    double upperFrequency = 0;    // next scale step up, for ornaments
};
struct SongClip {
    double start, end, offsetSeconds;
    float gain;
    std::shared_ptr<const AudioData> data;
    double fadeIn = 0, fadeOut = 0; // beats, equal-power (comp crossfades)
    // The whole clip's own fades (beats on the timeline; 0 = none).
    double clipStart = 0, clipEnd = 0, clipFadeIn = 0, clipFadeOut = 0;
};
struct SongTrack {
    const Instrument* instrument = nullptr;
    std::vector<SongNote> notes; // sorted by start
    std::vector<SongClip> clips;
    float gainL = 0, gainR = 0;  // after volume, pan, mute and solo
    float reverbSend = 0;        // post-fader send to the shared reverb
    std::shared_ptr<FxChain> fx; // insert effects (null = none)
};
struct SongModulator {
    Modulator::Kind kind = Modulator::Kind::Lfo;
    int shape = 0;
    double rate = 1.0;       // Hz (free LFO)
    double syncBeats = 0.0;  // beats per cycle, 0 = free
    int source = -1;         // follower: track index
    double attack = 10, release = 200, floor = -48;
};
struct Song {
    std::vector<std::shared_ptr<const Instrument>> instruments; // keeps custom instruments alive
    double bpm = 120, length = 32;   // beats
    bool loop = false;
    double loopStart = 0, loopEnd = 16;
    float master = 0.8f;
    std::vector<SongTrack> tracks;
    std::shared_ptr<FxChain> masterFx; // master bus chain (null = none)
    std::vector<SongModulator> mods;   // at most kMaxModulators
};

// Instruments made from the project (samplers), by instrument id. The caller keeps
// them alive for as long as any voice may still play them.
using CustomInstruments = std::map<std::string, std::shared_ptr<const Instrument>>;
std::shared_ptr<const Instrument> buildSampler(const SamplerDef& def, const AudioPool& pool);
CustomInstruments buildCustomInstruments(const Project& project, const AudioPool& pool);
// The instrument a track plays: a custom one when it names it, else the library's.
const Instrument& trackInstrument(const Track& track, const CustomInstruments* custom);

// UI thread: turn the editable project into a playable snapshot.
// With an FxCache, effect chains are kept from compile to compile (tails and
// state survive edits); without one, fresh chains are made at `sampleRate`.
std::unique_ptr<Song> compileSong(const Project& project, const AudioPool& pool = {}, const CustomInstruments* custom = nullptr,
                                  FxCache* fx = nullptr, double sampleRate = 48000.0);
// Frequency of a note on a track (tuning, key, instrument and track octave).
double noteFrequency(const Project& project, const Track& track, int degree);
// Constant-power pan: centre = volume on both sides.
void panGains(double volume, double pan, float& left, float& right);

class Engine {
public:
    static constexpr int kMaxTracks = 64;
    static constexpr int kMaxVoices = 64;
    static constexpr int kChunk = 32; // scheduling resolution in samples
    static constexpr double kNotRecorded = -1.0e9;

    Engine();

    // Call while audio is stopped.
    void prepare(double sampleRate, int maxBlockSize);
    double sampleRate() const noexcept { return sr_; }

    // ---- UI thread ----
    void setSong(std::unique_ptr<Song> song) { songs_.publish(std::move(song)); }
    void collectGarbage() { songs_.collect(); }

    void play() noexcept { playing_.store(true); }
    void stop() noexcept { playing_.store(false); recording_.store(false); }
    bool isPlaying() const noexcept { return playing_.load(); }
    void setPosition(double beats) noexcept;          // seek (down to -16 for a count-in)
    double position() const noexcept { return position_.load(std::memory_order_relaxed); }
    void setMetronome(bool on) noexcept { metronome_.store(on); }
    bool metronome() const noexcept { return metronome_.load(); }

    // Recording: input samples are pushed to recordRing() while playing.
    // fromBeat: recording starts when the playhead reaches it (after a count-in).
    void setRecording(bool on, double fromBeat = -1.0e9) noexcept;
    bool isRecording() const noexcept { return recording_.load(); }
    bool hasRecordingStarted() const noexcept { return recordStart_.load() > kNotRecorded; }
    double recordingStartBeat() const noexcept { return recordStart_.load(); } // beat of the first recorded sample
    SampleRing& recordRing() noexcept { return ring_; }
    // Tuner: while on, the input is copied to tunerRing() (playing or not).
    void setTuner(bool on) noexcept { tuner_.store(on); }
    bool tunerOn() const noexcept { return tuner_.load(); }
    SampleRing& tunerRing() noexcept { return tunerRing_; }

    // Live notes (musical typing, piano-roll preview).
    bool noteOn(int track, const Instrument* instrument, double frequency, float velocity, int row, uint32_t tag);
    bool noteOff(uint32_t tag);
    void allNotesOff();

    float trackLevel(int track) const noexcept { return track >= 0 && track < kMaxTracks ? meters_[static_cast<size_t>(track)].read() : 0.0f; }
    float masterLevel() const noexcept { return masterMeter_.read(); }
    float masterLoudness() const noexcept { return loudness_.shortTerm(); }      // LUFS, 3 s
    float masterMomentary() const noexcept { return loudness_.momentary(); }     // LUFS, 400 ms
    float modulatorValue(int i) const noexcept // -1..1 (LFO) or 0..1 (follower), for the UI
    {
        return i >= 0 && i < kMaxModulators ? modOut_[static_cast<size_t>(i)].load(std::memory_order_relaxed) : 0.0f;
    }

    // ---- audio thread ----
    // Renders n samples into left/right (overwrites). input may be null.
    void process(float* left, float* right, int n, const float* input) noexcept;

    // Offline bounce (any thread, not real-time): renders the whole song.
    static void renderOffline(std::unique_ptr<Song> song, double sampleRate, double seconds,
                              std::vector<float>& left, std::vector<float>& right);

private:
    struct Event {
        enum class Type { NoteOn, NoteOff, AllOff, Seek } type = Type::NoteOn;
        int track = 0, row = 0;
        const Instrument* instrument = nullptr;
        double value = 0; // frequency or seek position
        float velocity = 0;
        uint32_t tag = 0;
    };

    void startVoice(const VoiceStart& vs) noexcept;
    void resetCursors(const Song& song) noexcept;
    void renderChunk(const Song* song, int offset, int n, bool playing, const float* input, float* left, float* right) noexcept;

    double sr_ = 48000.0;
    SnapshotExchange<Song> songs_;
    const Song* lastSong_ = nullptr;
    SpscQueue<Event, 1024> events_;
    SampleRing ring_;
    SampleRing tunerRing_{size_t{1} << 15};
    std::atomic<bool> tuner_{false};

    std::atomic<bool> playing_{false}, recording_{false}, metronome_{false};
    std::atomic<double> position_{0.0}, recordStart_{kNotRecorded}, recordFrom_{-1.0e9};

    // Audio-thread state.
    double pos_ = 0.0;
    bool wasPlaying_ = false, wasRecording_ = false;
    uint64_t voiceCounter_ = 0;
    std::array<Voice, kMaxVoices> voices_;
    std::array<size_t, kMaxTracks> cursor_{};
    std::array<std::array<float, kChunk>, kMaxTracks> busMono_{}, busL_{}, busR_{};
    std::array<Smoother, kMaxTracks> gainL_, gainR_;
    std::array<PeakMeter, kMaxTracks> meters_;
    Smoother master_;
    PeakMeter masterMeter_;
    std::unique_ptr<FxUnit> sendReverb_; // the reverb every track's "Rev" send feeds
    int revTail_ = 0;
    LoudnessMeter loudness_;
    std::array<double, kMaxModulators> modPhase_{};
    std::array<float, kMaxModulators> modHeld_{}, modNext_{}, modValue_{};
    std::array<std::atomic<float>, kMaxModulators> modOut_{};
    std::array<float, kMaxTracks> trackPeak_{}; // post-effects level of the last chunk, for followers
    uint32_t rng_ = 0x9e3779b9u;
    void runModulators(const Song& song, int n, bool playing) noexcept;
    float clickEnv_ = 0, clickCoeff_ = 0.999f;
    double clickPhase_ = 0, clickHz_ = 1000;
};

} // namespace ohm
