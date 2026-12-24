#include "MainComponent.h"
#include "SoundPacksView.h"
#include "Platform.h"
#include "ExportView.h"

#include "ComposeView.h"

#include "VocalEditors.h"
#include "CaptureDialog.h"

namespace {
constexpr int kBar = 52;
const juce::String kDot = juce::String::fromUTF8("  \xc2\xb7  ");
}

MainComponent::MainComponent()
{
    setLookAndFeel(&lnf);
    juce::LookAndFeel::setDefaultLookAndFeel(&lnf);
    setWantsKeyboardFocus(true);

    for (auto* b : {&fileButton, &editButton, &saveButton, &undoButton, &redoButton, &rewindButton, &playButton, &recordButton, &loopButton, &metroButton, &settingsButton, &composeButton}) {
        b->setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    }
    widgets::styleToggle(playButton, theme::green);
    widgets::styleToggle(recordButton, theme::red);
    widgets::styleToggle(loopButton);
    widgets::styleToggle(metroButton);
    playButton.setClickingTogglesState(false);
    recordButton.setClickingTogglesState(false);

    fileButton.onClick = [this] { showFileMenu(); };
    editButton.onClick = [this] { timeline.showEditMenu(&editButton); };
    saveButton.onClick = [this] { saveProject(false); };
    undoButton.onClick = [this] { session.undo(); };
    redoButton.onClick = [this] { session.redo(); };
    rewindButton.onClick = [this] { session.stopAndRewind(); };
    playButton.onClick = [this] { session.togglePlay(); };
    recordButton.onClick = [this] { toggleRecord(); };
    loopButton.onClick = [this] {
        const bool on = loopButton.getToggleState();
        session.edit([&](ohm::Project& p) {
            p.loop = on;
            if (on && p.loopEnd <= p.loopStart + 0.01) { p.loopStart = 0; p.loopEnd = p.lengthInBeats(); }
        });
    };
    metroButton.onClick = [this] { session.engine.setMetronome(metroButton.getToggleState()); };
    settingsButton.onClick = [this] { showAudioSettings(); };
    composeButton.onClick = [this] { ComposeView::show(session); };
    composeButton.setTooltip("Write a whole song from a description: genre, mood, tempo, instruments. Locked tracks are kept.");
    composeButton.setColour(juce::TextButton::buttonColourId, theme::brass.withAlpha(0.25f));

    fileButton.setTooltip("New, open, save, import audio, export WAV");
    editButton.setTooltip("Cut, copy, paste, duplicate and split in the tracks area; insert or delete bars");
    saveButton.setTooltip("Save as .ohm (Ctrl/Cmd+S)");
    rewindButton.setTooltip("Stop and go to the start (Enter)");
    playButton.setTooltip("Play / stop (Space)");
    recordButton.setTooltip("Record: microphone into an audio track, or musical typing into an instrument track");
    loopButton.setTooltip("Loop the region (drag on the ruler to set it)");
    metroButton.setTooltip("Metronome");
    settingsButton.setTooltip("Audio device, inputs and outputs");

    bpm.setSliderStyle(juce::Slider::LinearBar);
    bpm.setRange(20.0, 300.0, 1.0);
    bpm.setTextValueSuffix(" bpm");
    bpm.setWantsKeyboardFocus(false);
    bpm.onDragStart = [this] { session.beginGesture(); };
    bpm.onValueChange = [this] { const double v = bpm.getValue(); session.edit([&](ohm::Project& p) { p.bpm = v; }, false); };
    bpm.setTooltip("Tempo (drag or double-click to type)");
    addAndMakeVisible(bpm);

    bars.setSliderStyle(juce::Slider::LinearBar);
    bars.setRange(1.0, 512.0, 1.0);
    bars.setTextValueSuffix(" bars");
    bars.setWantsKeyboardFocus(false);
    bars.onDragStart = [this] { session.beginGesture(); };
    bars.onValueChange = [this] { const int v = static_cast<int>(bars.getValue()); session.edit([&](ohm::Project& p) { p.bars = v; }, false); };
    bars.setTooltip("Song length");
    addAndMakeVisible(bars);

    for (int k = 0; k < 12; ++k) keyBox.addItem(juce::String("Key ") + ohm::keyName(k), k + 1);
    keyBox.setWantsKeyboardFocus(false);
    keyBox.onChange = [this] { const int k = keyBox.getSelectedId() - 1; if (k != session.project.key) session.edit([&](ohm::Project& p) { p.key = k; }); };
    addAndMakeVisible(keyBox);

    fillScaleBox();
    scaleBox.setWantsKeyboardFocus(false);
    scaleBox.setTooltip("Scale / tuning. Notes are stored as scale steps, so changing this re-tunes the whole song.");
    scaleBox.onChange = [this] {
        const int sel = scaleBox.getSelectedId();
        if (sel == kImportScalaId) { importScala(); return; }
        if (sel == kCustomTuningId) {
            if (session.project.scale != "custom") session.edit([](ohm::Project& p) { p.scale = "custom"; });
            return;
        }
        const auto& list = ohm::builtInTunings();
        const int i = sel - 1;
        if (i < 0 || i >= static_cast<int>(list.size()) || list[static_cast<size_t>(i)].id == session.project.scale) return;
        const std::string sid = list[static_cast<size_t>(i)].id;
        session.edit([&](ohm::Project& p) { p.scale = sid; });
    };
    addAndMakeVisible(scaleBox);

    lcd.setJustificationType(juce::Justification::centred);
    lcd.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), 17.0f, juce::Font::bold));
    lcd.setColour(juce::Label::textColourId, theme::brass);
    lcd.setColour(juce::Label::backgroundColourId, juce::Colour(0xff0d0e11));
    addAndMakeVisible(lcd);

    addAndMakeVisible(timeline);
    setupTabs(false);
    tabs.setTabBarDepth(30);
    tabs.setOutline(0);
    addAndMakeVisible(tabs);

    for (auto& cc : pendingCc) cc.store(-1);
    session.addChangeListener(this);
    refreshControls();
    setSize(1280, 820);

    if (juce::RuntimePermissions::isRequired(juce::RuntimePermissions::recordAudio)
        && !juce::RuntimePermissions::isGranted(juce::RuntimePermissions::recordAudio))
        juce::RuntimePermissions::request(juce::RuntimePermissions::recordAudio,
                                          [this](bool granted) { setAudioChannels(granted ? 2 : 0, 2); });
    else
        setAudioChannels(2, 2);

    deviceManager.addMidiInputDeviceCallback({}, this);
    enableMidiInputs();
    startTimerHz(30);
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe) safe->offerRecovery(); });
    // A quiet check for a newer release, at most once a day, after the window is up.
    juce::Timer::callAfterDelay(6000, [safe = juce::Component::SafePointer<MainComponent>(this)] {
        if (safe && safe->updates.dueForAutomaticCheck()) safe->checkForUpdates(false);
    });
}

