#include "AssistantView.h"

#include <thread>

namespace {
void heading(juce::Label& l, const juce::String& text)
{
    l.setText(text, juce::dontSendNotification);
    l.setFont(juce::FontOptions(14.0f, juce::Font::bold));
    l.setColour(juce::Label::textColourId, theme::brass);
}
void small(juce::Label& l)
{
    l.setFont(juce::FontOptions(12.5f));
    l.setColour(juce::Label::textColourId, theme::mute);
    l.setJustificationType(juce::Justification::topLeft);
}
} // namespace

AssistantView::AssistantView(Session& s) : session(s)
{
    askLabel.setText("Ask", juce::dontSendNotification);
    askLabel.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    askLabel.setColour(juce::Label::textColourId, theme::ink);
    addAndMakeVisible(askLabel);

    command.setFont(juce::FontOptions(15.0f));
    command.setTextToShowWhenEmpty("make the chorus louder  \xc2\xb7  tambah gong setiap 4 bar  \xc2\xb7  ganti tangga nada ke pelog",
                                   theme::mute);
    command.setColour(juce::TextEditor::backgroundColourId, theme::panel2);
    command.setColour(juce::TextEditor::outlineColourId, theme::line);
    command.onReturnKey = [this] { runCommand(command.getText()); };
    addAndMakeVisible(command);
    runButton.onClick = [this] { runCommand(command.getText()); };
    addAndMakeVisible(runButton);
    examplesButton.onClick = [this] {
        juce::PopupMenu m;
        const auto& ex = ohm::commandExamples();
        for (size_t i = 0; i < ex.size(); ++i) m.addItem(static_cast<int>(i) + 1, theme::utf8(ex[i]));
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&examplesButton), [this](int r) {
            if (r <= 0) return;
            command.setText(theme::utf8(ohm::commandExamples()[static_cast<size_t>(r - 1)]), false);
            command.grabKeyboardFocus();
        });
    };
    addAndMakeVisible(examplesButton);
    result.setFont(juce::FontOptions(13.0f));
    result.setColour(juce::Label::textColourId, theme::mute);
    result.setText("Type what you want changed, in English or Indonesian, and press Enter. Every change can be undone.",
                   juce::dontSendNotification);
    addAndMakeVisible(result);

    // ---- autocorrection
    heading(autoTitle, "Autocorrect");
    addAndMakeVisible(autoTitle);
    strengthLabel.setText("Strength", juce::dontSendNotification);
    small(strengthLabel);
    addAndMakeVisible(strengthLabel);
    strength.setSliderStyle(juce::Slider::LinearBar);
    strength.setRange(0.1, 1.0, 0.05);
    strength.setValue(0.7, juce::dontSendNotification);
    strength.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100)) + "%"; };
    strength.updateText();
    strength.setTooltip("How far notes move to the grid. Below 100% the playing keeps its feel; notes already close stay put.");
    strength.setWantsKeyboardFocus(false);
    addAndMakeVisible(strength);
    quantizeButton.setTooltip("Selected track: move notes towards the grid, keeping chords and the human feel");
    quantizeButton.onClick = [this] {
        const int t = session.selected;
        if (t < 0 || t >= static_cast<int>(session.project.tracks.size())) return;
        ohm::QuantizeOptions o;
        o.grid = session.grid;
        o.strength = strength.getValue();
        o.keep = o.strength >= 0.99 ? 0.0 : 0.15;
        session.edit([&](ohm::Project& p) { auto& tr = p.tracks[static_cast<size_t>(t)]; tr.notes = ohm::smartQuantize(tr.notes, o); });
        setStatus("Quantized " + theme::utf8(session.project.tracks[static_cast<size_t>(t)].name) + " at " +
                  juce::String(juce::roundToInt(o.strength * 100)) + "%");
    };
    addAndMakeVisible(quantizeButton);
    humanizeButton.setTooltip("Selected track: small changes in timing and velocity, stronger downbeats");
    humanizeButton.onClick = [this] {
        const int t = session.selected;
        if (t < 0 || t >= static_cast<int>(session.project.tracks.size())) return;
        const double amount = strength.getValue();
        const unsigned seed = static_cast<unsigned>(juce::Time::getMillisecondCounter());
        session.edit([&](ohm::Project& p) { auto& tr = p.tracks[static_cast<size_t>(t)]; tr.notes = ohm::humanize(tr.notes, amount, seed); });
        setStatus("Humanized " + theme::utf8(session.project.tracks[static_cast<size_t>(t)].name));
    };
    addAndMakeVisible(humanizeButton);
    wrongButton.setTooltip("Selected track: notes on strong beats that clash with the chord");
    wrongButton.onClick = [this] { findWrongNotes(); };
    addAndMakeVisible(wrongButton);
    small(chords);
    addAndMakeVisible(chords);
    sectionBox.setTextWhenNothingSelected("Section");
    sectionBox.setWantsKeyboardFocus(false);
    addAndMakeVisible(sectionBox);
    reharmButton.setTooltip("Other chords that fit this section");
    reharmButton.onClick = [this] { suggestReharm(sectionBox.getSelectedItemIndex()); };
    addAndMakeVisible(reharmButton);

    // ---- mix
    heading(mixTitle, "Mix Assistant");
    addAndMakeVisible(mixTitle);
    mixButton.setTooltip("Listens to every part on its own: levels by role, low cuts, compression and parts that cover each other");
    mixButton.onClick = [this] { analyseMix(); };
    addAndMakeVisible(mixButton);

    // ---- master
    heading(masterTitle, "Master Assistant");
    addAndMakeVisible(masterTitle);
    for (size_t i = 0; i < ohm::masterTargets().size(); ++i) {
        const auto& t = ohm::masterTargets()[i];
        targetBox.addItem(theme::utf8(t.name) + "  (" + juce::String(t.lufs, 0) + " LUFS)", static_cast<int>(i) + 1);
    }
    targetBox.setSelectedItemIndex(0, juce::dontSendNotification);
    targetBox.setWantsKeyboardFocus(false);
    addAndMakeVisible(targetBox);
    masterButton.setTooltip("Builds Tilt EQ, Multiband Compressor and Limiter on the master and sets them for the target loudness");
    masterButton.onClick = [this] {
        const int i = targetBox.getSelectedItemIndex();
        if (i >= 0) master(ohm::masterTargets()[static_cast<size_t>(i)].id);
    };
    addAndMakeVisible(masterButton);
    small(masterInfo);
    masterInfo.setText("Loudness and true peak are measured on the whole song.", juce::dontSendNotification);
    addAndMakeVisible(masterInfo);

    // ---- suggestions
    heading(listTitle, "Suggestions");
    addAndMakeVisible(listTitle);
    list.setModel(this);
    list.setRowHeight(24);
    list.setColour(juce::ListBox::backgroundColourId, theme::panel);
    list.setOutlineThickness(0);
    addAndMakeVisible(list);
    applyButton.onClick = [this] { applyChecked(); };
    allButton.onClick = [this] { for (auto& it : items) it.checked = true; list.repaint(); };
    noneButton.onClick = [this] { for (auto& it : items) it.checked = false; list.repaint(); };
    for (auto* b : {&applyButton, &allButton, &noneButton}) { b->setWantsKeyboardFocus(false); addAndMakeVisible(b); }
    for (auto* b : {&runButton, &examplesButton, &quantizeButton, &humanizeButton, &wrongButton, &reharmButton, &mixButton, &masterButton})
        b->setWantsKeyboardFocus(false);

    session.addChangeListener(this);
    refreshSections();
    refreshChords();
}

