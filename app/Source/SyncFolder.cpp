#include "SyncFolder.h"

#include <algorithm>

std::vector<SyncFolder::Candidate> SyncFolder::candidates()
{
    std::vector<Candidate> out;
    const juce::File home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    auto add = [&out](const juce::File& f) {
        if (!f.isDirectory()) return;
        for (const auto& c : out) if (c.folder == f) return;
        out.push_back({f, ohm::guessSyncService(f.getFullPathName().toStdString())});
    };
    add(home.getChildFile("Library/Mobile Documents/com~apple~CloudDocs"));
    // macOS File Provider folders: Google Drive, Dropbox, OneDrive and others.
    for (const auto& d : home.getChildFile("Library/CloudStorage").findChildFiles(juce::File::findDirectories, false)) {
        const auto myDrive = d.getChildFile("My Drive");
        add(myDrive.isDirectory() ? myDrive : d);
    }
    for (const char* name : {"Dropbox", "OneDrive", "Google Drive", "iCloudDrive", "Dropbox (Personal)"}) add(home.getChildFile(name));
    for (const auto& d : home.findChildFiles(juce::File::findDirectories, false, "OneDrive*")) add(d);
#if JUCE_WINDOWS
    for (const char* env : {"OneDrive", "OneDriveConsumer", "OneDriveCommercial"})
        if (const auto v = juce::SystemStats::getEnvironmentVariable(env, {}); v.isNotEmpty()) add(juce::File(v));
    for (char drive = 'D'; drive <= 'Z'; ++drive) { // Google Drive for desktop mounts a drive letter
        const juce::File my(juce::String::charToString(drive) + ":\\My Drive");
        if (my.isDirectory()) add(my);
    }
#endif
    return out;
}

juce::String SyncFolder::deviceName()
{
    auto n = juce::SystemStats::getComputerName().trim();
    return n.isEmpty() ? juce::String("this device") : n;
}

juce::PropertiesFile& SyncFolder::settings()
{
    if (!props) {
        juce::PropertiesFile::Options o;
        o.applicationName = "OHMPACKS";
        o.folderName = "OHMPACKS";
        o.filenameSuffix = "settings";
        o.osxLibrarySubFolder = "Application Support";
        props = std::make_unique<juce::PropertiesFile>(o);
    }
    return *props;
}

juce::File SyncFolder::folder()
{
    const auto path = settings().getValue("syncFolder");
    return path.isEmpty() || !juce::File::isAbsolutePath(path) ? juce::File() : juce::File(path);
}

void SyncFolder::setFolder(const juce::File& f)
{
    settings().setValue("syncFolder", f == juce::File() ? juce::String() : f.getFullPathName());
    settings().saveIfNeeded();
}

juce::File SyncFolder::songsFolder()
{
    const auto f = folder();
    if (f == juce::File()) return {};
    const auto songs = f.getChildFile("OHMPACKS");
    songs.createDirectory();
    return songs;
}

std::vector<SyncFolder::Song> SyncFolder::songs()
{
    std::vector<Song> out;
    const auto dir = songsFolder();
    if (!dir.isDirectory()) return out;
    juce::StringArray names;
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.ohm")) names.add(f.getFileName());
    auto exists = [&names](const std::string& n) { return names.contains(juce::String(n)); };
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, "*.ohm")) {
        Song s{f, f.getFileNameWithoutExtension(), {}, false, f.getLastModificationTime()};
        s.conflictOf = juce::File(juce::String(ohm::conflictOriginal(f.getFileName().toStdString(), exists))).getFileNameWithoutExtension();
        out.push_back(s);
    }
    // iCloud keeps songs that are not on this computer yet as ".Song.ohm.icloud".
    for (const auto& f : dir.findChildFiles(juce::File::findFiles, false, ".*.ohm.icloud")) {
        const auto real = f.getFileName().substring(1).dropLastCharacters(7); // "Song.ohm"
        if (names.contains(real)) continue;
        out.push_back({dir.getChildFile(real), juce::File(real).getFileNameWithoutExtension(), {}, true, f.getLastModificationTime()});
    }
    std::sort(out.begin(), out.end(), [](const Song& a, const Song& b) { return a.modified > b.modified; });
    return out;
}

juce::File SyncFolder::fileFor(const juce::String& title, const juce::File& current)
{
    const auto dir = songsFolder();
    if (dir == juce::File()) return {};
    juce::String stem = juce::File::createLegalFileName(title.trim());
    if (stem.isEmpty()) stem = "Untitled";
    auto f = dir.getChildFile(stem + ".ohm");
    if (f == current || !f.exists()) return f;
    for (int n = 2;; ++n) {
        f = dir.getChildFile(stem + " " + juce::String(n) + ".ohm");
        if (f == current || !f.exists()) return f;
    }
}

bool SyncFolder::download(const Song& song, int timeoutMs)
{
    if (!song.notDownloaded || song.file.existsAsFile()) return song.file.existsAsFile();
#if JUCE_MAC
    juce::ChildProcess p;
    if (!p.start(juce::StringArray{"/usr/bin/brctl", "download", song.file.getFullPathName()})) return false;
    p.waitForProcessToFinish(5000);
#endif
    const auto until = juce::Time::getMillisecondCounter() + static_cast<juce::uint32>(timeoutMs);
    while (!song.file.existsAsFile() && juce::Time::getMillisecondCounter() < until) juce::Thread::sleep(200);
    return song.file.existsAsFile();
}

bool SyncFolder::readLock(const juce::File& song, ohm::SyncLock& out)
{
    const auto f = lockFile(song);
    return f.existsAsFile() && ohm::SyncLock::fromJson(f.loadFileAsString().toStdString(), out);
}

void SyncFolder::writeLock(const juce::File& song)
{
    if (!song.getParentDirectory().isDirectory()) return;
    ohm::SyncLock lock{deviceName().toStdString(), juce::Time::currentTimeMillis()};
    lockFile(song).replaceWithText(juce::String(lock.toJson()));
}

void SyncFolder::releaseLock(const juce::File& song)
{
    ohm::SyncLock lock;
    if (readLock(song, lock) && lock.device == deviceName().toStdString()) lockFile(song).deleteFile();
}