MainComponent::~MainComponent()
{
    stopTimer();
    vocaleditors::closeAll(); // they edit the session
    capturedialog::closeAll();
    deviceManager.removeMidiInputDeviceCallback({}, this);
    typing.releaseAll();
    Session::autosaveFile().deleteFile(); // a clean quit leaves nothing to recover
    if (lockedFile != juce::File()) SyncFolder::releaseLock(lockedFile);
    shutdownAudio();
    session.removeChangeListener(this);
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

// ------------------------------------------------------------------ audio

void MainComponent::prepareToPlay(int samplesPerBlockExpected, double sampleRate)
{
    // Called while the device is stopped; the engine is not running here.
    const bool newRate = std::abs(session.engine.sampleRate() - sampleRate) > 0.5;
    session.engine.prepare(sampleRate, samplesPerBlockExpected);
    if (newRate) // the effects were built for another rate: rebuild them on the message thread
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)] { if (safe) safe->session.refreshEngine(); });
    inputMono.assign(static_cast<size_t>(std::max(8192, samplesPerBlockExpected)), 0.0f);
    if (auto* dev = deviceManager.getCurrentAudioDevice()) {
        activeInputs.store(dev->getActiveInputChannels().countNumberOfSetBits());
        deviceLatencySeconds.store((dev->getInputLatencyInSamples() + dev->getOutputLatencyInSamples()) / sampleRate);
    } else activeInputs.store(0);
}

void MainComponent::getNextAudioBlock(const juce::AudioSourceChannelInfo& info)
{
    // Real-time thread: no allocation, no locks.
    auto* buffer = info.buffer;
    const int chans = buffer->getNumChannels();
    if (chans == 0) return;
    const int ins = juce::jmin(chans, activeInputs.load(std::memory_order_relaxed));
    for (int done = 0; done < info.numSamples;) {
        const int n = juce::jmin(info.numSamples - done, static_cast<int>(inputMono.size()));
        const int start = info.startSample + done;
        const float* input = nullptr;
        if (ins > 0) {
            for (int i = 0; i < n; ++i) {
                float s = 0;
                for (int c = 0; c < ins; ++c) s += buffer->getSample(c, start + i);
                inputMono[static_cast<size_t>(i)] = s / static_cast<float>(ins);
            }
            input = inputMono.data();
        }
        float* l = buffer->getWritePointer(0, start);
        float* r = chans > 1 ? buffer->getWritePointer(1, start) : l;
        if (chans > 1) session.engine.process(l, r, n, input);
        else session.engine.process(l, l, n, input); // mono device: the right channel wins
        session.preview.process(l, r, n, session.engine.sampleRate());
        for (int c = 2; c < chans; ++c) buffer->clear(c, start, n);
        done += n;
    }
}

// ------------------------------------------------------------------ UI

void MainComponent::changeListenerCallback(juce::ChangeBroadcaster*) { refreshControls(); }

void MainComponent::refreshControls()
{
    const auto& p = session.project;
    if (!bpm.isMouseButtonDown()) bpm.setValue(p.bpm, juce::dontSendNotification);
    if (!bars.isMouseButtonDown()) bars.setValue(p.bars, juce::dontSendNotification);
    keyBox.setSelectedId(p.key + 1, juce::dontSendNotification);
    if (p.customTuning.name != shownCustomTuning) fillScaleBox();
    if (p.scale == "custom" && p.customTuning.notesPerOctave() > 0) scaleBox.setSelectedId(kCustomTuningId, juce::dontSendNotification);
    else {
        const auto& list = ohm::builtInTunings();
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].id == p.scale) scaleBox.setSelectedId(static_cast<int>(i) + 1, juce::dontSendNotification);
    }
    loopButton.setToggleState(p.loop, juce::dontSendNotification);
    undoButton.setEnabled(session.canUndo());
    redoButton.setEnabled(session.canRedo());
}

