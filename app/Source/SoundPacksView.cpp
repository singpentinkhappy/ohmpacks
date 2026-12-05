#include "SoundPacksView.h"

#include "ohm/SoundPacks.h"

namespace {
juce::String megabytes(juce::int64 bytes) { return juce::String(static_cast<double>(bytes) / 1.0e6, 1) + " MB"; }
} // namespace

SoundPacksView::SoundPacksView(Session& s) : session(s)
{
    useRecorded.setToggleState(session.soundPacks.useRecorded(), juce::dontSendNotification);
    useRecorded.onClick = [this] {
        session.soundPacks.setUseRecorded(useRecorded.getToggleState());
        session.refreshEngine();
    };
    addAndMakeVisible(useRecorded);
    list.setRowHeight(44);
    list.setColour(juce::ListBox::backgroundColourId, theme::panel2);
    addAndMakeVisible(list);
    action.setColour(juce::TextButton::buttonColourId, theme::brass);
    action.setColour(juce::TextButton::textColourOffId, theme::bg);
    action.onClick = [this] { act(); };
    refresh.onClick = [this] {
        status.setText("Looking for sound packs...", juce::dontSendNotification);
        session.soundPacks.fetchIndex([this](bool ok, std::vector<SoundPackManager::Available> l) { refreshList(ok, std::move(l)); });
    };
    addAndMakeVisible(action);
    addAndMakeVisible(refresh);
    status.setColour(juce::Label::textColourId, theme::mute);
    addAndMakeVisible(status);
    credits.setMultiLine(true);
    credits.setReadOnly(true);
    credits.setColour(juce::TextEditor::backgroundColourId, theme::panel);
    credits.setColour(juce::TextEditor::textColourId, theme::mute);
    addAndMakeVisible(credits);
    refreshList(false, session.soundPacks.installed());
    refreshCredits();
    refresh.onClick();
    setSize(640, 520);
}

void SoundPacksView::refreshList(bool ok, std::vector<SoundPackManager::Available> l)
{
    online = ok;
    packs = std::move(l);
    list.updateContent();
    list.repaint();
    if (!ok) status.setText("Offline: showing the packs on this device.", juce::dontSendNotification);
    else status.setText(juce::String(static_cast<int>(packs.size())) + " sound packs available.", juce::dontSendNotification);
    refreshButtons();
}

void SoundPacksView::refreshButtons()
{
    const int row = list.getSelectedRow();
    action.setEnabled(false);
    if (row < 0 || row >= static_cast<int>(packs.size()) || progress >= 0) { action.setButtonText("Download"); return; }
    const auto& p = packs[static_cast<size_t>(row)];
    if (p.installedVersion == 0) { action.setButtonText("Download (" + megabytes(p.bytes) + ")"); action.setEnabled(online); }
    else if (online && p.version > p.installedVersion) { action.setButtonText("Update"); action.setEnabled(true); }
    else if (p.downloaded) { action.setButtonText("Remove"); action.setEnabled(true); }
    else action.setButtonText("Installed with the app");
}

void SoundPacksView::refreshCredits()
{
    juce::String text = "Sample libraries used (all free to share, also commercially):\n\n";
    juce::StringArray seen;
    for (const auto& p : ohm::SoundLibrary::get().packs()) {
        auto add = [&](const std::string& credit, const std::string& license, const std::string& source) {
            const auto line = theme::utf8(credit) + "  (" + theme::utf8(license) + ")  " + theme::utf8(source);
            if (credit.empty() || seen.contains(line)) return;
            seen.add(line);
            text << "- " << line << "\n";
        };
        for (const auto& i : p.instruments) add(i.credit, i.license, i.source);
        for (const auto& i : p.impulses) add(i.credit, i.license, i.source);
    }
    if (seen.isEmpty()) text << "(no sound packs installed: every instrument is synthesized)\n";
    credits.setText(text, false);
}

void SoundPacksView::act()
{
    const int row = list.getSelectedRow();
    if (row < 0 || row >= static_cast<int>(packs.size())) return;
    const auto p = packs[static_cast<size_t>(row)];
    if (p.installedVersion > 0 && p.downloaded && !(online && p.version > p.installedVersion)) {
        session.soundPacks.remove(p.id);
        refreshList(online, online ? packs : session.soundPacks.installed());
        refresh.onClick();
        refreshCredits();
        return;
    }
    progress = 0;
    refreshButtons();
    status.setText("Downloading " + p.name + "...", juce::dontSendNotification);
    juce::Component::SafePointer<SoundPacksView> safe(this);
    session.soundPacks.download(p,
        [safe, name = p.name](float f) {
            if (!safe) return;
            safe->progress = f;
            safe->status.setText("Downloading " + name + "... " + juce::String(juce::roundToInt(f * 100)) + "%", juce::dontSendNotification);
        },
        [safe, name = p.name](bool ok, juce::String error) {
            if (!safe) return;
            safe->progress = -1;
            safe->status.setText(ok ? name + " installed." : error, juce::dontSendNotification);
            safe->refreshCredits();
            safe->refresh.onClick();
        });
}

void SoundPacksView::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= static_cast<int>(packs.size())) return;
    const auto& p = packs[static_cast<size_t>(row)];
    if (selected) g.fillAll(theme::brass.withAlpha(0.25f));
    g.setColour(theme::ink);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText(p.name, 10, 4, width - 20, 20, juce::Justification::centredLeft);
    juce::String state;
    if (p.installedVersion == 0) state = "Not installed" + theme::dot + megabytes(p.bytes);
    else if (p.version > p.installedVersion) state = "Update available" + theme::dot + megabytes(p.bytes);
    else state = (p.downloaded ? "Downloaded" : "Installed with the app") + theme::dot + megabytes(p.bytes);
    g.setColour(p.installedVersion > 0 ? theme::green : theme::mute);
    g.setFont(juce::FontOptions(13.0f));
    g.drawText(state, 10, 23, width - 20, 18, juce::Justification::centredLeft);
    g.setColour(theme::line);
    g.drawHorizontalLine(height - 1, 0.0f, static_cast<float>(width));
}

void SoundPacksView::paint(juce::Graphics& g) { g.fillAll(theme::panel); }

void SoundPacksView::resized()
{
    auto r = getLocalBounds().reduced(14);
    useRecorded.setBounds(r.removeFromTop(28));
    r.removeFromTop(6);
    list.setBounds(r.removeFromTop(220));
    r.removeFromTop(8);
    auto row = r.removeFromTop(30);
    action.setBounds(row.removeFromLeft(220));
    row.removeFromLeft(8);
    refresh.setBounds(row.removeFromLeft(90));
    row.removeFromLeft(8);
    status.setBounds(row);
    r.removeFromTop(8);
    credits.setBounds(r);
}
