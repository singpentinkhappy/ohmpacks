#pragma once
// OHMPACKS main window: transport bar, arrange timeline, and the editor tabs
// (Piano Roll, Mixer, Effects, Musical Typing). Owns the audio device callback.

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <atomic>

#include "AssistantView.h"
#include "LiveLoopsView.h"
#include "TouchView.h"
#include "EffectsView.h"
#include "MixerView.h"
#include "PianoRoll.h"
#include "Session.h"
#include "SyncFolder.h"
#include "UpdateChecker.h"
#include "UpdateInstaller.h"
#include "Theme.h"
#include "TimelineView.h"
#include "TypingPanel.h"

class MainComponent final : public juce::AudioAppComponent,
                            private juce::Timer,
                            private juce::MidiInputCallback,
                            private juce::ChangeListener,
                            public juce::FileDragAndDropTarget {
public:
    MainComponent();
    ~MainComponent() override;
    // Drop .mid files (new instrument tracks), audio files (new audio tracks) or a .ohm song.
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    void openFile(const juce::File& file) { filesDropped(juce::StringArray(file.getFullPathName()), 0, 0); }

    // Audio thread.
    void prepareToPlay(int samplesPerBlockExpected, double sampleRate) override;
    void getNextAudioBlock(const juce::AudioSourceChannelInfo& bufferToFill) override;
    void releaseResources() override {}

    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool keyStateChanged(bool isKeyDown) override;
    void focusLost(FocusChangeType) override;

    // Asks to save unsaved work, then calls done(true) when it is fine to quit.
    void confirmDiscard(std::function<void(bool)> done);
    // Phones and tablets may close a backgrounded app without asking: keep the work.
    void appSuspended() { session.autosave(); }

private:
    juce::Rectangle<int> contentArea() const;
    void timerCallback() override;
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage&) override; // MIDI thread
    void enableMidiInputs();
    void offerRecovery();
    void fillScaleBox();
    void importScala();
    static constexpr int kCustomTuningId = 900, kImportScalaId = 901;
    std::string shownCustomTuning;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void refreshControls();
    void toggleRecord();
    void openProject();
    void saveProject(bool saveAs, std::function<void(bool)> then = {});
    void exportAudio();
    void showSoundPacks();
    void checkForUpdates(bool manual);
    void installUpdate(const ohm::ReleaseInfo& info);
    void importMidi();
    void importStems();
    void importAudio();
    void showAudioSettings();
    void showFileMenu();
    void newProject();
    void showError(const juce::String& title, const juce::String& message);
    // Cloud sync through a synced folder (SyncFolder).
    void showSyncFolderMenu();
    void saveToSyncFolder();
    void openSynced(const SyncFolder::Song& song);
    void warnIfOpenElsewhere(const juce::File& song);
    void updateLock(); // keeps "<song>.ohm.lock" fresh for a song in the sync folder
    SyncFolder sync;
    juce::File lockedFile;
    juce::int64 lockWrittenMs = 0;

    theme::LookAndFeel lnf;
    Session session;
    UpdateChecker updates;
    UpdateInstaller updateInstaller;
    std::unique_ptr<juce::AlertWindow> updateProgressWindow;
    double updateProgress = 0.0;
    juce::TooltipWindow tooltips{this, 600};

    // Transport bar.
    juce::TextButton fileButton{"File"}, editButton{"Edit"}, saveButton{"Save"}, undoButton{"Undo"}, redoButton{"Redo"}, rewindButton{"|<"},
        playButton{"Play"}, recordButton{"Rec"}, loopButton{"Loop"}, metroButton{"Click"}, settingsButton{"Audio"},
        composeButton{"AI Compose"};
    juce::Slider bpm, bars;
    juce::ComboBox keyBox, scaleBox;
    juce::Label lcd;

    TimelineView timeline{session};
    PianoRoll pianoRoll{session};
    MixerView mixer{session};
    EffectsView effects{session};
    TypingPanel typing{session};
    AssistantView assistant{session};
    TouchView touch{session};
    LiveLoopsView liveLoops{session};
    bool phoneLayout = false;
    void setupTabs(bool phone);
    bool showTab(juce::Component& page);
    juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};

    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<float> inputMono;
    std::atomic<double> deviceLatencySeconds{0.0};
    std::atomic<int> activeInputs{0};
    std::array<std::atomic<int>, 16 * 128> pendingCc{}; // latest value per channel and controller, -1 = none
    std::atomic<bool> ccPending{false};
    juce::String lastTitle;
    juce::StringArray midiInputs;   // identifiers already enabled
    int ticks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
