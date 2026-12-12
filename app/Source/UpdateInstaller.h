#pragma once
// Downloads an OHMPACKS release installer, checks it against the SHA-256 that
// GitHub lists for the release asset, and installs it after the app quits:
//   Windows: runs the setup silently (same folder), which starts OHMPACKS again.
//   macOS:   replaces OHMPACKS.app with the one in the disk image (signature
//            checked first), then opens it.
//   Linux:   replaces the running AppImage, then starts it.
// When the release has a delta update from the running version (Delta.h), only
// that is downloaded and the new version is built next to the app first
// ("<app>.update-new"), then swapped in after the app quits; if anything does
// not match, it falls back to the full installer.
// Elsewhere (iPhone, iPad, Android, a Linux tar.gz install, or a folder the
// person cannot write to) the app opens the download page instead.

#include "ohm/Update.h"

#include <juce_events/juce_events.h>

#include <atomic>
#include <functional>

class UpdateInstaller final : private juce::Thread
{
public:
    UpdateInstaller();
    ~UpdateInstaller() override;

    // True when this platform and install can update itself in place from this release.
    static bool canInstall(const ohm::ReleaseInfo& info);

    // Starts the download on a background thread. progress (0..1) and done are called
    // on the message thread; done gets the verified installer or an error.
    void start(const ohm::ReleaseInfo& info, std::function<void(float)> progress,
               std::function<void(bool ok, juce::File installer, juce::String error)> done);
    void cancel();
    bool busy() const { return isThreadRunning(); }

    // Launches the installer step that waits for this app to quit. The caller quits next.
    static bool launchInstall(const juce::File& installer, juce::String& error);

    // The download itself, usable without a thread (self-test): reads url into target,
    // then checks size and SHA-256. Deletes target when the check fails.
    static bool downloadAndVerify(const juce::URL& url, const juce::String& sha256, juce::int64 expectedSize,
                                  const juce::File& target, const std::function<bool(float)>& keepGoing, juce::String& error);

    // Where the running app lives and gets replaced (the .app bundle, the AppImage, the
    // folder with OHMPACKS.exe). Empty when it cannot be replaced from inside the app.
    static juce::File installTarget();

    // Builds the new version next to the app from a downloaded delta. Returns the staged copy.
    static juce::File stageDelta(const juce::File& delta, const std::function<bool(float)>& keepGoing, juce::String& error);
    static bool isStaged(const juce::File& f) { return f.getFileName().endsWith(".update-new"); }

private:
    void run() override;

    ohm::ReleaseInfo release;
    std::function<void(float)> onProgress;
    std::function<void(bool, juce::File, juce::String)> onDone;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
};
