#pragma once
#include "../Core/Sample.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace cw
{
struct Theme
{
    bool dark;
    juce::Colour back, panel, raised, line, text, soft, accent, onAccent, selected, danger;
};
/** The colours in use now. Follows the Windows light/dark setting. */
const Theme& theme();
void setDarkTheme (bool);

juce::Colour badgeColour (const Sample&);
juce::Font uiFont (float size, bool bold = false);
juce::Path icon (const juce::String& name);     // unit-square shapes: play, stop, loop, star, plus, refresh, gear, search
void drawBadge (juce::Graphics&, const Sample&, juce::Rectangle<float>);

class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel() { refresh(); }
    void refresh();     // call after the theme changes

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawTableHeaderBackground (juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTableHeaderColumn (juce::Graphics&, juce::TableHeaderComponent&, const juce::String&, int, int, int, bool, bool, int) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override       { return uiFont (14); }
    juce::Font getPopupMenuFont() override                      { return uiFont (15); }
    void drawLinearSlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
};

/** Round-cornered button showing one icon. */
class IconButton final : public juce::Button
{
public:
    IconButton (const juce::String& iconName, const juce::String& tip) : juce::Button (tip), shape (icon (iconName)) { setTooltip (tip); setWantsKeyboardFocus (false); }
    void setIcon (const juce::String& n)    { shape = icon (n); repaint(); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
private:
    juce::Path shape;
};
}
