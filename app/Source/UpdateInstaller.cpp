#include "UpdateInstaller.h"
#include "UpdateChecker.h"

#include <juce_cryptography/juce_cryptography.h>

#if !JUCE_WINDOWS
 #include <unistd.h>
#endif

namespace {

#if (JUCE_MAC && !JUCE_IOS) || JUCE_LINUX
juce::String quoted(const juce::String& s) { return "'" + s.replace("'", "'\\''") + "'"; }
#endif

#if JUCE_MAC && !JUCE_IOS
// The step that runs after the app has quit: wait for it, swap in the new version, start it.
// Output goes to a log next to the download, so a failed update can be looked into.
juce::String macScript()
{
    return R"(#!/bin/bash
pid="$1"; dmg="$2"; app="$3"
exec >"$dmg.log" 2>&1
for i in $(seq 1 600); do kill -0 "$pid" 2>/dev/null || break; sleep 0.5; done
mnt=$(mktemp -d)
if ! hdiutil attach -nobrowse -readonly -mountpoint "$mnt" "$dmg"; then open "$dmg"; exit 1; fi
new="$mnt/OHMPACKS.app"
if ! codesign --verify --deep --strict "$new"; then
  echo "The new OHMPACKS.app has no valid signature: not installed"; hdiutil detach "$mnt" -quiet; open "$dmg"; exit 1
fi
staged="$app.update-new"; old="$app.update-old"
rm -rf "$staged" "$old"
if ditto "$new" "$staged" && mv "$app" "$old" && mv "$staged" "$app"; then
  rm -rf "$old"
else
  echo "Could not replace $app"; rm -rf "$staged"; [ -d "$old" ] && [ ! -d "$app" ] && mv "$old" "$app"
fi
hdiutil detach "$mnt" -quiet
open "$app"
)";
}
#endif

#if JUCE_LINUX
juce::String linuxScript()
{
    return R"(#!/bin/bash
pid="$1"; new="$2"; target="$3"
exec >"$new.log" 2>&1
for i in $(seq 1 600); do kill -0 "$pid" 2>/dev/null || break; sleep 0.5; done
staged="$target.update-new"
if cp "$new" "$staged" && chmod +x "$staged" && mv -f "$staged" "$target"; then
  rm -f "$new"
else
  echo "Could not replace $target"; rm -f "$staged"
fi
nohup "$target" >/dev/null 2>&1 &
)";
}
#endif

} // namespace

UpdateInstaller::UpdateInstaller() : juce::Thread("OHMPACKS update download") {}

UpdateInstaller::~UpdateInstaller()
{
    *alive = false;
    signalThreadShouldExit();
    stopThread(-1); // the download checks threadShouldExit between blocks
}

juce::File UpdateInstaller::installTarget()
{
   #if JUCE_WINDOWS
    // Only an installed copy (it has the uninstaller beside it) is updated by the setup.
    const auto dir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
    return dir.getChildFile("unins000.exe").existsAsFile() ? dir : juce::File();
   #elif JUCE_MAC && !JUCE_IOS
    const auto app = juce::File::getSpecialLocation(juce::File::currentApplicationFile);
    if (!app.hasFileExtension("app") || !app.getParentDirectory().hasWriteAccess() || app.getFullPathName().startsWith("/Volumes/"))
        return {};
    return app;
   #elif JUCE_LINUX
    const auto image = juce::SystemStats::getEnvironmentVariable("APPIMAGE", {});
    if (image.isEmpty()) return {};
    const juce::File f(image);
    return f.existsAsFile() && f.getParentDirectory().hasWriteAccess() ? f : juce::File();
   #else
    return {};
   #endif
}

bool UpdateInstaller::canInstall(const ohm::ReleaseInfo& info)
{
    // Without GitHub's checksum the download cannot be trusted to run, so the person gets the page.
    return !info.downloadUrl.empty() && ohm::isSha256(info.sha256) && installTarget() != juce::File();
}

