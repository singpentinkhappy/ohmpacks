#pragma once
// OHMPACKS look: dark studio panels with a brass accent (same palette as the
// web prototype).

#include <juce_gui_basics/juce_gui_basics.h>

namespace theme {

inline const juce::Colour bg{0xff131418}, panel{0xff1b1d23}, panel2{0xff22252d}, line{0xff2e323c},
    ink{0xffece7dc}, mute{0xff9b9ca6}, brass{0xffd9a944}, red{0xffef4b4f}, green{0xff3fd68c};

inline juce::Colour fromHex(const std::string& hex, juce::Colour fallback = brass)
{
    if (hex.size() != 7 || hex[0] != '#') return fallback;
    return juce::Colour::fromString("ff" + juce::String(hex.substr(1)));
}

inline juce::String utf8(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
inline const juce::String dot = juce::String::fromUTF8("  \xc2\xb7  "); // "  ·  " separator

class LookAndFeel final : public juce::LookAndFeel_V4 {
public:
    LookAndFeel()
    {
        auto scheme = juce::LookAndFeel_V4::getDarkColourScheme();
        scheme.setUIColour(ColourScheme::windowBackground, bg);
        scheme.setUIColour(ColourScheme::widgetBackground, panel2);
        scheme.setUIColour(ColourScheme::menuBackground, panel);
        scheme.setUIColour(ColourScheme::outline, line);
        scheme.setUIColour(ColourScheme::defaultText, ink);
        scheme.setUIColour(ColourScheme::defaultFill, brass);
        scheme.setUIColour(ColourScheme::highlightedText, bg);
        scheme.setUIColour(ColourScheme::highlightedFill, brass);
        scheme.setUIColour(ColourScheme::menuText, ink);
        setColourScheme(scheme);
        setColour(juce::TextButton::buttonColourId, panel2);
        setColour(juce::TextButton::buttonOnColourId, brass);
        setColour(juce::TextButton::textColourOnId, bg);
        setColour(juce::ComboBox::backgroundColourId, panel2);
        setColour(juce::Slider::thumbColourId, brass);
        setColour(juce::Slider::trackColourId, brass.withAlpha(0.6f));
        setColour(juce::Slider::rotarySliderFillColourId, brass);
        setColour(juce::TabbedButtonBar::tabOutlineColourId, line);
        setColour(juce::TabbedButtonBar::frontOutlineColourId, brass);
        setColour(juce::TabbedComponent::backgroundColourId, bg);
    }
};

} // namespace theme
