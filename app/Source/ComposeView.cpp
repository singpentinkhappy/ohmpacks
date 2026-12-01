#include "ComposeView.h"

#include <cmath>

namespace {
const char* kKeys[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
}

void ComposeView::slider(juce::Slider& s, double lo, double hi, double step)
{
    s.setSliderStyle(juce::Slider::LinearHorizontal);
    s.setRange(lo, hi, step);
    s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 20);
    s.setWantsKeyboardFocus(false);
}

ComposeView::ComposeView(Session& s) : session(s)
{
    req.seed = static_cast<unsigned>(juce::Random::getSystemRandom().nextInt(1 << 30)) + 1u;
    title.setText("AI Compose", juce::dontSendNotification);
    title.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, theme::ink);
    addAndMakeVisible(title);
    promptLabel.setText("Describe the song (English or Indonesian), or set it below:", juce::dontSendNotification);
    promptLabel.setColour(juce::Label::textColourId, theme::mute);
    addAndMakeVisible(promptLabel);
    prompt.setMultiLine(true, true);
    prompt.setReturnKeyStartsNewLine(false);
    prompt.setTextToShowWhenEmpty("e.g. dangdut koplo 140 bpm sedih, suling lead  /  gamelan pelog lancaran  /  lofi chill in A minor",
                                  theme::mute);
    prompt.setFont(juce::FontOptions(15.0f));
    prompt.onTextChange = [this] { fromPrompt(); };
    prompt.onReturnKey = [this] { compose(); };
    addAndMakeVisible(prompt);

    auto label = [this](juce::Label& l, const char* text) {
        l.setText(text, juce::dontSendNotification);
        l.setColour(juce::Label::textColourId, theme::mute);
        l.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(l);
    };
    label(genreL, "Genre"); label(moodL, "Mood"); label(tempoL, "Tempo"); label(keyL, "Key"); label(scaleL, "Scale");
    label(lengthL, "Length"); label(energyL, "Energy"); label(complexityL, "Complexity"); label(swingL, "Swing");

    const auto& gs = ohm::composerGenres();
    for (size_t i = 0; i < gs.size(); ++i) genre.addItem(theme::utf8(gs[i].name), static_cast<int>(i) + 1);
    genre.onChange = [this] { req.genre = ohm::composerGenres()[static_cast<size_t>(std::max(0, genre.getSelectedId() - 1))].id; refreshSummary(); };
    const auto& ms = ohm::composerMoods();
    for (size_t i = 0; i < ms.size(); ++i) mood.addItem(theme::utf8(ms[i]), static_cast<int>(i) + 1);
    mood.onChange = [this] { req.mood = ohm::composerMoods()[static_cast<size_t>(std::max(0, mood.getSelectedId() - 1))]; refreshSummary(); };
    key.addItem("Auto", 1);
    for (int k = 0; k < 12; ++k) key.addItem(kKeys[k], k + 2);
    key.onChange = [this] { req.key = key.getSelectedId() - 2; refreshSummary(); };
    scale.addItem("Auto (genre and mood)", 1);
    const auto& ts = ohm::builtInTunings();
    for (size_t i = 0; i < ts.size(); ++i) scale.addItem(theme::utf8(ts[i].name), static_cast<int>(i) + 2);
    scale.onChange = [this] {
        const int id = scale.getSelectedId();
        req.scale = id >= 2 ? ohm::builtInTunings()[static_cast<size_t>(id - 2)].id : std::string();
        refreshSummary();
    };
    for (auto* c : {&genre, &mood, &key, &scale}) { c->setWantsKeyboardFocus(false); addAndMakeVisible(*c); }

    slider(tempo, 0, 200, 1);
    tempo.textFromValueFunction = [](double v) { return v < 40 ? juce::String("Auto") : juce::String(juce::roundToInt(v)); };
    tempo.onValueChange = [this] { req.bpm = tempo.getValue() < 40 ? 0.0 : tempo.getValue(); refreshSummary(); };
    slider(length, 0, 128, 4);
    length.textFromValueFunction = [](double v) { return v < 4 ? juce::String("Auto") : juce::String(juce::roundToInt(v)) + " bars"; };
    length.onValueChange = [this] { req.bars = length.getValue() < 4 ? 0 : juce::roundToInt(length.getValue()); refreshSummary(); };
    for (auto* sl : {&energy, &complexity, &swing}) {
        slider(*sl, 0, 1, 0.01);
        sl->textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100)) + "%"; };
    }
    energy.onValueChange = [this] { req.energy = energy.getValue(); };
    complexity.onValueChange = [this] { req.complexity = complexity.getValue(); };
    swing.onValueChange = [this] { req.swing = swing.getValue(); };
    for (auto* sl : {&tempo, &length, &energy, &complexity, &swing}) addAndMakeVisible(*sl);

    summary.setColour(juce::Label::textColourId, theme::brass);
    summary.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    addAndMakeVisible(summary);
    note.setColour(juce::Label::textColourId, theme::mute);
    note.setFont(juce::FontOptions(12.0f));
    note.setJustificationType(juce::Justification::topLeft);
    addAndMakeVisible(note);

    composeButton.setColour(juce::TextButton::buttonColourId, theme::brass);
    composeButton.setColour(juce::TextButton::textColourOffId, theme::bg);
    composeButton.onClick = [this] { compose(); };
    cancelButton.onClick = [this] { if (onDone) onDone(); };
    addAndMakeVisible(composeButton);
    addAndMakeVisible(cancelButton);

    // Start from the last composed song's settings, if any.
    ohm::ComposeRequest saved;
    if (ohm::savedRequest(session.project, saved)) {
        const unsigned seed = req.seed;
        req = saved;
        req.seed = seed;
        prompt.setText(theme::utf8(req.prompt), juce::dontSendNotification);
    }
    refreshControls();
    setSize(620, 470);
}