AssistantView::~AssistantView()
{
    alive->store(false);
    session.removeChangeListener(this);
    list.setModel(nullptr);
}

void AssistantView::paint(juce::Graphics& g)
{
    g.fillAll(theme::bg);
    const int top = 86, colH = 150;
    const int w = (getWidth() - 40) / 3;
    g.setColour(theme::panel);
    for (int c = 0; c < 3; ++c) g.fillRoundedRectangle(static_cast<float>(10 + c * (w + 10)), static_cast<float>(top), static_cast<float>(w), colH, 6);
}

void AssistantView::resized()
{
    auto r = getLocalBounds().reduced(10);
    auto ask = r.removeFromTop(32);
    askLabel.setBounds(ask.removeFromLeft(40));
    examplesButton.setBounds(ask.removeFromRight(86));
    ask.removeFromRight(6);
    runButton.setBounds(ask.removeFromRight(60));
    ask.removeFromRight(6);
    command.setBounds(ask);
    r.removeFromTop(4);
    result.setBounds(r.removeFromTop(34));
    r.removeFromTop(6);

    auto cols = r.removeFromTop(150);
    const int w = (getWidth() - 40) / 3;
    auto col = [&](int c) { return juce::Rectangle<int>(10 + c * (w + 10), cols.getY(), w, cols.getHeight()).reduced(10, 8); };
    {
        auto a = col(0);
        autoTitle.setBounds(a.removeFromTop(20));
        auto row = a.removeFromTop(24);
        strengthLabel.setBounds(row.removeFromLeft(62));
        strength.setBounds(row);
        a.removeFromTop(6);
        row = a.removeFromTop(26);
        const int bw = (row.getWidth() - 12) / 3;
        quantizeButton.setBounds(row.removeFromLeft(bw));
        row.removeFromLeft(6);
        humanizeButton.setBounds(row.removeFromLeft(bw));
        row.removeFromLeft(6);
        wrongButton.setBounds(row);
        a.removeFromTop(6);
        row = a.removeFromTop(26);
        reharmButton.setBounds(row.removeFromRight(110));
        row.removeFromRight(6);
        sectionBox.setBounds(row);
        a.removeFromTop(4);
        chords.setBounds(a);
    }
    {
        auto a = col(1);
        mixTitle.setBounds(a.removeFromTop(20));
        a.removeFromTop(4);
        mixButton.setBounds(a.removeFromTop(28).removeFromLeft(160));
    }
    {
        auto a = col(2);
        masterTitle.setBounds(a.removeFromTop(20));
        a.removeFromTop(4);
        auto row = a.removeFromTop(26);
        masterButton.setBounds(row.removeFromRight(90));
        row.removeFromRight(6);
        targetBox.setBounds(row);
        a.removeFromTop(6);
        masterInfo.setBounds(a);
    }
    r.removeFromTop(10);
    auto bar = r.removeFromTop(26);
    listTitle.setBounds(bar.removeFromLeft(r.getWidth() / 2));
    applyButton.setBounds(bar.removeFromRight(120));
    bar.removeFromRight(6);
    noneButton.setBounds(bar.removeFromRight(56));
    bar.removeFromRight(6);
    allButton.setBounds(bar.removeFromRight(46));
    r.removeFromTop(4);
    list.setBounds(r);
}

