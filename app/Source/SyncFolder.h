#pragma once
// Cloud sync through a folder the computer already syncs (iCloud Drive, Google
// Drive, Dropbox, OneDrive). File > Sync Folder picks it (the ones found on
// this computer are offered), File > Save to Sync Folder and Open from Sync
// Folder use <folder>/OHMPACKS. The service moves the files between devices.
//
// Two safeguards: a song open on another device is flagged by a small
// "<song>.ohm.lock" next to it, and a song that changed on disk since it was
// opened (another device saved it) is never overwritten: the save goes to
// "<song> (from <this device>).ohm" instead. Conflict copies the services make
// are listed next to their original.

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include "ohm/Sync.h"

#include <memory>
#include <vector>

class SyncFolder {
public:
    struct Candidate { juce::File folder; ohm::SyncService service; };
    struct Song {
        juce::File file;
        juce::String name;       // without .ohm
        juce::String conflictOf; // the original's name, for a conflict copy
        bool notDownloaded = false; // an iCloud placeholder (".Song.ohm.icloud")
        juce::Time modified;
    };

    // Synced folders found on this computer.
    static std::vector<Candidate> candidates();
    static juce::String deviceName();

    juce::File folder();                 // the chosen folder, or none
    void setFolder(const juce::File& f); // none = off
    bool enabled() { return folder().isDirectory(); }
    juce::File songsFolder();            // <folder>/OHMPACKS (made when needed)
    std::vector<Song> songs();           // newest first
    // Where Save to Sync Folder writes `title` (not over another song).
    juce::File fileFor(const juce::String& title, const juce::File& current);
    // Asks the service to download a placeholder; true once the real file is there.
    static bool download(const Song& song, int timeoutMs = 30000);

    // Locks: who has a song open.
    static juce::File lockFile(const juce::File& song) { return song.getSiblingFile(song.getFileName() + ".lock"); }
    static bool readLock(const juce::File& song, ohm::SyncLock& out);
    static void writeLock(const juce::File& song);
    static void releaseLock(const juce::File& song);

private:
    juce::PropertiesFile& settings();
    std::unique_ptr<juce::PropertiesFile> props;
};