void ComposeView::setPrompt(const juce::String& text)
{
    prompt.setText(text, juce::dontSendNotification);
    fromPrompt();
}

void ComposeView::fromPrompt()
{
    ohm::ComposeRequest base;
    base.seed = req.seed;
    base.energy = energy.getValue();
    base.complexity = complexity.getValue();
    base.swing = swing.getValue();
    req = ohm::parsePrompt(prompt.getText().toStdString(), base);
    refreshControls();
}

void ComposeView::refreshControls()
{
    const auto& gs = ohm::composerGenres();
    for (size_t i = 0; i < gs.size(); ++i) if (gs[i].id == req.genre) genre.setSelectedId(static_cast<int>(i) + 1, juce::dontSendNotification);
    const auto& ms = ohm::composerMoods();
    for (size_t i = 0; i < ms.size(); ++i) if (ms[i] == req.mood) mood.setSelectedId(static_cast<int>(i) + 1, juce::dontSendNotification);
    key.setSelectedId(req.key >= 0 ? req.key % 12 + 2 : 1, juce::dontSendNotification);
    scale.setSelectedId(1, juce::dontSendNotification);
    const auto& ts = ohm::builtInTunings();
    for (size_t i = 0; i < ts.size(); ++i) if (ts[i].id == req.scale) scale.setSelectedId(static_cast<int>(i) + 2, juce::dontSendNotification);
    tempo.setValue(req.bpm, juce::dontSendNotification);
    length.setValue(req.bars, juce::dontSendNotification);
    energy.setValue(req.energy, juce::dontSendNotification);
    complexity.setValue(req.complexity, juce::dontSendNotification);
    swing.setValue(req.swing, juce::dontSendNotification);
    for (auto* sl : {&tempo, &length, &energy, &complexity, &swing}) sl->updateText();
    refreshSummary();
}

void ComposeView::refreshSummary()
{
    summary.setText(theme::utf8(ohm::describeRequest(req)), juce::dontSendNotification);
    int locked = 0;
    for (const auto& t : session.project.tracks) if (t.locked && t.kind == ohm::Track::Kind::Instrument) ++locked;
    juce::String text = "Every part becomes its own track of notes you can edit, with the song's sections on the ruler. ";
    if (locked > 0)
        text << juce::String(locked) << " locked track" << (locked == 1 ? "" : "s") << " will be kept, and the song keeps its tempo, key and scale so they still fit.";
    else
        text << "It replaces the instrument tracks (undo brings them back); audio tracks stay. To keep a part, lock its track first (right-click its name > Lock).";
    note.setText(text, juce::dontSendNotification);
}

void ComposeView::compose()
{
    req.prompt = prompt.getText().toStdString();
    session.compose(req);
    req.seed = req.seed * 1103515245u + 12345u; // composing again gives a new song
    if (onDone) onDone();
}

void ComposeView::paint(juce::Graphics& g) { g.fillAll(theme::panel); }

void ComposeView::resized()
{
    auto r = getLocalBounds().reduced(18, 14);
    title.setBounds(r.removeFromTop(28));
    promptLabel.setBounds(r.removeFromTop(22));
    prompt.setBounds(r.removeFromTop(62));
    r.removeFromTop(10);
    auto row = [&](juce::Label& l1, juce::Component& c1, juce::Label& l2, juce::Component& c2) {
        auto line = r.removeFromTop(28);
        r.removeFromTop(6);
        auto left = line.removeFromLeft(line.getWidth() / 2);
        l1.setBounds(left.removeFromLeft(80));
        left.removeFromLeft(8);
        c1.setBounds(left.reduced(0, 1).withTrimmedRight(10));
        l2.setBounds(line.removeFromLeft(80));
        line.removeFromLeft(8);
        c2.setBounds(line.reduced(0, 1));
    };
    row(genreL, genre, moodL, mood);
    row(keyL, key, scaleL, scale);
    row(tempoL, tempo, lengthL, length);
    row(energyL, energy, complexityL, complexity);
    {
        auto line = r.removeFromTop(28);
        r.removeFromTop(6);
        auto left = line.removeFromLeft(line.getWidth() / 2);
        swingL.setBounds(left.removeFromLeft(80));
        left.removeFromLeft(8);
        swing.setBounds(left.reduced(0, 1).withTrimmedRight(10));
    }
    r.removeFromTop(4);
    summary.setBounds(r.removeFromTop(24));
    auto buttons = r.removeFromBottom(34);
    composeButton.setBounds(buttons.removeFromRight(120));
    buttons.removeFromRight(8);
    cancelButton.setBounds(buttons.removeFromRight(90));
    note.setBounds(r.reduced(0, 4));
}

void ComposeView::show(Session& session)
{
    auto* view = new ComposeView(session);
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned(view);
    o.dialogTitle = "AI Compose";
    o.dialogBackgroundColour = theme::panel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = false;
    auto* window = o.launchAsync();
    view->onDone = [window] { if (window) window->exitModalState(0); };
    juce::Component::SafePointer<ComposeView> safe(view);
    juce::MessageManager::callAsync([safe] { if (safe) safe->prompt.grabKeyboardFocus(); });
}
