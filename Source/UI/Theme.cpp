#include "Theme.h"

namespace cw
{
using juce::Colour; using juce::Graphics; using juce::String;

static const Theme darkTheme  { true,  Colour (0xff12151b), Colour (0xff1a1f28), Colour (0xff252c38), Colour (0xff343d4c), Colour (0xfff1f3f6),
                                Colour (0xffb9c2cf), Colour (0xfff0a43c), Colour (0xff1a1206), Colour (0xff3a3122), Colour (0xfff87171) };
static const Theme lightTheme { false, Colour (0xfff3f4f6), Colour (0xffffffff), Colour (0xffe9ebef), Colour (0xffcdd2da), Colour (0xff111827),
                                Colour (0xff374151), Colour (0xff9a5200), Colour (0xffffffff), Colour (0xfffbe9d0), Colour (0xffb91c1c) };
static const Theme* current = &darkTheme;
const Theme& theme()            { return *current; }
void setDarkTheme (bool d)      { current = d ? &darkTheme : &lightTheme; }

Colour badgeColour (const Sample& s)
{
    const auto b = s.badge();
    const bool d = theme().dark;
    if (b == "MIDI") return Colour (d ? 0xffc4a1ff : 0xff6d28d9);
    if (b == "WAV")  return Colour (d ? 0xff7cc4ff : 0xff1d4ed8);
    if (b == "MP3")  return Colour (d ? 0xffff9d8a : 0xffb4310f);
    if (b == "AIFF") return Colour (d ? 0xff6fe0cf : 0xff0f766e);
    if (b == "FLAC") return Colour (d ? 0xffa4e06f : 0xff3f6212);
    if (b == "OGG")  return Colour (d ? 0xffffd166 : 0xff854d0e);
    return theme().soft;
}

juce::Font uiFont (float size, bool bold) { return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)); }

juce::Path icon (const String& n)
{
    juce::Path p;
    if (n == "play")        p.addTriangle (0.2f, 0.1f, 0.2f, 0.9f, 0.9f, 0.5f);
    else if (n == "stop")   p.addRoundedRectangle (0.18f, 0.18f, 0.64f, 0.64f, 0.08f);
    else if (n == "star")   p.addStar ({ 0.5f, 0.53f }, 5, 0.22f, 0.5f);
    else if (n == "plus")   { p.addRectangle (0.43f, 0.12f, 0.14f, 0.76f); p.addRectangle (0.12f, 0.43f, 0.31f, 0.14f); p.addRectangle (0.57f, 0.43f, 0.31f, 0.14f); }
    else if (n == "search")
    {
        juce::Path s; s.addEllipse (0.1f, 0.1f, 0.55f, 0.55f); s.startNewSubPath (0.58f, 0.58f); s.lineTo (0.9f, 0.9f);
        juce::PathStrokeType (0.11f).createStrokedPath (p, s);
    }
    else if (n == "refresh")
    {
        juce::Path a; a.addCentredArc (0.5f, 0.52f, 0.35f, 0.35f, 0, 1.0f, 6.0f, true);
        juce::PathStrokeType (0.11f).createStrokedPath (p, a);
        const auto e = a.getCurrentPosition(); p.addTriangle (e.x - 0.08f, e.y - 0.24f, e.x - 0.12f, e.y + 0.2f, e.x + 0.24f, e.y + 0.04f);
    }
    else if (n == "loop")
    {
        constexpr float pi = juce::MathConstants<float>::pi;
        juce::Path a;
        for (int side : { 0, 1 })
        {
            const float o = side == 0 ? 0.0f : pi, d = side == 0 ? 1.0f : -1.0f;
            a.clear();
            a.addCentredArc (0.5f, 0.5f, 0.42f, 0.26f, 0, o + 0.35f, o + pi - 0.35f, true);
            juce::Path s; juce::PathStrokeType (0.11f).createStrokedPath (s, a); p.addPath (s);
            const auto e = a.getCurrentPosition();
            p.addTriangle (e.x + 0.16f * d, e.y - 0.1f * d, e.x - 0.14f * d, e.y - 0.12f * d, e.x - 0.02f * d, e.y + 0.18f * d);
        }
    }
    else if (n == "gear")
    {
        for (int i = 0; i < 8; ++i)
        {
            juce::Path t; t.addRectangle (0.43f, 0.03f, 0.14f, 0.2f);
            p.addPath (t, juce::AffineTransform::rotation ((float) i * juce::MathConstants<float>::pi / 4, 0.5f, 0.5f));
        }
        juce::Path r, s; r.addEllipse (0.25f, 0.25f, 0.5f, 0.5f); juce::PathStrokeType (0.16f).createStrokedPath (s, r); p.addPath (s);
    }
    return p;
}

static void fillIcon (Graphics& g, const juce::Path& p, juce::Rectangle<float> r)
{
    g.fillPath (p, juce::AffineTransform::scale (r.getWidth(), r.getHeight()).translated (r.getX(), r.getY()));
}

void drawBadge (Graphics& g, const Sample& s, juce::Rectangle<float> r)
{
    const auto c = badgeColour (s);
    g.setColour (c.withAlpha (theme().dark ? 0.16f : 0.1f)); g.fillRoundedRectangle (r, 4);
    g.setColour (c); g.setFont (uiFont (11.5f, true)); g.drawText (s.badge(), r, juce::Justification::centred, false);
}