void AssistantView::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool)
{
    if (row < 0 || row >= static_cast<int>(items.size())) return;
    const auto& it = items[static_cast<size_t>(row)];
    if (row % 2) { g.setColour(theme::panel2); g.fillRect(0, 0, width, height); }
    const juce::Rectangle<float> box(8.0f, (height - 14) / 2.0f, 14.0f, 14.0f);
    g.setColour(theme::line);
    g.drawRoundedRectangle(box, 3, 1.5f);
    if (it.checked) { g.setColour(theme::brass); g.fillRoundedRectangle(box.reduced(3), 2); }
    g.setColour(it.checked ? theme::ink : theme::mute);
    g.setFont(juce::FontOptions(13.0f));
    g.drawFittedText(it.text, 30, 0, width - 36, height, juce::Justification::centredLeft, 1);
}

void AssistantView::listBoxItemClicked(int row, const juce::MouseEvent&)
{
    if (row < 0 || row >= static_cast<int>(items.size())) return;
    items[static_cast<size_t>(row)].checked = !items[static_cast<size_t>(row)].checked;
    list.repaintRow(row);
}

void AssistantView::changeListenerCallback(juce::ChangeBroadcaster*)
{
    refreshSections();
    refreshChords();
    // Suggestions made for another track are no longer valid.
    if (mode == Mode::WrongNotes && itemsTrack != session.selected) setItems(Mode::None, {}, "Suggestions");
}

