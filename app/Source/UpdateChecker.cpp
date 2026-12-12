#include "UpdateChecker.h"

UpdateChecker::UpdateChecker() : juce::Thread("OHMPACKS update check") {}

UpdateChecker::~UpdateChecker()
{
    stopThread(10000);
}

juce::PropertiesFile& UpdateChecker::settings()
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

bool UpdateChecker::automaticChecks() { return settings().getBoolValue("autoUpdateCheck", true); }

void UpdateChecker::setAutomaticChecks(bool on)
{
    settings().setValue("autoUpdateCheck", on);
    settings().saveIfNeeded();
}

void UpdateChecker::skipVersion(const juce::String& version)
{
    settings().setValue("skippedVersion", version);
    settings().saveIfNeeded();
}

bool UpdateChecker::dueForAutomaticCheck()
{
    if (!automaticChecks()) return false;
    const auto last = juce::Time(settings().getValue("lastUpdateCheck", "0").getLargeIntValue());
    return juce::Time::getCurrentTime() - last > juce::RelativeTime::hours(20);
}

const char* UpdateChecker::platformName()
{
   #if JUCE_WINDOWS
    return "windows";
   #elif JUCE_IOS
    return "ios";
   #elif JUCE_MAC
    return "macos";
   #elif JUCE_ANDROID
    return "android";
   #else
    return "linux";
   #endif
}

void UpdateChecker::check(bool manual, Callback done)
{
    if (isThreadRunning()) return;
    manualCheck = manual;
    callback = std::move(done);
    settings().setValue("lastUpdateCheck", juce::String(juce::Time::currentTimeMillis()));
    settings().saveIfNeeded();
    startThread(juce::Thread::Priority::low);
}

void UpdateChecker::run()
{
    int status = 0;
    juce::String text;
    auto in = juce::URL(latestReleaseApi).createInputStream(
        juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
            .withExtraHeaders("Accept: application/vnd.github+json\r\nUser-Agent: OHMPACKS-update-check")
            .withConnectionTimeoutMs(8000)
            .withStatusCode(&status));
    if (in != nullptr) text = in->readEntireStreamAsString();
    if (threadShouldExit()) return;

    ohm::ReleaseInfo info;
    Result result = Result::Failed;
    if (status == 404) {
        result = Result::NoRelease;
    } else if (in != nullptr && status == 200 && ohm::parseLatestRelease(text.toStdString(), platformName(), info, JUCE_APPLICATION_VERSION_STRING)) {
        const bool newer = ohm::compareVersions(info.version, JUCE_APPLICATION_VERSION_STRING) > 0;
        const bool skipped = !manualCheck && settings().getValue("skippedVersion") == juce::String(info.version);
        result = newer && !skipped ? Result::Newer : Result::UpToDate;
    }
    if (!manualCheck && result != Result::Newer) return; // automatic checks stay quiet

    juce::MessageManager::callAsync([cb = callback, result, info] { if (cb) cb(result, info); });
}