void LookAndFeel::refresh()
{
    const auto& t = theme();
    setColourScheme ({ t.back, t.panel, t.panel, t.line, t.text, t.accent, t.onAccent, t.accent, t.text });
    setColour (juce::TextEditor::backgroundColourId, t.panel);
    setColour (juce::TextEditor::outlineColourId, t.line);
    setColour (juce::TextEditor::focusedOutlineColourId, t.accent);
    setColour (juce::TextEditor::highlightColourId, t.accent.withAlpha (0.35f));
    setColour (juce::TextEditor::highlightedTextColourId, t.text);
    setColour (juce::CaretComponent::caretColourId, t.accent);
    setColour (juce::ComboBox::backgroundColourId, t.panel);
    setColour (juce::ComboBox::outlineColourId, t.line);
    setColour (juce::ComboBox::arrowColourId, t.soft);
    setColour (juce::ListBox::backgroundColourId, t.back);
    setColour (juce::TreeView::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TreeView::linesColourId, t.line);
    setColour (juce::ScrollBar::thumbColourId, t.soft.withAlpha (0.45f));
    setColour (juce::PopupMenu::backgroundColourId, t.panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, t.accent);
    setColour (juce::PopupMenu::highlightedTextColourId, t.onAccent);
    setColour (juce::TooltipWindow::backgroundColourId, t.raised);
    setColour (juce::TooltipWindow::textColourId, t.text);
    setColour (juce::TooltipWindow::outlineColourId, t.line);
    setColour (juce::ResizableWindow::backgroundColourId, t.back);
    setColour (juce::AlertWindow::backgroundColourId, t.panel);
    setColour (juce::AlertWindow::textColourId, t.text);
    setColour (juce::AlertWindow::outlineColourId, t.line);
    setColour (juce::Label::textColourId, t.text);
}

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
   #if JUCE_WINDOWS
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName())
    {
        auto g = f; g.setTypefaceName ("Segoe UI");
        return LookAndFeel_V4::getTypefaceForFont (g);
    }
   #endif
    return LookAndFeel_V4::getTypefaceForFont (f);
}

void LookAndFeel::drawButtonBackground (Graphics& g, juce::Button& b, const Colour&, bool over, bool down)
{
    const auto& t = theme();
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool primary = b.getProperties()["primary"], on = b.getToggleState();
    auto fill = primary || on ? t.accent : t.panel;
    if (down) fill = fill.contrasting (0.12f); else if (over) fill = fill.contrasting (0.06f);
    g.setColour (fill.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f)); g.fillRoundedRectangle (r, 5);
    if (! primary && ! on) { g.setColour (t.line); g.drawRoundedRectangle (r, 5, 1); }
}
void LookAndFeel::drawButtonText (Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool filled = b.getProperties()["primary"] || b.getToggleState();
    g.setColour ((filled ? theme().onAccent : theme().text).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.setFont (uiFont (14, filled));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 2), juce::Justification::centred, 1);
}
void IconButton::paintButton (Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, {}, over, down);
    g.setColour (getToggleState() || getProperties()["primary"] ? theme().onAccent : theme().text);
    if (! isEnabled()) g.setOpacity (0.45f);
    const auto s = (float) std::min (getWidth(), getHeight()) * 0.46f;
    fillIcon (g, shape, getLocalBounds().toFloat().withSizeKeepingCentre (s, s));
}
void LookAndFeel::drawTableHeaderBackground (Graphics& g, juce::TableHeaderComponent& h)
{
    g.fillAll (theme().panel);
    g.setColour (theme().line); g.fillRect (h.getLocalBounds().removeFromBottom (1));
}
void LookAndFeel::drawTableHeaderColumn (Graphics& g, juce::TableHeaderComponent&, const String& name, int, int w, int h, bool over, bool, int flags)
{
    const auto& t = theme();
    const bool sorted = (flags & (juce::TableHeaderComponent::sortedForwards | juce::TableHeaderComponent::sortedBackwards)) != 0;
    if (over) { g.setColour (t.raised); g.fillRect (0, 0, w, h - 1); }
    g.setColour (sorted ? t.accent : t.text);
    g.setFont (uiFont (13, true));
    juce::Rectangle<int> r (8, 0, w - 12, h);
    if (sorted)
    {
        const auto a = r.removeFromRight (12).toFloat().withSizeKeepingCentre (8, 5);
        juce::Path p;
        if (flags & juce::TableHeaderComponent::sortedForwards) p.addTriangle (a.getX(), a.getBottom(), a.getRight(), a.getBottom(), a.getCentreX(), a.getY());
        else                                                    p.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
        g.fillPath (p);
    }
    g.drawText (name, r, juce::Justification::centredLeft, true);
}
void LookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider&)
{
    const auto& t = theme();
    const juce::Rectangle<float> track ((float) x, (float) y + (float) h / 2 - 2, (float) w, 4);
    g.setColour (t.line); g.fillRoundedRectangle (track, 2);
    g.setColour (t.accent); g.fillRoundedRectangle (track.withRight (pos), 2);
    g.fillEllipse (juce::Rectangle<float> (12, 12).withCentre ({ pos, track.getCentreY() }));
}
}