void AssistantView::refreshSections()
{
    juce::StringArray names;
    for (const auto& s : session.project.sections) names.add(theme::utf8(s.name) + "  (bar " + juce::String(juce::roundToInt(s.start / 4) + 1) + ")");
    juce::StringArray have;
    for (int i = 0; i < sectionBox.getNumItems(); ++i) have.add(sectionBox.getItemText(i));
    if (names == have) return;
    const int sel = sectionBox.getSelectedItemIndex();
    sectionBox.clear(juce::dontSendNotification);
    sectionBox.addItemList(names, 1);
    if (!names.isEmpty()) sectionBox.setSelectedItemIndex(juce::jlimit(0, names.size() - 1, sel < 0 ? 0 : sel), juce::dontSendNotification);
    sectionBox.setEnabled(!names.isEmpty());
}

void AssistantView::refreshChords()
{
    const auto g = ohm::detectChords(session.project);
    juce::String text = "Chords:";
    int shown = 0;
    for (const auto& c : g) {
        if (shown >= 16) { text << " ..."; break; }
        text << " " << theme::utf8(c.name);
        ++shown;
    }
    if (g.empty()) text = "Chords: none yet";
    chords.setText(text, juce::dontSendNotification);
}

void AssistantView::setItems(Mode m, std::vector<Item> l, const juce::String& title)
{
    mode = m;
    items = std::move(l);
    listTitle.setText(title, juce::dontSendNotification);
    applyButton.setEnabled(!items.empty());
    list.updateContent();
    list.repaint();
}

void AssistantView::setStatus(const juce::String& text, bool good)
{
    result.setText(text, juce::dontSendNotification);
    result.setColour(juce::Label::textColourId, good ? theme::green : theme::red);
}

juce::String AssistantView::runCommand(const juce::String& text)
{
    if (text.trim().isEmpty()) return {};
    if (text.containsIgnoreCase("master")) juce::MouseCursor::showWaitCursor();
    ohm::CommandResult res;
    ohm::Project copy = session.project;
    res = ohm::runCommand(copy, text.toStdString(), session.pool, &session.customInstruments());
    if (res.ok) session.edit([&](ohm::Project& p) { p = copy; });
    juce::MouseCursor::hideWaitCursor();
    setStatus(theme::utf8(res.message), res.ok);
    if (res.ok) command.clear();
    return theme::utf8(res.message);
}

void AssistantView::findWrongNotes()
{
    const int t = session.selected;
    if (t < 0 || t >= static_cast<int>(session.project.tracks.size())) return;
    issues = ohm::findWrongNotes(session.project, t);
    itemsTrack = t;
    std::vector<Item> l;
    for (const auto& is : issues) l.push_back({theme::utf8(is.reason), true});
    const juce::String name = theme::utf8(session.project.tracks[static_cast<size_t>(t)].name);
    setItems(Mode::WrongNotes, std::move(l), "Wrong notes in " + name);
    setStatus(issues.empty() ? "No notes in " + name + " clash with the chords" : juce::String(static_cast<int>(issues.size())) + " notes in " + name + " clash with the chords");
}

void AssistantView::suggestReharm(int section)
{
    reharms = ohm::reharmonize(session.project, section);
    std::vector<Item> l;
    for (const auto& r : reharms) l.push_back({theme::utf8(r.text), false});
    const juce::String name = section >= 0 && section < static_cast<int>(session.project.sections.size())
                                  ? theme::utf8(session.project.sections[static_cast<size_t>(section)].name) : juce::String("this section");
    setItems(Mode::Reharm, std::move(l), "Other chords for " + name);
    setStatus(reharms.empty() ? "No substitutions for " + name + " (needs chords in a 7-note scale)" : "Tick the chords to try, then Apply");
}