void MainComponent::fillScaleBox()
{
    scaleBox.clear(juce::dontSendNotification);
    int id = 1;
    for (const auto& t : ohm::builtInTunings()) scaleBox.addItem(theme::utf8(t.name), id++);
    scaleBox.addSeparator();
    shownCustomTuning = session.project.customTuning.name;
    if (session.project.customTuning.notesPerOctave() > 0)
        scaleBox.addItem("Custom: " + theme::utf8(shownCustomTuning), kCustomTuningId);
    scaleBox.addItem("Import Scala (.scl)...", kImportScalaId);
}

void MainComponent::importScala()
{
    refreshControls(); // put the box back on the current tuning while the chooser is open
    chooser = std::make_unique<juce::FileChooser>("Import a tuning (Scala .scl)", juce::File(), platform::patterns("*.scl"));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = platform::pickedFile(fc);
        if (f == juce::File()) return;
        ohm::Tuning t;
        if (f.getSize() > 1 << 20 || !ohm::parseScala(f.loadFileAsString().toStdString(), t) || t.notesPerOctave() < 1 || t.notesPerOctave() > 64) {
            showError("Could not import " + f.getFileName(), "This is not a Scala tuning file OHMPACKS can read (1 to 64 notes per octave).");
            return;
        }
        t.id = "custom";
        if (t.name.empty() || t.name == "Scala tuning") t.name = f.getFileNameWithoutExtension().toStdString();
        session.edit([&](ohm::Project& p) { p.customTuning = t; p.scale = "custom"; });
    });
}

void MainComponent::newProject()
{
    confirmDiscard([this](bool ok) { if (ok) session.newProject(); });
}

void MainComponent::showFileMenu()
{
    const ohm::Track* t = session.selectedTrack();
    juce::PopupMenu m;
    m.addItem(1, "New Song", true, false);
    m.addItem(2, "Open...");
    m.addSeparator();
    m.addItem(3, "Save");
    m.addItem(4, "Save As...");
    std::vector<SyncFolder::Song> synced;
    if constexpr (!platform::isMobile) {
        m.addSeparator();
        const bool on = sync.enabled();
        juce::PopupMenu open;
        if (on) synced = sync.songs();
        for (size_t i = 0; i < synced.size() && i < 200; ++i) {
            const auto& s = synced[i];
            juce::String label = s.name;
            if (s.conflictOf.isNotEmpty()) label << "   (conflict copy of " << s.conflictOf << ")";
            if (s.notDownloaded) label << "   (in the cloud, not downloaded yet)";
            open.addItem(1000 + static_cast<int>(i), label, true, s.file == session.file);
        }
        if (on && synced.empty()) open.addItem(-1, "(no songs there yet)", false);
        m.addItem(13, "Save to Sync Folder", on);
        m.addSubMenu("Open from Sync Folder", open, on);
        m.addItem(15, on ? "Sync Folder: " + juce::String(ohm::syncServiceName(ohm::guessSyncService(sync.folder().getFullPathName().toStdString()))) + "..."
                         : juce::String("Sync Folder (iCloud, Google Drive, Dropbox, OneDrive)..."));
    }
    m.addSeparator();
    m.addItem(5, "Import Audio onto Selected Track...", t && t->kind == ohm::Track::Kind::Audio);
    m.addItem(7, "Import Audio as New Tracks (stems)...");
    m.addItem(8, "Import MIDI...");
    m.addItem(12, "Speak Text (new speech track)...");
    m.addSeparator();
    m.addItem(6, "Export...");
    m.addSeparator();
    m.addItem(11, "Sound Packs...");
    m.addSeparator();
    m.addItem(9, "Check for Updates...");
    m.addItem(10, "Check for Updates Automatically", true, updates.automaticChecks());
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&fileButton), [this, synced](int r) {
        if (r >= 1000 && r - 1000 < static_cast<int>(synced.size())) { openSynced(synced[static_cast<size_t>(r - 1000)]); return; }
        switch (r) {
            case 13: saveToSyncFolder(); break;
            case 15: showSyncFolderMenu(); break;
            case 1: newProject(); break;
            case 2: openProject(); break;
            case 3: saveProject(false); break;
            case 4: saveProject(true); break;
            case 5: importAudio(); break;
            case 6: exportAudio(); break;
            case 7: importStems(); break;
            case 8: importMidi(); break;
            case 9: checkForUpdates(true); break;
            case 10: updates.setAutomaticChecks(!updates.automaticChecks()); break;
            case 11: showSoundPacks(); break;
            case 12: vocaleditors::openSpeech(session); break;
            default: break;
        }
    });
}

