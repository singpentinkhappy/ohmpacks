#include "UpdateInstaller.h"
#include "UpdateChecker.h"

#include "ohm/Delta.h"

#include <juce_cryptography/juce_cryptography.h>

#if JUCE_WINDOWS
 #include <process.h>
#else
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

#if JUCE_MAC && !JUCE_IOS
// After a delta update: the new app is already built next to the old one.
juce::String macSwapScript()
{
    return R"(#!/bin/bash
pid="$1"; staged="$2"; app="$3"
exec >"$staged.log" 2>&1
for i in $(seq 1 600); do kill -0 "$pid" 2>/dev/null || break; sleep 0.5; done
if ! codesign --verify --deep --strict "$staged"; then
  echo "The updated OHMPACKS.app has no valid signature: not installed"; rm -rf "$staged"; open "$app"; exit 1
fi
old="$app.update-old"
rm -rf "$old"
if mv "$app" "$old" && mv "$staged" "$app"; then
  rm -rf "$old"
else
  echo "Could not replace $app"; [ -d "$old" ] && [ ! -d "$app" ] && mv "$old" "$app"; rm -rf "$staged"
fi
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
# A delta update hands over the staged copy itself.
if { [ "$new" = "$staged" ] || cp "$new" "$staged"; } && chmod +x "$staged" && mv -f "$staged" "$target"; then
  rm -f "$new"
else
  echo "Could not replace $target"; rm -f "$staged"
fi
nohup "$target" >/dev/null 2>&1 &
)";
}
#endif

} // namespace

#if JUCE_WINDOWS
// After a delta update: copy the new files over the install, remove the files the
// new version no longer has, start OHMPACKS again.
juce::String windowsSwapScript()
{
    return R"(param([int]$procId, [string]$staged, [string]$target)
Start-Transcript -Path "$staged.log" -Force | Out-Null
try { Wait-Process -Id $procId -Timeout 300 -ErrorAction SilentlyContinue } catch {}
Start-Sleep -Milliseconds 500
robocopy "$staged" "$target" /E /IS /IT /R:10 /W:1 /NFL /NDL /NJH /NJS | Out-Null
if ($LASTEXITCODE -lt 8) {
  $removed = "$staged.removed.txt"
  if (Test-Path $removed) {
    Get-Content $removed | ForEach-Object { if ($_ -ne "") { Remove-Item -LiteralPath (Join-Path $target $_) -Force -Recurse -ErrorAction SilentlyContinue } }
    Remove-Item -LiteralPath $removed -Force
  }
  Remove-Item -LiteralPath $staged -Recurse -Force -ErrorAction SilentlyContinue
} else { "robocopy failed: $LASTEXITCODE" }
Start-Process -FilePath (Join-Path $target "OHMPACKS.exe")
Stop-Transcript | Out-Null
)";
}
#endif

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

juce::File UpdateInstaller::stageDelta(const juce::File& delta, const std::function<bool(float)>& keepGoing, juce::String& error)
{
    const juce::File target = installTarget();
    if (target == juce::File()) { error = "This copy of OHMPACKS cannot update itself."; return {}; }
    const juce::File staged = target.getSiblingFile(target.getFileName() + ".update-new");
    staged.deleteRecursively();
    std::string err;
    ohm::DeltaInfo info;
    if (!ohm::readDeltaInfo(delta.getFullPathName().toStdString(), info, err)
        || ohm::compareVersions(info.from, JUCE_APPLICATION_VERSION_STRING) != 0) {
        error = err.empty() ? juce::String("The update does not start from this version.") : juce::String(err);
        return {};
    }
    if (!ohm::applyTreeDelta(target.getFullPathName().toStdString(), delta.getFullPathName().toStdString(), staged.getFullPathName().toStdString(),
                             err, [&keepGoing](double p) { return !keepGoing || keepGoing(static_cast<float>(p)); })) {
        error = juce::String(err);
        return {};
    }
    juce::StringArray removed;
    for (const auto& r : info.removed) removed.add(juce::String(r).replaceCharacter('/', juce::File::getSeparatorChar()));
    staged.getSiblingFile(staged.getFileName() + ".removed.txt").replaceWithText(removed.joinIntoString("\n"));
    return staged;
}

void UpdateInstaller::run()
{
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("OHMPACKS-update");
    dir.createDirectory();
    auto report = [this](float p, double& lastSent) {
        if (p - lastSent >= 0.01) {
            lastSent = p;
            juce::MessageManager::callAsync([cb = onProgress, token = alive, p] { if (*token && cb) cb(p); });
        }
        return !threadShouldExit();
    };
    // First the small update, when there is one for this version.
    if (!release.deltaUrl.empty() && ohm::isSha256(release.deltaSha256) && installTarget() != juce::File()
        && installTarget().getParentDirectory().hasWriteAccess()) {
        const juce::File delta = dir.getChildFile(ohm::deltaAssetName(UpdateChecker::platformName(), JUCE_APPLICATION_VERSION_STRING));
        juce::String error;
        double lastSent = -1.0;
        juce::File staged;
        if (downloadAndVerify(juce::URL(juce::String::fromUTF8(release.deltaUrl.c_str())), juce::String(release.deltaSha256), release.deltaSize,
                              delta, [&](float p) { return report(0.7f * p, lastSent); }, error))
            staged = stageDelta(delta, [&](float p) { return report(0.7f + 0.3f * p, lastSent); }, error);
        delta.deleteFile();
        if (staged != juce::File()) {
            juce::MessageManager::callAsync([cb = onDone, token = alive, staged] { if (*token && cb) cb(true, staged, {}); });
            return;
        }
        if (threadShouldExit()) {
            juce::MessageManager::callAsync([cb = onDone, token = alive, error] { if (*token && cb) cb(false, {}, error); });
            return;
        }
        DBG("Delta update did not work (" << error << "), downloading the full installer");
    }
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
    if (where == juce::File() || !installer.exists()) { error = "This copy of OHMPACKS cannot update itself."; return false; }
    if (isStaged(installer)) {
       #if JUCE_WINDOWS
        const juce::File script = installer.getSiblingFile("install-update.ps1");
        if (!script.replaceWithText(windowsSwapScript())) { error = "Could not write " + script.getFullPathName(); return false; }
        juce::ChildProcess ps;
        const juce::StringArray cmd{"powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass", "-WindowStyle", "Hidden", "-Command",
            "Start-Process powershell.exe -WindowStyle Hidden -ArgumentList '-NoProfile','-ExecutionPolicy','Bypass','-File','\"" + script.getFullPathName()
                + "\"','" + juce::String(static_cast<int>(::_getpid())) + "','\"" + installer.getFullPathName() + "\"','\""
                + where.getFullPathName() + "\"'"};
        if (!ps.start(cmd, 0) || !ps.waitForProcessToFinish(10000)) { error = "Could not start the update step."; return false; }
        return true;
       #elif (JUCE_MAC && !JUCE_IOS) || JUCE_LINUX
        const juce::File script = installer.getSiblingFile("install-update.sh");
       #if JUCE_MAC
        const juce::String text = macSwapScript();
       #else
        const juce::String text = linuxScript(); // the staged AppImage replaces the running one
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
        error = "This device installs updates from the download page.";
        return false;
       #endif
    }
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