bool UpdateInstaller::downloadAndVerify(const juce::URL& url, const juce::String& sha256, juce::int64 expectedSize,
                                        const juce::File& target, const std::function<bool(float)>& keepGoing, juce::String& error)
{
    target.deleteFile();
    int status = 0;
    auto in = url.createInputStream(juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                                        .withExtraHeaders("User-Agent: OHMPACKS-update")
                                        .withConnectionTimeoutMs(15000)
                                        .withNumRedirectsToFollow(10)
                                        .withStatusCode(&status));
    if (in == nullptr || (url.isLocalFile() ? false : status != 200)) {
        error = "Could not download the update (HTTP " + juce::String(status) + ").";
        return false;
    }
    const juce::int64 total = expectedSize > 0 ? expectedSize : in->getTotalLength();
    {
        juce::FileOutputStream out(target);
        if (!out.openedOk()) { error = "Could not write " + target.getFullPathName(); return false; }
        juce::HeapBlock<char> buf(1 << 16);
        juce::int64 got = 0;
        for (;;) {
            const int n = in->read(buf, 1 << 16);
            if (n <= 0) break;
            if (!out.write(buf, static_cast<size_t>(n))) { error = "Could not write " + target.getFullPathName(); break; }
            got += n;
            if (keepGoing && !keepGoing(total > 0 ? static_cast<float>(static_cast<double>(got) / static_cast<double>(total)) : 0.0f)) {
                error = "Download cancelled.";
                break;
            }
        }
        out.flush();
    }
    if (error.isEmpty() && expectedSize > 0 && target.getSize() != expectedSize)
        error = "The download is incomplete (" + juce::String(target.getSize()) + " of " + juce::String(expectedSize) + " bytes).";
    if (error.isEmpty() && juce::SHA256(target).toHexString() != sha256.toLowerCase())
        error = "The download does not match the checksum GitHub lists for this release, so it was not installed.";
    if (error.isNotEmpty()) { target.deleteFile(); return false; }
    return true;
}

void UpdateInstaller::start(const ohm::ReleaseInfo& info, std::function<void(float)> progress,
                            std::function<void(bool, juce::File, juce::String)> done)
{
    if (isThreadRunning()) return;
    release = info;
    onProgress = std::move(progress);
    onDone = std::move(done);
    startThread(juce::Thread::Priority::normal);
}

void UpdateInstaller::cancel() { signalThreadShouldExit(); }

void UpdateInstaller::run()
{
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OHMPACKS-update");
    dir.createDirectory();
    const juce::File target = dir.getChildFile(ohm::installerAssetName(UpdateChecker::platformName()));
    juce::String error;
    double lastSent = -1.0;
    const bool ok = downloadAndVerify(juce::URL(juce::String::fromUTF8(release.downloadUrl.c_str())),
                                      juce::String(release.sha256), release.size, target,
                                      [this, &lastSent](float p) {
                                          if (p - lastSent >= 0.01) {
                                              lastSent = p;
                                              juce::MessageManager::callAsync([cb = onProgress, token = alive, p] {
                                                  if (*token && cb) cb(p);
                                              });
                                          }
                                          return !threadShouldExit();
                                      },
                                      error);
    juce::MessageManager::callAsync([cb = onDone, token = alive, ok, target, error] {
        if (*token && cb) cb(ok, ok ? target : juce::File(), error);
    });
}

bool UpdateInstaller::launchInstall(const juce::File& installer, juce::String& error)
{
    const juce::File where = installTarget();
    if (where == juce::File() || !installer.existsAsFile()) { error = "This copy of OHMPACKS cannot update itself."; return false; }
   #if JUCE_WINDOWS
    // Silent setup into the same folder; it closes OHMPACKS if still open and starts it again.
    const juce::String args = "/SILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS /relaunch=1 /DIR=\"" + where.getFullPathName() + "\"";
    if (!installer.startAsProcess(args)) { error = "Could not start the installer."; return false; }
    return true;
   #elif (JUCE_MAC && !JUCE_IOS) || JUCE_LINUX
    const juce::File script = installer.getSiblingFile("install-update.sh");
   #if JUCE_MAC
    const juce::String text = macScript();
   #else
    const juce::String text = linuxScript();
   #endif
    if (!script.replaceWithText(text)) { error = "Could not write " + script.getFullPathName(); return false; }
    script.setExecutePermission(true);
    const juce::String cmd = "nohup /bin/bash " + quoted(script.getFullPathName()) + " " + juce::String(static_cast<int>(::getpid())) + " " +
                             quoted(installer.getFullPathName()) + " " + quoted(where.getFullPathName()) + " >/dev/null 2>&1 &";
    juce::ChildProcess launcher;
    if (!launcher.start(juce::StringArray{"/bin/bash", "-c", cmd}, 0) || !launcher.waitForProcessToFinish(5000)) {
        error = "Could not start the update step.";
        return false;
    }
    return true;
   #else
    juce::ignoreUnused(installer);
    error = "This device installs updates from the download page.";
    return false;
   #endif
}
