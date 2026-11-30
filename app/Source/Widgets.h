#pragma once
// Small shared UI pieces.

#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"
#include "ohm/Instruments.h"
#include "ohm/Project.h"

#include <string>

namespace widgets {

constexpr int kSamplerItemBase = 10000; // combo / menu ids for the song's samplers

// Fills a combo with the instrument library grouped by category, then the song's
// own samplers. Library item ids are index + 1, samplers kSamplerItemBase + index.
inline void fillInstrumentCombo(juce::ComboBox& box, const ohm::Project* song = nullptr)
{
    box.clear(juce::dontSendNotification);
    const auto& lib = ohm::instrumentLibrary();
    for (const auto& cat : ohm::instrumentCategories()) {
        box.addSectionHeading(theme::utf8(cat));
        for (size_t i = 0; i < lib.size(); ++i)
            if (lib[i].category == cat) box.addItem(theme::utf8(lib[i].name), static_cast<int>(i) + 1);
    }
    if (song && !song->samplers.empty()) {
        box.addSectionHeading("My Samplers");
        for (size_t i = 0; i < song->samplers.size(); ++i)
            box.addItem(theme::utf8(song->samplers[i].name), kSamplerItemBase + static_cast<int>(i));
    }
}

// A signature of what fillInstrumentCombo shows, to refill only when it changes.
inline std::string instrumentComboSignature(const ohm::Project& song)
{
    std::string sig;
    for (const auto& d : song.samplers) sig += d.id + ":" + d.name + "|";
    return sig;
}

inline int instrumentItemId(const std::string& id, const ohm::Project* song = nullptr)
{
    if (song)
        for (size_t i = 0; i < song->samplers.size(); ++i)
            if (song->samplers[i].instrumentId() == id) return kSamplerItemBase + static_cast<int>(i);
    const auto& lib = ohm::instrumentLibrary();
    for (size_t i = 0; i < lib.size(); ++i)
        if (lib[i].id == id) return static_cast<int>(i) + 1;
    return 1;
}

inline std::string instrumentFromItemId(int itemId, const ohm::Project* song = nullptr)
{
    if (song && itemId >= kSamplerItemBase && itemId - kSamplerItemBase < static_cast<int>(song->samplers.size()))
        return song->samplers[static_cast<size_t>(itemId - kSamplerItemBase)].instrumentId();
    const auto& lib = ohm::instrumentLibrary();
    const size_t i = static_cast<size_t>(juce::jlimit(1, static_cast<int>(lib.size()), itemId) - 1);
    return lib[i].id;
}

// Pop-up menu of instruments by category, the song's samplers, and "New Sampler".
// Calls chosen(id), or newSampler() for the last item.
inline void showInstrumentMenu(juce::Component* target, const ohm::Project* song, std::function<void(std::string)> chosen,
                               std::function<void()> newSampler = {}, std::function<void()> capture = {})
{
    juce::PopupMenu menu;
    const auto& lib = ohm::instrumentLibrary();
    for (const auto& cat : ohm::instrumentCategories()) {
        juce::PopupMenu sub;
        for (size_t i = 0; i < lib.size(); ++i)
            if (lib[i].category == cat) sub.addItem(static_cast<int>(i) + 1, theme::utf8(lib[i].name + "   " + lib[i].description));
        menu.addSubMenu(theme::utf8(cat), sub);
    }
    if (song && !song->samplers.empty()) {
        juce::PopupMenu sub;
        for (size_t i = 0; i < song->samplers.size(); ++i)
            sub.addItem(kSamplerItemBase + static_cast<int>(i), theme::utf8(song->samplers[i].name));
        menu.addSubMenu("My Samplers", sub);
    }
    constexpr int kNew = 99999, kCapture = 99998;
    if (newSampler || capture) menu.addSeparator();
    if (newSampler) menu.addItem(kNew, "New Sampler from Audio Files...");
    if (capture) menu.addItem(kCapture, "Capture Anything from a Recording...");
    std::vector<std::string> samplerIds;
    if (song) for (const auto& d : song->samplers) samplerIds.push_back(d.instrumentId());
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target), [chosen, newSampler, capture, samplerIds](int r) {
        if (r == kNew) { if (newSampler) newSampler(); return; }
        if (r == kCapture) { if (capture) capture(); return; }
        if (r >= kSamplerItemBase) {
            if (r - kSamplerItemBase < static_cast<int>(samplerIds.size())) chosen(samplerIds[static_cast<size_t>(r - kSamplerItemBase)]);
            return;
        }
        if (r > 0) chosen(instrumentFromItemId(r));
    });
}

// Thin vertical line that follows the playhead without repainting its parent.
class Playhead final : public juce::Component {
public:
    Playhead() { setInterceptsMouseClicks(false, false); }
    void paint(juce::Graphics& g) override { g.fillAll(theme::brass); }
};

inline void styleToggle(juce::TextButton& b, juce::Colour on = theme::brass)
{
    b.setClickingTogglesState(true);
    b.setColour(juce::TextButton::buttonOnColourId, on);
    b.setWantsKeyboardFocus(false);
}

} // namespace widgets