void MainComponent::timerCallback()
{
    session.inputLatencySeconds = deviceLatencySeconds.load();
    if (ccPending.exchange(false, std::memory_order_acquire))
        for (size_t i = 0; i < pendingCc.size(); ++i) {
            const int v = pendingCc[i].exchange(-1, std::memory_order_relaxed);
            if (v >= 0) session.midiController(static_cast<int>(i / 128) + 1, static_cast<int>(i % 128), v);
        }
    session.pollRecording();

    const bool playing = session.engine.isPlaying();
    playButton.setToggleState(playing, juce::dontSendNotification);
    playButton.setButtonText(playing ? "Stop" : "Play");
    const bool rec = session.isRecordingAudio() || (typing.recordInto && playing);
    recordButton.setToggleState(rec, juce::dontSendNotification);
    if (!playing && typing.recordInto) { typing.recordInto = false; typing.repaint(); }
    if (!playing && session.isRecordingAudio()) session.stopAudioRecording();

    if (++ticks % 90 == 0) enableMidiInputs();       // every 3 s: pick up keyboards plugged in later
    if (ticks % 1800 == 0) session.autosave();       // every 60 s
    if (ticks % 60 == 0) updateLock();               // every 2 s (writes once a minute)

    const double beat = session.engine.position();
    if (beat < 0) { lcd.setText("Count-in  " + juce::String(static_cast<int>(std::ceil(-beat - 1e-9))), juce::dontSendNotification); }
    else {
    const int bar = static_cast<int>(beat / 4.0) + 1;
    const int b = static_cast<int>(std::fmod(beat, 4.0)) + 1;
    const int tick = static_cast<int>(std::fmod(beat, 1.0) * 100.0);
    const double seconds = beat * 60.0 / session.project.bpm;
    lcd.setText(juce::String(bar).paddedLeft('0', 3) + "." + juce::String(b) + "." + juce::String(tick).paddedLeft('0', 2)
                    + "   " + juce::String(static_cast<int>(seconds) / 60) + ":" + juce::String(static_cast<int>(seconds) % 60).paddedLeft('0', 2),
                juce::dontSendNotification);
    }

    timeline.updatePlayhead();
    pianoRoll.updatePlayhead();
    if (mixer.isShowing()) mixer.updateMeters();

    const juce::String title = "OHMPACKS" + kDot + session.displayName();
    if (title != lastTitle) { lastTitle = title; if (auto* w = getTopLevelComponent()) w->setName(title); }

    if (isShowing() && juce::Component::getCurrentlyFocusedComponent() == nullptr) grabKeyboardFocus();
}

juce::Rectangle<int> MainComponent::contentArea() const
{
    auto r = getLocalBounds();
    if constexpr (platform::isMobile) // keep clear of the notch, camera hole and home bar
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            r = d->safeAreaInsets.subtractedFrom(r);
    return r;
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(theme::bg);
    auto top = contentArea().removeFromTop(kBar);
    g.setColour(theme::panel);
    g.fillRect(top);
    g.setColour(theme::line);
    g.drawHorizontalLine(kBar - 1, 0, static_cast<float>(getWidth()));
    g.setColour(theme::brass);
    g.fillEllipse(14.0f, kBar / 2.0f - 9.0f, 18.0f, 18.0f);
    g.setColour(theme::ink);
    g.setFont(juce::FontOptions(19.0f, juce::Font::bold));
    if (!phoneLayout) g.drawText("OHMPACKS", 38, 0, 120, kBar, juce::Justification::centredLeft);
}

void MainComponent::setupTabs(bool phone)
{
    // The phone (Sketch) layout keeps the tabs a finger can use; the rest come back on wider windows.
    juce::Component* current = tabs.getNumTabs() > 0 ? tabs.getCurrentContentComponent() : nullptr;
    tabs.clearTabs();
    if (!phone) {
        tabs.addTab("Piano Roll", theme::bg, &pianoRoll, false);
        tabs.addTab("Mixer", theme::bg, &mixer, false);
        tabs.addTab("Effects", theme::bg, &effects, false);
        tabs.addTab("Musical Typing", theme::bg, &typing, false);
        tabs.addTab("Assistant", theme::bg, &assistant, false);
        tabs.addTab("Touch", theme::bg, &touch, false);
        tabs.addTab("Live Loops", theme::bg, &liveLoops, false);
    } else {
        tabs.addTab("Touch", theme::bg, &touch, false);
        tabs.addTab("Loops", theme::bg, &liveLoops, false);
        tabs.addTab("Mixer", theme::bg, &mixer, false);
        tabs.addTab("Assistant", theme::bg, &assistant, false);
    }
    if (current == nullptr || !showTab(*current)) tabs.setCurrentTabIndex(0);
}

bool MainComponent::showTab(juce::Component& page)
{
    for (int i = 0; i < tabs.getNumTabs(); ++i)
        if (tabs.getTabContentComponent(i) == &page) { tabs.setCurrentTabIndex(i); return true; }
    return false;
}

