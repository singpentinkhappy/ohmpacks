#pragma once

#include "ohm/Update.h"

#include <juce_events/juce_events.h>
#include <juce_data_structures/juce_data_structures.h>

#include <functional>

// Asks GitHub for the latest OHMPACKS release on a background thread and reports
// back on the message thread. Automatic checks run at most once a day and can be
// turned off; a version the person chose to skip is not offered again.
class UpdateChecker final : private juce::Thread
{
public:
    enum class Result { Newer, UpToDate, NoRelease, Failed };
    using Callback = std::function<void(Result, const ohm::ReleaseInfo&)>;

    UpdateChecker();
    ~UpdateChecker() override;

    // manual = from the menu: always checks, and reports every outcome.
    void check(bool manual, Callback done);
    bool dueForAutomaticCheck();

    bool automaticChecks();
    void setAutomaticChecks(bool on);
    void skipVersion(const juce::String& version);

    static const char* platformName();
    static constexpr const char* latestReleaseApi = "https://api.github.com/repos/singpentinkhappy/ohmpacks/releases/latest";

private:
    void run() override;
    juce::PropertiesFile& settings();

    std::unique_ptr<juce::PropertiesFile> props;
    Callback callback;
    bool manualCheck = false;
};
