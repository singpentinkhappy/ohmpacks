#pragma once
// Sound packs: recorded instruments and impulse responses that replace the
// synthesized ones. A pack is a folder with pack.json and its audio files
// (docs/sound-packs.md). Packs are found at start-up; an instrument's samples
// are decoded the first time a song uses it (never on the audio thread).

#include "ohm/Instruments.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace ohm {

struct AudioData; // Engine.h

struct PackZone {
    std::string file;              // relative to the pack folder
    double root = 60;              // MIDI note the sample sounds at (fractional for gamelan tunings)
    int lo = 0, hi = 127;          // key range
    int loVel = 1, hiVel = 127;
    int row = -1;                  // drums: row; -1 = pitched
    float gain = 1;
    int64_t loopStart = -1, loopEnd = -1;
};

struct PackInstrument {
    std::string id;                // the built-in instrument it gives samples to
    std::string license, credit, source;
    std::vector<std::string> rows; // drums: row names
    float attack = 0.001f, release = 0.3f, velTrack = 0.7f;
    bool oneShot = false;
    std::vector<PackZone> zones;
};

struct PackImpulse {
    std::string id, name, file, license, credit, source;
};

struct SoundPack {
    std::string id, name, dir;     // dir: the folder pack.json is in
    int version = 1;
    std::vector<PackInstrument> instruments;
    std::vector<PackImpulse> impulses;
    int64_t bytes = 0;             // size on disk, when known
};

// Reads pack.json. False (and why) when it is not a pack this version understands.
bool parseSoundPack(std::string_view json, const std::string& dir, SoundPack& out, std::string* error = nullptr);

// Decodes one audio file (absolute path); nullptr when it cannot. Set by the app.
using SampleLoader = std::function<std::shared_ptr<const AudioData>(const std::string& path)>;

class SoundLibrary {
public:
    static SoundLibrary& get();

    void setLoader(SampleLoader loader);
    void addPack(SoundPack pack);              // replaces a pack with the same id
    void removePack(std::string_view id);
    std::vector<SoundPack> packs() const;
    // Off = every instrument synthesized (to compare, or to save memory).
    void setEnabled(bool on);
    bool enabled() const;

    // The pack instrument giving samples to this id, if any.
    bool hasSamples(std::string_view instrumentId) const;
    // The recorded version of a built-in instrument, decoded on first use. nullptr
    // when no pack has it, the library is off, or its samples could not be read.
    // The pointer stays valid for the life of the program.
    const Instrument* instrument(std::string_view instrumentId);
    // Decodes the samples of these instruments now (e.g. on a background thread).
    // When cancel is given and becomes true, decoding stops between two files and
    // the instrument stays undecoded (it is tried again on next use).
    void preload(const std::vector<std::string>& instrumentIds, const std::atomic<bool>* cancel = nullptr);
    // Apps that must not decode on the UI thread set this: instrument() then returns
    // only what is already decoded and asks for the rest through the callback (called
    // with the library locked: queue the work, do not load inside it). Empty = decode
    // on first use (tests, command-line tools).
    void setDeferredLoading(std::function<void(const std::string& instrumentId)> request);
    bool isLoaded(std::string_view instrumentId) const;

    // Recorded impulse responses (cabinets), in pack order.
    std::vector<PackImpulse> impulses() const;
    std::shared_ptr<const AudioData> impulse(std::string_view id);

private:
    SoundLibrary() = default;
    bool findSource(std::string_view id, std::string& dir, PackInstrument& out) const;
    std::shared_ptr<const Instrument> build(const std::string& dir, const PackInstrument& pi, const std::atomic<bool>* cancel, bool& cancelled);
    const Instrument* load(std::string_view id, bool allowDecode, const std::atomic<bool>* cancel = nullptr);
    std::function<void(const std::string&)> deferred_;

    mutable std::recursive_mutex mutex_;
    SampleLoader loader_;
    std::vector<SoundPack> packs_;
    bool enabled_ = true;
    std::map<std::string, std::shared_ptr<const Instrument>, std::less<>> loaded_;
    std::map<std::string, bool, std::less<>> failed_;
    std::vector<std::shared_ptr<const Instrument>> retired_; // replaced instruments stay alive (songs may point at them)
    std::map<std::string, std::shared_ptr<const AudioData>, std::less<>> impulseCache_;
};

} // namespace ohm