void MainComponent::resized()
{
    auto r = contentArea();
    // Phone (narrow) layout: the Sketch set (transport, tempo, AI Compose) and the tabs
    // full height, opening on Touch; tablets and desktops get the whole toolbar and the timeline.
    const bool phone = getWidth() < 760;
    if (phone != phoneLayout) {
        phoneLayout = phone;
        for (auto* c : std::initializer_list<juce::Component*>{&editButton, &undoButton, &redoButton, &metroButton, &keyBox, &scaleBox, &bars, &timeline, &saveButton, &rewindButton, &lcd})
            c->setVisible(!phone);
        setupTabs(phone);
        composeButton.setButtonText(phone ? "AI" : "AI Compose");
    }
    if (phone) {
        auto bar = r.removeFromTop(kBar).reduced(6, 10);
        bar.removeFromLeft(34); // the logo dot
        auto place = [&](juce::Component& c, int w) { c.setBounds(bar.removeFromLeft(w)); bar.removeFromLeft(4); };
        settingsButton.setBounds(bar.removeFromRight(36));
        bar.removeFromRight(4);
        composeButton.setBounds(bar.removeFromRight(46));
        bar.removeFromRight(4);
        place(fileButton, 44); place(playButton, 50); place(recordButton, 42); place(loopButton, 46);
        place(bpm, juce::jmax(0, juce::jmin(86, bar.getWidth())));
        tabs.setBounds(r);
        return;
    }
    auto bar = r.removeFromTop(kBar).reduced(8, 10);
    bar.removeFromLeft(140);
    auto place = [&](juce::Component& c, int w, int gap = 4) { c.setBounds(bar.removeFromLeft(w)); bar.removeFromLeft(gap); };
    settingsButton.setBounds(bar.removeFromRight(40));
    bar.removeFromRight(6);
    composeButton.setBounds(bar.removeFromRight(96));
    bar.removeFromRight(8);
    // The rest shrinks a little on narrow windows (the scale box gives most).
    const bool narrow = bar.getWidth() < 1040;
    place(fileButton, 48); place(editButton, 46); place(saveButton, 50, narrow ? 6 : 10);
    place(undoButton, narrow ? 46 : 50); place(redoButton, narrow ? 46 : 50, narrow ? 8 : 14);
    place(rewindButton, 32); place(playButton, narrow ? 52 : 58); place(recordButton, 46); place(loopButton, 48); place(metroButton, 50, narrow ? 6 : 10);
    place(lcd, narrow ? 146 : 160, narrow ? 6 : 10);
    place(bpm, 82); place(keyBox, 78);
    place(scaleBox, std::max(90, std::min(160, bar.getWidth() - 74)));
    place(bars, 70, 0);

    const int timelineHeight = juce::jlimit(160, r.getHeight() - 220, static_cast<int>(r.getHeight() * 0.42));
    timeline.setBounds(r.removeFromTop(timelineHeight));
    r.removeFromTop(2);
    tabs.setBounds(r);
}

bool MainComponent::keyPressed(const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();
    if (!phoneLayout && timeline.handleKey(key)) return true;
    if (mods.isCommandDown()) {
        if (tabs.getCurrentContentComponent() == &pianoRoll && pianoRoll.handleKey(key)) return true;
        if (code == 'Z' || code == 'z') { if (mods.isShiftDown()) session.redo(); else session.undo(); return true; }
        if (code == 'Y' || code == 'y') { session.redo(); return true; }
        if (code == 'S' || code == 's') { saveProject(mods.isShiftDown()); return true; }
        if (code == 'O' || code == 'o') { openProject(); return true; }
        if (code == 'N' || code == 'n') { newProject(); return true; }
        return false;
    }
    if (tabs.getCurrentContentComponent() == &pianoRoll && pianoRoll.handleKey(key)) return true;
    if (key == juce::KeyPress::spaceKey) { session.togglePlay(); return true; }
    if (key == juce::KeyPress::returnKey) { session.stopAndRewind(); return true; }
    if (key == juce::KeyPress::upKey) { session.select(session.selected - 1); return true; }
    if (key == juce::KeyPress::downKey) { session.select(session.selected + 1); return true; }
    return typing.keyDown(key);
}

void MainComponent::enableMidiInputs()
{
    for (const auto& d : juce::MidiInput::getAvailableDevices()) {
        if (midiInputs.contains(d.identifier)) continue;
        midiInputs.add(d.identifier);
        if (!deviceManager.isMidiInputDeviceEnabled(d.identifier)) deviceManager.setMidiInputDeviceEnabled(d.identifier, true);
    }
}

void MainComponent::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& m)
{
    // MIDI thread: hand the note to the message thread, which owns the session.
    if (m.isController()) { // knobs: the UI timer applies the latest value of each controller
        const int ch = std::clamp(m.getChannel(), 1, 16), cc = m.getControllerNumber();
        pendingCc[static_cast<size_t>((ch - 1) * 128 + cc)].store(m.getControllerValue(), std::memory_order_relaxed);
        ccPending.store(true, std::memory_order_release);
        return;
    }
    if (!m.isNoteOnOrOff()) return;
    const int note = m.getNoteNumber();
    const bool on = m.isNoteOn();
    const float vel = m.getFloatVelocity();
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this), note, on, vel] {
        if (!safe) return;
        if (on) safe->typing.externalNoteOn(100000 + note, note, vel);
        else safe->typing.externalNoteOff(100000 + note);
    });
}

