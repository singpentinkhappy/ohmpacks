#pragma once
// Recorded instruments for OHMPACKS: finds the sound packs that came with the
// app or were downloaded, decodes an instrument's samples on a background
// thread the first time a song uses it, and downloads more packs from the
// OHMPACKS repository (File > Sound Packs...).

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

class SoundPackManager final : private juce::Thread {
public:
    SoundPackManager();
    ~SoundPackManager() override;

    // Finds every pack and hands it to ohm::SoundLibrary (cheap: reads pack.json only).
    void scan();
    // Called on the message thread after recorded instruments finished decoding,
    // so the song can be rebuilt with them.
    std::function<void()> onInstrumentsLoaded;

    // Decodes these instruments now on the calling thread (export, self-test).
    void loadNow(const std::vector<std::string>& instrumentIds);
    bool busy() const;

    bool useRecorded();
    void setUseRecorded(bool on);

    // Where packs live: folders next to the app (installed with it) and the
    // person's own folder (downloads; these win over the bundled ones).
    static juce::Array<juce::File> bundledFolders();
    static juce::File userFolder();
    static juce::String indexUrl();
    static juce::String fileUrl(const juce::String& packId, const juce::String& file);

    struct Available {
        juce::String id, name;
        int version = 1;
        juce::int64 bytes = 0;
        juce::StringArray files;
        int installedVersion = 0;   // 0 = not installed
        bool downloaded = false;    // in the person's folder (can be removed)
    };
    // The packs offered for download, with what is installed. Message thread callback.
    void fetchIndex(std::function<void(bool ok, std::vector<Available>)> done);
    void download(const Available& pack, std::function<void(float)> progress, std::function<void(bool ok, juce::String error)> done);
    bool remove(const juce::String& packId);
    std::vector<Available> installed() const;

private:
    void run() override; // decodes queued instruments
    juce::PropertiesFile& settings();

    std::unique_ptr<juce::PropertiesFile> props;
    juce::CriticalSection queueLock;
    juce::StringArray queue;
    std::atomic<bool> decoding{false};
    std::atomic<bool> stopping{false}; // stops a decode in progress when this manager goes away
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
};
