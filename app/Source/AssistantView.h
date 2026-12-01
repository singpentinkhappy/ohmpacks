#pragma once
// Assistant tab: plain-language commands ("make the chorus louder", "tambah
// gong setiap 4 bar"), autocorrection on the selected track (smart quantize,
// humanize, notes that clash with the chords, chords and reharmonization), the
// mix assistant (levels by role, low cuts, compression, masking) and the
// master assistant (Spotify, Apple Music, YouTube, TikTok, CD, Club targets).
// Suggestions are listed with a tick box each; Apply makes one undo step.

#include "Session.h"
#include "Theme.h"

#include "ohm/Assist.h"

#include <atomic>

class AssistantView final : public juce::Component,
                            private juce::ChangeListener,
                            private juce::ListBoxModel {
public:
    explicit AssistantView(Session& session);
    ~AssistantView() override;
    void resized() override;
    void paint(juce::Graphics&) override;

    // Also used by the self-test.
    juce::String runCommand(const juce::String& text);           // one undo step
    void findWrongNotes();
    void suggestReharm(int section);
    void analyseMix(bool background = true);
    void master(const std::string& targetId, bool background = true);
    int applyChecked();                                          // one undo step; returns how many
    int suggestionCount() const { return static_cast<int>(items.size()); }
    juce::String status() const { return result.getText(); }
    bool busy() const { return working.load(); }

private:
    enum class Mode { None, WrongNotes, Mix, Reharm };
    struct Item { juce::String text; bool checked = true; };

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    int getNumRows() override { return static_cast<int>(items.size()); }
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemClicked(int row, const juce::MouseEvent&) override;
    void refreshChords();
    void refreshSections();
    void setItems(Mode m, std::vector<Item> list, const juce::String& heading);
    void setStatus(const juce::String& text, bool good = true);

    Session& session;
    juce::Label askLabel, result, autoTitle, mixTitle, masterTitle, chords, listTitle, strengthLabel, masterInfo;
    juce::TextEditor command;
    juce::TextButton runButton{"Run"}, examplesButton{"Examples"};
    juce::Slider strength;
    juce::TextButton quantizeButton{"Smart Quantize"}, humanizeButton{"Humanize"}, wrongButton{"Find Wrong Notes"},
        reharmButton{"Reharmonize"}, mixButton{"Analyse Mix"}, masterButton{"Master"}, applyButton{"Apply Checked"},
        allButton{"All"}, noneButton{"None"};
    juce::ComboBox sectionBox, targetBox;
    juce::ListBox list;

    Mode mode = Mode::None;
    std::vector<Item> items;
    int itemsTrack = -1;
    std::vector<ohm::NoteIssue> issues;
    std::vector<ohm::MixAdvice> advice;
    std::vector<ohm::Reharm> reharms;
    std::atomic<bool> working{false};
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
};