void MainComponent::offerRecovery()
{
    if (!Session::autosaveFile().existsAsFile()) return;
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)
                                     .withTitle("Recover unsaved work?")
                                     .withMessage("OHMPACKS did not close normally last time. Recover the song you were working on?")
                                     .withButton("Recover").withButton("Discard"),
                                 [safe = juce::Component::SafePointer<MainComponent>(this)](int r) {
        if (!safe) return;
        if (r == 1) {
            juce::String err;
            if (!safe->session.recoverAutosave(err)) safe->showError("Could not recover", err);
        } else Session::autosaveFile().deleteFile();
    });
}

bool MainComponent::keyStateChanged(bool isKeyDown)
{
    if (!isKeyDown) typing.checkReleases();
    return false;
}

void MainComponent::focusLost(FocusChangeType) { typing.releaseAll(); }

void MainComponent::toggleRecord()
{
    if (session.isRecordingAudio() || (typing.recordInto && session.engine.isPlaying())) {
        typing.releaseAll();
        typing.recordInto = false;
        if (session.isRecordingAudio()) session.stopAudioRecording();
        session.engine.stop();
        return;
    }
    const ohm::Track* t = session.selectedTrack();
    if (!t) return;
    if (t->kind == ohm::Track::Kind::Audio) { // microphone into this track
        if (activeInputs.load() == 0) {
            showError("No microphone", "No audio input is open. Choose an input under Audio, and allow microphone access.");
            return;
        }
        juce::String why;
        if (!session.startAudioRecording(why)) showError("Cannot record", why);
    } else { // musical typing into the selected instrument track
        typing.recordInto = true;
        typing.recordFrom = session.beginCountIn();
        showTab(typing);
        session.engine.play();
    }
    grabKeyboardFocus();
}

void MainComponent::showError(const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
                                     .withTitle(title).withMessage(message).withButton("OK"), nullptr);
}

void MainComponent::openProject()
{
    confirmDiscard([this](bool ok) {
        if (!ok) return;
        chooser = std::make_unique<juce::FileChooser>("Open project", juce::File(), platform::patterns("*.ohm;*.json"));
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
            const auto f = platform::pickedFile(fc);
            if (f == juce::File()) return;
            juce::String err;
            warnIfOpenElsewhere(f);
            if (!session.load(f, err)) showError("Could not open " + f.getFileName(), err);
        });
    });
}

void MainComponent::saveProject(bool saveAs, std::function<void(bool)> then)
{
    if (!saveAs && session.file.existsAsFile()) {
        juce::String err;
        const juce::File before = session.file;
        const juce::File saved = session.saveKeepingOthers(SyncFolder::deviceName(), err);
        const bool ok = saved != juce::File();
        if (!ok) showError("Could not save", err);
        else if (saved != before)
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Saved as a copy",
                before.getFileName() + " was changed somewhere else (another device or program) since you opened it, so it was "
                "not overwritten. Your version is saved as " + saved.getFileName() + ", next to it. Open both to compare.");
        updateLock();
        if (then) then(ok);
        return;
    }
    if constexpr (platform::isMobile) {
        // Phones and tablets: save into the app's Documents (Files app on iPad and
        // iPhone), then offer the share sheet to copy it to Drive, iCloud or AirDrop.
        const auto f = session.file.existsAsFile() && session.file.isAChildOf(platform::documentsFolder())
                           ? session.file : platform::freshDocument(session.project.title + ".ohm");
        juce::String err;
        const bool ok = session.save(f, err);
        if (!ok) showError("Could not save", err);
        else if (saveAs) platform::share({ f }, this);
        if (then) then(ok);
        return;
    }
    chooser = std::make_unique<juce::FileChooser>("Save project", (sync.enabled() ? sync.songsFolder() : juce::File::getSpecialLocation(juce::File::userMusicDirectory))
                                                      .getChildFile(session.project.title + ".ohm"), platform::patterns("*.ohm"));
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                         [this, then](const juce::FileChooser& fc) {
        auto f = platform::pickedFile(fc);
        if (f == juce::File()) { if (then) then(false); return; }
        f = f.withFileExtension("ohm");
        juce::String err;
        const bool ok = session.save(f, err);
        if (!ok) showError("Could not save", err);
        if (then) then(ok);
    });
}

void MainComponent::updateLock()
{
    const juce::File songs = sync.enabled() ? sync.folder() : juce::File();
    const juce::File current = songs != juce::File() && session.file.isAChildOf(songs) ? session.file : juce::File();
    if (current != lockedFile) {
        if (lockedFile != juce::File()) SyncFolder::releaseLock(lockedFile);
        lockedFile = current;
        lockWrittenMs = 0;
    }
    if (lockedFile == juce::File() || !lockedFile.existsAsFile()) return;
    const auto now = juce::Time::currentTimeMillis();
    if (now - lockWrittenMs < ohm::kSyncLockRefreshMs) return;
    SyncFolder::writeLock(lockedFile);
    lockWrittenMs = now;
}