void AssistantView::analyseMix(bool background)
{
    if (working.load()) return;
    working = true;
    setStatus("Listening to each part...", true);
    mixButton.setEnabled(false);
    auto job = [this, project = session.project, pool = session.pool, custom = session.customInstruments(), alive = alive]() {
        auto rep = ohm::mixSuggestions(project, pool, &custom);
        auto done = [this, rep, alive] {
            if (!alive->load()) return;
            advice = rep.advice;
            std::vector<Item> l;
            for (const auto& a : advice) l.push_back({theme::utf8(a.text), true});
            setItems(Mode::Mix, std::move(l), "Mix suggestions");
            setStatus(advice.empty() ? "The mix sits well: nothing to change" : juce::String(static_cast<int>(advice.size())) + " mix suggestions");
            mixButton.setEnabled(true);
            working = false;
        };
        if (juce::MessageManager::getInstance()->isThisTheMessageThread()) done();
        else juce::MessageManager::callAsync(done);
    };
    if (background) std::thread(job).detach();
    else job();
}

void AssistantView::master(const std::string& targetId, bool background)
{
    if (working.load()) return;
    working = true;
    masterButton.setEnabled(false);
    setStatus("Mastering: measuring the song...", true);
    auto job = [this, targetId, project = session.project, pool = session.pool, custom = session.customInstruments(), alive = alive]() mutable {
        auto res = ohm::masterFor(project, targetId, pool, &custom, false);
        auto done = [this, res, alive] {
            if (!alive->load()) return;
            if (res.ok) session.edit([&](ohm::Project& p) { p.masterEffects = res.chain; p.masterVolume = 1.0; });
            masterInfo.setText(res.ok ? "Before " + juce::String(res.lufsBefore, 1) + " LUFS, after " + juce::String(res.lufsAfter, 1) +
                                            " LUFS, true peak " + juce::String(res.truePeakAfter, 1) + " dBTP. The chain is on the Effects tab (Master)."
                                      : juce::String("Nothing was changed."),
                               juce::dontSendNotification);
            setStatus(theme::utf8(res.summary), res.ok);
            masterButton.setEnabled(true);
            working = false;
        };
        if (juce::MessageManager::getInstance()->isThisTheMessageThread()) done();
        else juce::MessageManager::callAsync(done);
    };
    if (background) std::thread(job).detach();
    else job();
}

int AssistantView::applyChecked()
{
    int n = 0;
    if (mode == Mode::WrongNotes) {
        const int t = itemsTrack;
        if (t < 0 || t >= static_cast<int>(session.project.tracks.size())) return 0;
        session.edit([&](ohm::Project& p) {
            auto& notes = p.tracks[static_cast<size_t>(t)].notes;
            for (size_t i = 0; i < issues.size() && i < items.size(); ++i)
                if (items[i].checked && issues[i].note < static_cast<int>(notes.size()) && notes[static_cast<size_t>(issues[i].note)].degree == issues[i].degree) {
                    notes[static_cast<size_t>(issues[i].note)].degree = issues[i].suggestion;
                    ++n;
                }
        });
        setStatus("Fixed " + juce::String(n) + " notes");
        findWrongNotes();
        setStatus("Fixed " + juce::String(n) + " notes");
        return n;
    }
    if (mode == Mode::Mix) {
        std::vector<ohm::MixAdvice> chosen;
        for (size_t i = 0; i < advice.size() && i < items.size(); ++i)
            if (items[i].checked) chosen.push_back(advice[i]);
        session.edit([&](ohm::Project& p) { n = ohm::applyMixAdvice(p, chosen); });
        setStatus("Applied " + juce::String(n) + " mix suggestions");
    } else if (mode == Mode::Reharm) {
        session.edit([&](ohm::Project& p) {
            for (size_t i = 0; i < reharms.size() && i < items.size(); ++i)
                if (items[i].checked) { ohm::applyReharm(p, reharms[i]); ++n; }
        });
        setStatus("Changed " + juce::String(n) + " chords; the accompaniment moved with them");
    }
    setItems(Mode::None, {}, "Suggestions");
    return n;
}
