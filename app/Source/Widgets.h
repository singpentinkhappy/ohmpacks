#pragma once
// Small shared UI pieces.

#include <juce_gui_basics/juce_gui_basics.h>

#include "Theme.h"
#include "ohm/Instruments.h"

#include <string>

namespace widgets {

// Fills a combo with the instrument library, grouped by category.
// Item ids are library index + 1.
inline void fillInstrumentCombo(juce::ComboBox& box)
{
    box.clear(juce::dontSendNotification);
    const auto& lib = ohm::instrumentLibrary();
    for (const auto& cat : ohm::instrumentCategories()) {
        box.addSectionHeading(theme::utf8(cat));
        for (size_t i = 0; i < lib.size(); ++i)
            if (lib[i].category == cat) box.addItem(theme::utf8(lib[i].name), static_cast<int>(i) + 1);
    }
}

inline int instrumentItemId(const std::string& id)
{
    const auto& lib = ohm::instrumentLibrary();
    for (size_t i = 0; i < lib.size(); ++i)
        if (lib[i].id == id) return static_cast<int>(i) + 1;
    return 1;
}

inline std::string instrumentFromItemId(int itemId)
{
    const auto& lib = ohm::instrumentLibrary();
    const size_t i = static_cast<size_t>(juce::jlimit(1, static_cast<int>(lib.size()), itemId) - 1);
    return lib[i].id;
}

// Pop-up menu of instruments by category; calls back with the chosen id.
inline void showInstrumentMenu(juce::Component* target, std::function<void(std::string)> chosen)
{
    juce::PopupMenu menu;
    const auto& lib = ohm::instrumentLibrary();
    for (const auto& cat : ohm::instrumentCategories()) {
        juce::PopupMenu sub;
        for (size_t i = 0; i < lib.size(); ++i)
            if (lib[i].category == cat) sub.addItem(static_cast<int>(i) + 1, theme::utf8(lib[i].name + "   " + lib[i].description));
        menu.addSubMenu(theme::utf8(cat), sub);
    }
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(target), [chosen](int r) {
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