void MainComponent::warnIfOpenElsewhere(const juce::File& song)
{
    ohm::SyncLock lock;
    if (!SyncFolder::readLock(song, lock) || !lock.heldElsewhere(SyncFolder::deviceName().toStdString(), juce::Time::currentTimeMillis())) return;
    const auto minutes = (juce::Time::currentTimeMillis() - lock.updatedMs) / 60000;
    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Open on another device",
        song.getFileNameWithoutExtension() + " is open on " + juce::String(lock.device) + " (seen " +
        (minutes < 1 ? juce::String("just now") : juce::String(minutes) + " min ago") + "). If both save, OHMPACKS keeps "
        "both versions: the later save goes to a copy named after its device.");
}

void MainComponent::openSynced(const SyncFolder::Song& song)
{
    confirmDiscard([this, song](bool ok) {
        if (!ok) return;
        if (song.notDownloaded && !SyncFolder::download(song)) {
            showError("Not downloaded yet", song.name + " is still in the cloud. Open it once in Finder (or wait for the sync), then try again.");
            return;
        }
        warnIfOpenElsewhere(song.file);
        juce::String err;
        if (!session.load(song.file, err)) showError("Could not open " + song.file.getFileName(), err);
        updateLock();
    });
}

void MainComponent::saveToSyncFolder()
{
    const juce::File target = sync.fileFor(session.project.title, session.file);
    if (target == juce::File()) { showSyncFolderMenu(); return; }
    juce::String err;
    if (target == session.file) { saveProject(false); return; }
    if (!session.save(target, err)) { showError("Could not save to the sync folder", err); return; }
    updateLock();
}

void MainComponent::showSyncFolderMenu()
{
    const auto found = SyncFolder::candidates();
    const juce::File current = sync.folder();
    juce::PopupMenu m;
    m.addSectionHeader("Songs go in an OHMPACKS folder inside it; the service syncs them");
    if (found.empty()) m.addItem(-1, "(no iCloud Drive, Google Drive, Dropbox or OneDrive folder found)", false);
    for (size_t i = 0; i < found.size(); ++i)
        m.addItem(1 + static_cast<int>(i), juce::String(ohm::syncServiceName(found[i].service)) + "   " + found[i].folder.getFullPathName(), true,
                  found[i].folder == current);
    m.addSeparator();
    m.addItem(100, "Choose Another Folder...");
    m.addItem(101, "Turn Off", current != juce::File());
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&fileButton), [this, found](int r) {
        if (r >= 1 && r <= static_cast<int>(found.size())) { sync.setFolder(found[static_cast<size_t>(r - 1)].folder); sync.songsFolder(); updateLock(); }
        if (r == 101) { sync.setFolder({}); updateLock(); }
        if (r != 100) return;
        chooser = std::make_unique<juce::FileChooser>("Choose the synced folder", juce::File::getSpecialLocation(juce::File::userHomeDirectory));
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this](const juce::FileChooser& fc) {
            const auto f = fc.getResult();
            if (f.isDirectory()) { sync.setFolder(f); sync.songsFolder(); updateLock(); }
        });
    });
}

void MainComponent::exportAudio()
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new ExportView(session));
    o.dialogTitle = "Export";
    o.dialogBackgroundColour = theme::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::showSoundPacks()
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(new SoundPacksView(session));
    o.dialogTitle = "Sound Packs";
    o.dialogBackgroundColour = theme::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::checkForUpdates(bool manual)
{
    using Result = UpdateChecker::Result;
    updates.check(manual, [safe = juce::Component::SafePointer<MainComponent>(this)](Result r, const ohm::ReleaseInfo& info) {
        if (!safe) return;
        const juce::String current = JUCE_APPLICATION_VERSION_STRING;
        if (r != Result::Newer) {
            const juce::String message = r == Result::UpToDate ? "You have the latest version (" + current + ")."
                                       : r == Result::NoRelease ? juce::String("No OHMPACKS release has been published yet. You have version ") + current + "."
                                       : juce::String("Could not reach GitHub. Check the internet connection and try again.");
            juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon)
                                             .withTitle("Check for Updates").withMessage(message).withButton("OK"), nullptr);
            return;
        }
        const juce::String version = theme::utf8(info.version);
        juce::String message = "You have " + current + ".";
        if (!info.notes.empty()) message << "\n\n" << theme::utf8(info.notes);
        if (!info.deltaUrl.empty() && UpdateInstaller::canInstall(info) && info.deltaSize > 0)
            message << "\n\nSmall update: " << juce::String(static_cast<double>(info.deltaSize) / 1e6, 1) << " MB instead of "
                    << juce::String(static_cast<double>(info.size) / 1e6, 0) << " MB.";
        // iPhone/iPad builds are sideloaded, so they open the release page instead of a file.
        const juce::URL target(theme::utf8(info.downloadUrl.empty() || juce::String(UpdateChecker::platformName()) == "ios"
                                               ? info.pageUrl : info.downloadUrl));
        // Installed copies on Windows, macOS and the Linux AppImage update themselves.
        const bool inPlace = UpdateInstaller::canInstall(info);
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon)
                                         .withTitle("OHMPACKS " + version + " is available")
                                         .withMessage(message)
                                         .withButton(inPlace ? "Install and Restart" : "Download")
                                         .withButton("Skip This Version").withButton("Later"),
                                     [safe, target, version, inPlace, info](int choice) {
            if (choice == 1 && inPlace && safe) safe->installUpdate(info);
            else if (choice == 1) target.launchInDefaultBrowser();
            else if (choice == 2 && safe) safe->updates.skipVersion(version); // Later and Escape return 0
        });
    });
}

