#include "MainComponent.h"

#include <juce_audio_utils/juce_audio_utils.h>

int runSelfTest(); // SelfTest.cpp

class OhmpacksApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise(const juce::String& commandLine) override
    {
        if (commandLine.contains("--self-test")) { // headless smoke test for CI
            // Run it after launch has finished: iOS ends an app whose launch takes
            // too long, and the self-test takes minutes on a CI simulator.
            juce::MessageManager::callAsync([this] {
                setApplicationReturnValue(runSelfTest());
                quit();
            });
            return;
        }
        mainWindow = std::make_unique<MainWindow>(getApplicationName());
        openFromCommandLine(commandLine);
    }
    // A song double-clicked in Finder or Explorer (macOS sends it here too).
    void anotherInstanceStarted(const juce::String& commandLine) override { openFromCommandLine(commandLine); }
    void openFromCommandLine(const juce::String& commandLine)
    {
        auto* mc = mainWindow ? dynamic_cast<MainComponent*>(mainWindow->getContentComponent()) : nullptr;
        if (!mc) return;
        for (auto arg : juce::StringArray::fromTokens(commandLine, true)) {
            arg = arg.unquoted();
            if (arg.startsWith("-") || !juce::File::isAbsolutePath(arg)) continue;
            const juce::File f(arg);
            if (f.existsAsFile()) { mc->openFile(f); break; }
        }
    }
    void shutdown() override                      { mainWindow = nullptr; }
    void suspended() override
    {
        if (auto* mc = mainWindow ? dynamic_cast<MainComponent*>(mainWindow->getContentComponent()) : nullptr)
            mc->appSuspended();
    }
    void systemRequestedQuit() override
    {
        // Offer to save unsaved work before quitting.
        if (auto* mc = mainWindow ? dynamic_cast<MainComponent*>(mainWindow->getContentComponent()) : nullptr)
            mc->confirmDiscard([](bool ok) { if (ok) JUCEApplication::getInstance()->quit(); });
        else
            quit();
    }

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        explicit MainWindow(const juce::String& name)
            : DocumentWindow(name, juce::Colour(0xff131418), DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(), true);
           #if JUCE_IOS || JUCE_ANDROID
            setFullScreen(true); // the whole screen; phones get the phone layout, tablets the full one
           #else
            setResizable(true, true);
            setResizeLimits(360, 560, 8192, 8192); // narrow windows get the phone layout
            centreWithSize(getWidth(), getHeight());
           #endif
            setVisible(true);
        }
        void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
    };

private:
    std::unique_ptr<MainWindow> mainWindow;
};

START_JUCE_APPLICATION(OhmpacksApplication)
