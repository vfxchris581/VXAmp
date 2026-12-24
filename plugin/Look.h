#pragma once
#include <BinaryData.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace col
{
const juce::Colour bg { 0xff101114 }, panel { 0xff191b1f }, raised { 0xff24272c }, line { 0xff34383f }, text { 0xffece8df }, dim { 0xff9a9da5 }, faint { 0xff62666e }, ember { 0xffff6a3d }, emberDark { 0xff7a2f1b }, ok { 0xff8fd6a0 };
}
namespace fonts
{
inline juce::Font make (const char* d, int n, float h) { return juce::Font (juce::FontOptions (juce::Typeface::createSystemTypefaceFor (d, (size_t) n)).withHeight (h)); }
inline juce::Font body (float h) { static const auto t = juce::Typeface::createSystemTypefaceFor (BinaryData::Barlow500_ttf, BinaryData::Barlow500_ttfSize); return juce::Font (juce::FontOptions (t).withHeight (h)); }
inline juce::Font bold (float h) { static const auto t = juce::Typeface::createSystemTypefaceFor (BinaryData::Barlow600_ttf, BinaryData::Barlow600_ttfSize); return juce::Font (juce::FontOptions (t).withHeight (h)); }
inline juce::Font label (float h) { static const auto t = juce::Typeface::createSystemTypefaceFor (BinaryData::BarlowCondensed600_ttf, BinaryData::BarlowCondensed600_ttfSize); return juce::Font (juce::FontOptions (t).withHeight (h)); }
}
class Look : public juce::LookAndFeel_V4
{
public:
    Look();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return fonts::bold (14.0f); }
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return fonts::body (15.0f); }
    juce::Font getPopupMenuFont() override { return fonts::body (15.0f); }
    void positionComboBoxText (juce::ComboBox& c, juce::Label& l) override { l.setBounds (8, 0, c.getWidth() - 30, c.getHeight()); l.setFont (getComboBoxFont (c)); }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int, int) override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int, int, int, int, bool, int, int, bool, bool) override;
};