void MainComponent::installUpdate(const ohm::ReleaseInfo& info)
{
    if (updateInstaller.busy()) return;
    const juce::String version = theme::utf8(info.version);
    updateProgress = 0.0;
    updateProgressWindow = std::make_unique<juce::AlertWindow>("Downloading OHMPACKS " + version,
                                                               "The update is checked against GitHub's checksum before it is installed.",
                                                               juce::MessageBoxIconType::NoIcon);
    updateProgressWindow->addProgressBarComponent(updateProgress);
    updateProgressWindow->addButton("Cancel", 0);
    juce::Component::SafePointer<MainComponent> safe(this);
    updateProgressWindow->enterModalState(true, juce::ModalCallbackFunction::create([safe](int) {
        if (safe) safe->updateInstaller.cancel(); // Cancel (a finished download closes the window itself)
    }), false);
    updateInstaller.start(info,
        [safe](float p) { if (safe) safe->updateProgress = p; },
        [safe, version](bool ok, juce::File installer, juce::String error) {
            if (!safe) return;
            if (auto* w = safe->updateProgressWindow.get()) {
                w->exitModalState(1);
                w->setVisible(false);
            }
            if (!ok) {
                if (error != "Download cancelled.") safe->showError("Update not installed", error);
                return;
            }
            // Save first if needed, then hand over to the installer and quit.
            safe->confirmDiscard([safe, installer](bool go) {
                if (!go || !safe) return;
                juce::String err;
                if (!UpdateInstaller::launchInstall(installer, err)) { safe->showError("Update not installed", err); return; }
                juce::JUCEApplication::getInstance()->quit();
            });
        });
}

void MainComponent::importAudio()
{
    chooser = std::make_unique<juce::FileChooser>("Import audio", juce::File(), platform::patterns("*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3"));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = platform::pickedFile(fc);
        if (f == juce::File()) return;
        juce::String err;
        if (!session.importAudio(f, err)) showError("Could not import " + f.getFileName(), err);
    });
}

void MainComponent::importMidi()
{
    chooser = std::make_unique<juce::FileChooser>("Import MIDI", juce::File(), platform::patterns("*.mid;*.midi;*.smf"));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this](const juce::FileChooser& fc) {
        const auto f = platform::pickedFile(fc);
        if (f == juce::File()) return;
        juce::String err, report;
        if (!session.importMidi(f, err, &report)) showError("Could not import " + f.getFileName(), err);
    });
}

bool MainComponent::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (const auto& f : files)
        if (juce::File(f).hasFileExtension("mid;midi;smf;wav;aif;aiff;flac;ogg;ohm")) return true;
    return false;
}

void MainComponent::filesDropped(const juce::StringArray& paths, int, int)
{
    juce::Array<juce::File> audio;
    juce::String errors;
    for (const auto& path : paths) {
        const juce::File f(path);
        juce::String err;
        if (f.hasFileExtension("mid;midi;smf")) {
            if (!session.importMidi(f, err)) errors << f.getFileName() << ": " << err << "\n";
        } else if (f.hasFileExtension("wav;aif;aiff;flac;ogg")) {
            audio.add(f);
        } else if (f.hasFileExtension("ohm") && paths.size() == 1) {
            confirmDiscard([this, f](bool ok) {
                juce::String why;
                if (ok) warnIfOpenElsewhere(f);
                if (ok && !session.load(f, why)) showError("Could not open " + f.getFileName(), why);
            });
        }
    }
    juce::String err;
    if (!audio.isEmpty() && !session.importAudioTracks(audio, err)) errors << err << "\n";
    if (errors.isNotEmpty()) showError("Could not import", errors.trim());
}

void MainComponent::importStems()
{
    chooser = std::make_unique<juce::FileChooser>("Import audio as new tracks", juce::File(), platform::patterns("*.wav;*.aif;*.aiff;*.flac;*.ogg"));
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles |
                             juce::FileBrowserComponent::canSelectMultipleItems,
                         [this](const juce::FileChooser& fc) {
                             const auto files = platform::pickedFiles(fc);
                             if (files.isEmpty()) return;
                             juce::String err;
                             if (!session.importAudioTracks(files, err)) showError("Could not import", err);
                         });
}

void MainComponent::showAudioSettings()
{
    auto* selector = new juce::AudioDeviceSelectorComponent(deviceManager, 0, 2, 0, 2, true, false, true, false);
    selector->setSize(520, 420);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(selector);
    o.dialogTitle = "Audio settings";
    o.dialogBackgroundColour = theme::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::confirmDiscard(std::function<void(bool)> done)
{
    if (!session.dirty) { done(true); return; }
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)
                                     .withTitle("Save changes?")
                                     .withMessage("Save the changes to " + session.displayName().upToFirstOccurrenceOf(" *", false, false) + " first?")
                                     .withButton("Save").withButton("Don't Save").withButton("Cancel"),
                                 [this, done](int r) {
        if (r == 1) saveProject(false, done); // Save
        else if (r == 2) done(true);          // Don't Save
        else done(false);                     // Cancel
    });
}
