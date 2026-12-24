#include "Look.h"
using namespace juce;

Look::Look()
{
    setDefaultSansSerifTypeface (Typeface::createSystemTypefaceFor (BinaryData::Barlow500_ttf, BinaryData::Barlow500_ttfSize));
    setColour (Slider::textBoxTextColourId, col::text); setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack); setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack); setColour (Slider::textBoxHighlightColourId, col::emberDark);
    setColour (Label::textColourId, col::text); setColour (ComboBox::textColourId, col::text); setColour (ComboBox::backgroundColourId, col::raised); setColour (ComboBox::outlineColourId, col::line); setColour (ComboBox::arrowColourId, col::dim);
    setColour (PopupMenu::backgroundColourId, col::raised); setColour (PopupMenu::textColourId, col::text); setColour (PopupMenu::highlightedBackgroundColourId, col::emberDark); setColour (PopupMenu::highlightedTextColourId, col::text);
    setColour (TextButton::buttonColourId, col::raised); setColour (TextButton::buttonOnColourId, col::ember); setColour (TextButton::textColourOffId, col::text); setColour (TextButton::textColourOnId, Colour (0xff17110e));
    setColour (TextEditor::backgroundColourId, col::bg); setColour (TextEditor::textColourId, col::text); setColour (TextEditor::outlineColourId, col::line); setColour (TextEditor::focusedOutlineColourId, col::ember); setColour (TextEditor::highlightColourId, col::emberDark); setColour (CaretComponent::caretColourId, col::ember);
    setColour (ListBox::backgroundColourId, Colours::transparentBlack); setColour (ResizableWindow::backgroundColourId, col::bg); setColour (ToggleButton::textColourId, col::text); setColour (ScrollBar::thumbColourId, col::line);
    setColour (AlertWindow::backgroundColourId, col::panel); setColour (AlertWindow::textColourId, col::text); setColour (AlertWindow::outlineColourId, col::line);
}
void Look::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto r = Rectangle<int> (x, y, w, h).toFloat(); const float d = jmin (r.getWidth(), r.getHeight()) - 6, rad = d / 2; const auto c = r.getCentre(); const float a = a0 + pos * (a1 - a0), ring = jmax (2.5f, d * 0.05f);
    const bool on = s.isEnabled(), centred = s.getMinimum() < 0 && s.getMaximum() > 0 && s.getMinimum() == -s.getMaximum();
    Path track; track.addCentredArc (c.x, c.y, rad, rad, 0, a0, a1, true); g.setColour (col::line); g.strokePath (track, PathStrokeType (ring, PathStrokeType::curved, PathStrokeType::butt));
    const float from = centred ? (a0 + a1) / 2 : a0; Path arc; arc.addCentredArc (c.x, c.y, rad, rad, 0, jmin (from, a), jmax (from, a), true); g.setColour (on ? col::ember : col::faint); g.strokePath (arc, PathStrokeType (ring, PathStrokeType::curved, PathStrokeType::butt));
    const float k = rad - ring - d * 0.045f; const auto body = Rectangle<float> (2 * k, 2 * k).withCentre (c);
    g.setColour (Colours::black.withAlpha (0.45f)); g.fillEllipse (body.translated (0, d * 0.035f).expanded (1));
    g.setGradientFill (ColourGradient (Colour (0xff3a3e45), c.x, body.getY(), Colour (0xff1b1d21), c.x, body.getBottom(), false)); g.fillEllipse (body);
    g.setColour (Colours::white.withAlpha (0.09f)); g.drawEllipse (body.reduced (0.6f), 1.2f);
    const auto cap = body.reduced (k * 0.24f); g.setGradientFill (ColourGradient (Colour (0xff202227), c.x, cap.getY(), Colour (0xff2c2f35), c.x, cap.getBottom(), false)); g.fillEllipse (cap);
    Path p; const float pw = jmax (2.4f, d * 0.042f); p.addRoundedRectangle (-pw / 2, -k + 2, pw, k * 0.5f, pw / 2); g.setColour (on ? col::text : col::faint); g.fillPath (p, AffineTransform::rotation (a).translated (c));
    if (s.hasKeyboardFocus (false)) { g.setColour (col::text.withAlpha (0.5f)); g.drawEllipse (r.withSizeKeepingCentre (d + 4, d + 4), 1); }
}
void Look::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle st, Slider& s)
{
    if (st == Slider::TwoValueHorizontal)
    {
        const auto r = Rectangle<int> (x, y, w, h).toFloat(); const auto at = [&] (double v) { return r.getX() + r.getWidth() * (float) s.valueToProportionOfLength (v); }; const float a = at (s.getMinValue()), b = at (s.getMaxValue()); g.setColour (col::line); g.fillRoundedRectangle (r.withSizeKeepingCentre (r.getWidth(), 4), 2); g.setColour (col::ember); g.fillRect (a, r.getCentreY() - 2, b - a, 4.0f);
        for (float c : { a, b }) { g.setColour (col::text); g.fillEllipse (Rectangle<float> (13, 13).withCentre ({ c, r.getCentreY() })); } return;
    }
    if (st == Slider::LinearVertical)
    {
        const auto r = Rectangle<int> (x, y, w, h).toFloat(); const float cx = r.getCentreX(), zero = r.getY() + r.getHeight() * (float) (1 - s.valueToProportionOfLength (0));
        g.setColour (col::bg); g.fillRoundedRectangle (r.withSizeKeepingCentre (6, r.getHeight()), 3); g.setColour (col::line); g.fillRect (cx - 13, zero - 0.5f, 26.0f, 1.0f);
        g.setColour (col::ember); g.fillRect (Rectangle<float> (cx - 2, jmin (pos, zero), 4, std::abs (pos - zero)));
        const auto cap = Rectangle<float> (26, 13).withCentre ({ cx, pos }); g.setGradientFill (ColourGradient (Colour (0xff4a4e56), 0, cap.getY(), Colour (0xff25282d), 0, cap.getBottom(), false)); g.fillRoundedRectangle (cap, 3); g.setColour (s.isMouseOverOrDragging() ? col::dim : col::faint); g.drawRoundedRectangle (cap.reduced (0.5f), 3, 1); g.setColour (col::text); g.fillRect (cap.withSizeKeepingCentre (18, 1.6f)); return;
    }
    const auto r = Rectangle<int> (x, y, w, h).toFloat(); const auto t = r.withSizeKeepingCentre (r.getWidth(), 4); g.setColour (col::line); g.fillRoundedRectangle (t, 2); g.setColour (col::ember); g.fillRoundedRectangle (t.withRight (pos), 2); g.setColour (col::text); g.fillEllipse (Rectangle<float> (14, 14).withCentre ({ pos, r.getCentreY() }));
}
void Look::drawButtonBackground (Graphics& g, Button& b, const Colour& c, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f); g.setColour (down ? c.darker (0.2f) : over ? c.brighter (0.12f) : c); g.fillRoundedRectangle (r, 4); if (! b.getToggleState()) { g.setColour (over || b.hasKeyboardFocus (false) ? col::faint : col::line); g.drawRoundedRectangle (r, 4, 1); }
}
void Look::drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat(); const auto sw = r.removeFromLeft (38).withSizeKeepingCentre (36, 20); const bool on = b.getToggleState();
    g.setColour (on ? col::ember : col::raised.brighter (over ? 0.15f : 0.0f)); g.fillRoundedRectangle (sw, 10); g.setColour (on ? col::ember : col::line); g.drawRoundedRectangle (sw, 10, 1);
    g.setColour (on ? Colour (0xff17110e) : col::dim); g.fillEllipse (Rectangle<float> (14, 14).withCentre ({ on ? sw.getRight() - 10 : sw.getX() + 10, sw.getCentreY() }));
    g.setColour (col::text); g.setFont (fonts::body (15)); g.drawText (b.getButtonText(), r.withTrimmedLeft (8), Justification::centredLeft);
}
void Look::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& c)
{
    const auto r = Rectangle<int> (w, h).toFloat().reduced (0.5f); g.setColour (col::raised); g.fillRoundedRectangle (r, 4); g.setColour (c.isMouseOver (true) ? col::faint : col::line); g.drawRoundedRectangle (r, 4, 1);
    Path p; const float x = (float) w - 16, y = (float) h / 2; p.startNewSubPath (x - 4, y - 2); p.lineTo (x, y + 2.5f); p.lineTo (x + 4, y - 2); g.setColour (col::dim); g.strokePath (p, PathStrokeType (1.6f));
}
static TextLayout tipLayout (const String& t) { AttributedString s; s.setJustification (Justification::centredLeft); s.append (t, fonts::body (14.5f), col::text); TextLayout l; l.createLayout (s, 280); return l; }
Rectangle<int> Look::getTooltipBounds (const String& t, Point<int> p, Rectangle<int> area)
{ const auto l = tipLayout (t); const int w = (int) std::ceil (l.getWidth()) + 24, h = (int) std::ceil (l.getHeight()) + 16; return Rectangle<int> (p.x > area.getCentreX() ? p.x - w - 10 : p.x + 16, p.y > area.getCentreY() ? p.y - h - 8 : p.y + 18, w, h).constrainedWithin (area); }
void Look::drawTooltip (Graphics& g, const String& t, int w, int h) { g.fillAll (col::raised); g.setColour (col::faint); g.drawRect (0, 0, w, h); tipLayout (t).draw (g, Rectangle<int> (w, h).toFloat().reduced (12, 6)); }
void Look::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vert, int start, int size, bool over, bool)
{ g.setColour (over ? col::faint : col::line); g.fillRoundedRectangle ((vert ? Rectangle<int> (x + 2, start, w - 4, size) : Rectangle<int> (start, y + 2, size, h - 4)).toFloat(), 3); }
