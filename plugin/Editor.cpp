#include "Editor.h"
#if JucePlugin_Build_Standalone
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif
using namespace juce;
using APVTS = AudioProcessorValueTreeState;
static int moduleOf (const String& n) { for (int i = 0; i < vx::kNumModules; ++i) if (n == vx::kModuleNames[i]) return i; return -1; }
static constexpr int kFixedStart = 3; // Input, DI Match, Auto Input
static int switchOf (const String& m) { for (int p = 0; p < vx::kNumParams; ++p) if (m == vx::kParams[p].module && m == vx::kParams[p].name && vx::kParams[p].kind == vx::Kind::Toggle) return p; return -1; }
static float hzToX (double f, Rectangle<float> r) { return r.getX() + r.getWidth() * (float) (std::log (f / 40) / std::log (12000.0 / 40)); }

/** Right-click menu shared by every control: assign it to a pedal or footswitch. */
static void midiMenu (VXProcessor& p, int target, Component* c, const std::function<void (PopupMenu&)>& more = {})
{
    PopupMenu m; m.addSectionHeader (MidiControl::targetName (target)); const auto* b = p.midi.find (target);
    if (p.midi.learning() == target) m.addItem ("Waiting for your controller... (cancel)", [&p] { p.midi.cancelLearn(); }); else m.addItem (b ? "Assign to another pedal or switch" : "Assign to a pedal or switch", [&p, target] { p.midi.learn (target); });
    if (b) m.addItem ("Remove " + MidiControl::messageName (*b), [&p, target] { p.midi.remove (target); }); if (more) { m.addSeparator(); more (m); } m.showMenuAsync (PopupMenu::Options().withTargetComponent (c));
}
struct MidiClick : MouseListener { VXProcessor& p; int target; Component& c; MidiClick (VXProcessor& q, int t, Component& k) : p (q), target (t), c (k) { c.addMouseListener (this, true); } ~MidiClick() override { c.removeMouseListener (this); } void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) midiMenu (p, target, &c); } };
//==============================================================================
struct Knob : Component
{
    Slider s { Slider::RotaryHorizontalVerticalDrag, Slider::TextBoxBelow }; Label l; String unit; std::unique_ptr<APVTS::SliderAttachment> att; int param; MidiClick click;
    Knob (VXProcessor& p, int id, float labelSize = 16, bool fader = false) : param (id), click (p, id, *this)
    {
        if (fader) s.setSliderStyle (Slider::LinearVertical);
        const auto& i = vx::kParams[id]; l.setText (i.name, dontSendNotification); l.setFont (fonts::label (labelSize)); l.setJustificationType (Justification::centred); l.setColour (Label::textColourId, col::dim); l.setInterceptsMouseClicks (false, false);
        s.setRotaryParameters (MathConstants<float>::pi * 1.25f, MathConstants<float>::pi * 2.75f, true); s.setTooltip (i.tip); s.setTitle (String (i.module) + " " + i.name); s.setMouseDragSensitivity (220); s.setTextBoxStyle (Slider::TextBoxBelow, false, 86, 22); s.setWantsKeyboardFocus (true);
        att = std::make_unique<APVTS::SliderAttachment> (p.apvts, i.id, s); s.setTextValueSuffix (*i.unit && ! fader ? " " + String (i.unit) : String()); s.setDoubleClickReturnValue (true, i.def); addAndMakeVisible (s); addAndMakeVisible (l);
    }
    void resized() override { auto r = getLocalBounds(); l.setBounds (r.removeFromTop (22)); s.setTextBoxStyle (Slider::TextBoxBelow, false, jmin (90, getWidth()), 22); s.setBounds (r); }
};
struct Choice : Component
{
    ComboBox c; Label l; std::unique_ptr<APVTS::ComboBoxAttachment> att; int param; MidiClick click;
    Choice (VXProcessor& p, int id) : param (id), click (p, id, *this)
    { const auto& i = vx::kParams[id]; l.setText (i.name, dontSendNotification); l.setFont (fonts::label (16)); l.setColour (Label::textColourId, col::dim); c.addItemList (StringArray::fromTokens (i.choices, "|", ""), 1); c.setTooltip (i.tip); c.setTitle (String (i.module) + " " + i.name); att = std::make_unique<APVTS::ComboBoxAttachment> (p.apvts, i.id, c); addAndMakeVisible (c); addAndMakeVisible (l); }
    void resized() override { auto r = getLocalBounds(); l.setBounds (r.removeFromTop (22)); c.setBounds (r.removeFromTop (30)); }
};
struct Switch : Component
{
    ToggleButton t; std::unique_ptr<APVTS::ButtonAttachment> att; int param; MidiClick click;
    Switch (VXProcessor& p, int id) : param (id), click (p, id, *this) { const auto& i = vx::kParams[id]; t.setButtonText (i.name); t.setTooltip (i.tip); att = std::make_unique<APVTS::ButtonAttachment> (p.apvts, i.id, t); addAndMakeVisible (t); }
    void resized() override { t.setBounds (getLocalBounds()); }
};

//==============================================================================
struct RigView::Meter : Component, SettableTooltipClient
{
    std::atomic<float>* a; std::atomic<float>* b; String name; float va = -90, vb = -90, hold = -90; int holdN = 0; bool clip = false;
    Meter (String n, std::atomic<float>* x, std::atomic<float>* y) : a (x), b (y), name (std::move (n)) {}
    void tick (bool clipped)
    { const auto t = [] (std::atomic<float>* s, float& v) { const float d = Decibels::gainToDecibels (s->exchange (0.0f), -90.0f); v = d > v ? d : jmax (-90.0f, v - 1.4f); }; t (a, va); if (b) t (b, vb); const float m = jmax (va, b ? vb : -90.0f); if (m > hold || --holdN < 0) { hold = m; holdN = 40; } clip |= clipped; repaint(); }
    void mouseDown (const MouseEvent&) override { clip = false; }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); g.setFont (fonts::label (15)); g.setColour (col::dim); g.drawText (name, r.removeFromTop (20), Justification::centred); g.setFont (fonts::body (13)); g.setColour (clip ? col::ember : col::dim); g.drawText (clip ? "CLIP" : hold < -80 ? String ("-inf") : String (hold, 1), r.removeFromBottom (20), Justification::centred);
        r = r.reduced (0, 2); const auto y = [r] (float db) { return r.getBottom() - r.getHeight() * jlimit (0.0f, 1.0f, (db + 60) / 60); }; const float w = b ? 9.0f : 14.0f; auto bars = r.withSizeKeepingCentre (b ? 2 * w + 3 : w, r.getHeight());
        for (int i = 0; i < (b ? 2 : 1); ++i)
        { const auto c = bars.removeFromLeft (w); bars.removeFromLeft (3); g.setColour (col::bg); g.fillRoundedRectangle (c, 2); const float v = i ? vb : va; g.setGradientFill (ColourGradient (col::ember, 0, y (-3), Colour (0xffd9cfbd), 0, y (-16), false)); g.fillRoundedRectangle (c.withTop (y (v)), 2); }
        g.setColour (col::faint); g.setFont (fonts::body (11)); for (int db : { -6, -12, -24, -48 }) { g.fillRect (r.getCentreX() + 13, y ((float) db), 4.0f, 1.0f); }
    }
};
//==============================================================================
struct RigView::Tile : Component, SettableTooltipClient
{
    RigView& v; String name; int sw; float glow = 0; bool lit = false;
    Tile (RigView& r, String n) : v (r), name (std::move (n)), sw (switchOf (name)) { setTooltip (sw >= 0 ? String (vx::kParams[sw].tip) + " Click the light to switch it on or off. Right-click to assign a footswitch." + (moduleOf (name) >= 0 ? " Drag it left or right to move it in the chain." : "") : "Click to show its controls."); setTitle (name); setMouseCursor (MouseCursor::PointingHandCursor); }
    bool on() const { return sw < 0 || *v.proc.apvts.getRawParameterValue (vx::kParams[sw].id) > 0.5f; }
    bool cleansed() const { return (name == "Low Dirt" || name == "Thicken") && *v.proc.apvts.getRawParameterValue ("cleanse") > 0.5f; }
    Rectangle<float> led() const { return Rectangle<float> (12, 12).withCentre ({ (float) getWidth() / 2, 19.0f }); }
    bool dragged = false; int grab = 0;
    void mouseDown (const MouseEvent& e) override
    {
        dragged = false; grab = e.x; if (! e.mods.isPopupMenu() || sw < 0) return;
        midiMenu (v.proc, sw, this, [this] (PopupMenu& m)
        {
            const int i = v.tiles.indexOf (this) - kFixedStart; if (moduleOf (name) < 0) return; const auto go = [r = Component::SafePointer<RigView> (&v), n = name] (int to) { return [r, n, to] { if (r) r->moveModule (n, to); }; };
            m.addItem ("Move left", i > 0, false, go (i - 1)); m.addItem ("Move right", i < vx::kNumModules - 1, false, go (i + 1)); m.addItem ("Restore the standard order", v.proc.engine.getOrder() != vx::defaultOrder(), false, [r = Component::SafePointer<RigView> (&v)] { if (r) r->resetOrder(); });
        });
    }
    void mouseDrag (const MouseEvent& e) override
    {
        if (moduleOf (name) < 0 || e.mods.isPopupMenu() || (! dragged && std::abs (e.getDistanceFromDragStartX()) < 8)) return;
        if (! dragged) { dragged = true; toFront (false); setMouseCursor (MouseCursor::DraggingHandCursor); repaint(); } v.dragTile (*this, e.getEventRelativeTo (&v).x - grab);
    }
    void mouseUp (const MouseEvent& e) override
    {
        if (dragged) { dragged = false; setMouseCursor (MouseCursor::PointingHandCursor); v.dropTile(); repaint(); return; }
        if (e.mods.isPopupMenu() || ! getLocalBounds().contains (e.getPosition())) return;
        if (sw >= 0 && (e.y < 36 || name == "Amplifier")) { auto* p = v.proc.apvts.getParameter (vx::kParams[sw].id); p->beginChangeGesture(); p->setValueNotifyingHost (on() ? 0.0f : 1.0f); p->endChangeGesture(); if (name != "Amplifier") v.select (name); } else v.select (name);
    }
    void paint (Graphics& g) override
    {
        const bool sel = v.selected() == name, act = on() && ! cleansed(); auto r = getLocalBounds().toFloat().reduced (2); g.setColour (sel ? col::raised.brighter (0.06f) : col::panel); g.fillRoundedRectangle (r, 5); g.setColour (sel || dragged ? col::ember : isMouseOver() ? col::faint : col::line); g.drawRoundedRectangle (r, 5, sel ? 1.6f : 1.0f);
        if (sw >= 0) { const auto l = led(); if (act) { g.setColour (col::ember.withAlpha (0.25f)); g.fillEllipse (l.expanded (4)); } g.setColour (act ? col::ember : col::bg); g.fillEllipse (l); g.setColour (act ? col::ember.brighter (0.4f) : col::faint); g.drawEllipse (l.reduced (0.5f), 1); }
        else { g.setColour (col::faint); g.fillRect (r.getCentreX() - 6, 18.0f, 12.0f, 2.0f); }
        g.setColour (act ? col::text : Colour (0xff80848c)); g.setFont (fonts::label (15)); const int gap = name.length() > 7 ? name.indexOfAnyOf (" -") : -1; auto tr = getLocalBounds().withTrimmedTop (34).withTrimmedBottom (8).reduced (2, 0);
        if (gap > 0) { auto up = tr.removeFromTop (tr.getHeight() / 2); g.drawFittedText (name.substring (0, name[gap] == '-' ? gap + 1 : gap), up.withTrimmedTop (3), Justification::centred, 1, 0.8f); g.drawFittedText (name.substring (gap + 1), tr.withTrimmedBottom (3), Justification::centred, 1, 0.8f); } else g.drawFittedText (name, tr, Justification::centred, 1, 0.8f);
        if (cleansed()) { g.setColour (col::faint); g.drawLine (r.getX() + 14, 57, r.getRight() - 14, 57, 1.5f); }
    }
    void mouseEnter (const MouseEvent&) override { repaint(); } void mouseExit (const MouseEvent&) override { repaint(); }
};
//==============================================================================
/** Amp model menu: names with a short description. */
struct ModelBox : ComboBox
{
    std::unique_ptr<APVTS::ComboBoxAttachment> att; MidiClick click;
    ModelBox (VXProcessor& p, int id) : click (p, id, *this) { const auto n = StringArray::fromTokens (vx::kParams[id].choices, "|", ""); addItemList (n, 1); setTooltip (vx::kParams[id].tip); setTitle (String (vx::kParams[id].module) + " Model"); att = std::make_unique<APVTS::ComboBoxAttachment> (p.apvts, vx::kParams[id].id, *this); }
};
/** Amplifier front: glow behind the grille follows the output level. */
struct RigView::AmpFace : Component
{
    VXProcessor& p; OwnedArray<Knob> k; float heat = 0; ModelBox model { p, vx::amp_model };
    explicit AmpFace (VXProcessor& pr) : p (pr) { for (int i : { (int) vx::amp_drive, (int) vx::amp_low, (int) vx::amp_mid, (int) vx::amp_high, (int) vx::amp_pres, (int) vx::amp_out }) addAndMakeVisible (k.add (new Knob (p, i, 19))); addAndMakeVisible (model); model.setJustificationType (Justification::centred); }
    void resized() override { model.setBounds (Rectangle<int> (234, 32).withCentre ({ getWidth() / 2, 12 + 21 })); auto r = getLocalBounds().withTrimmedTop (92).withTrimmedBottom (12).reduced (22, 0); const int w = r.getWidth() / 6; for (auto* q : k) q->setBounds (r.removeFromLeft (w).reduced (12, 0)); }
    void paint (Graphics& g) override
    {
        const bool on = *p.apvts.getRawParameterValue ("amp_on") > 0.5f; auto r = getLocalBounds().toFloat(); g.setGradientFill (ColourGradient (Colour (0xff26292e), 0, 0, Colour (0xff17191c), 0, r.getBottom(), false)); g.fillRoundedRectangle (r, 8);
        auto win = r.reduced (12).withHeight (70); g.saveState(); Path clip; clip.addRoundedRectangle (win, 5); g.reduceClipRegion (clip); g.fillAll (Colour (0xff0b0b0d));
        if (on) for (int i = 0; i < 5; ++i)
        {
            const Point<float> c { win.getX() + win.getWidth() * (0.14f + 0.18f * (float) i), win.getCentreY() + 8 }; const float e = 0.30f + 0.7f * heat; ColourGradient gr (Colour (0xffffb27a).withAlpha (e), c, col::ember.withAlpha (0.0f), c.translated (92, 0), true); gr.addColour (0.25, col::ember.withAlpha (0.75f * e)); g.setGradientFill (gr); g.fillRect (win);
        }
        g.setColour (Colour (0xff141518)); for (float x = win.getX(); x < win.getRight(); x += 9) g.fillRect (x, win.getY(), 4.5f, win.getHeight());
        g.restoreState(); g.setColour (Colours::black.withAlpha (0.7f)); g.drawRoundedRectangle (win, 5, 1.5f);
        const auto plate = Rectangle<float> (270, 58).withCentre (win.getCentre()); g.setColour (Colour (0xff17191c)); g.fillRoundedRectangle (plate, 4); g.setColour (col::line); g.drawRoundedRectangle (plate, 4, 1); g.setColour (on ? col::dim : col::faint); g.setFont (fonts::body (13.5f)); g.drawText (vx::AmpBank::about (model.getSelectedItemIndex()), plate.withTrimmedTop (38).withTrimmedBottom (3), Justification::centred);
        g.setColour (col::line); g.drawRoundedRectangle (r.reduced (0.5f), 8, 1);
    }
};
//==============================================================================
/** Response curve of an impulse, or the DI Match correction. */
struct Plot : Component
{
    std::vector<Point<float>> pts; String empty; float range = 18; // x: Hz, y: dB
    void setIR (const vx::Impulse& ir)
    {
        pts.clear(); if (ir.l.empty()) return; for (double f = 40; f < 12000 && f < ir.fs * 0.48; f *= 1.022) { double e = 0; for (auto* c : { &ir.l, &ir.r }) if (! c->empty()) { std::complex<double> s = 0, z = std::polar (1.0, -2 * vx::kPi * f / ir.fs), q = 1; for (auto v : *c) { s += (double) v * q; q *= z; } e += std::norm (s) / (ir.stereo() ? 2 : 1); } pts.push_back ({ (float) f, (float) (10 * std::log10 (e + 1e-9)) }); }
        repaint();
    }
    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat(); g.setColour (col::bg); g.fillRoundedRectangle (r, 5); auto in = r.reduced (8).withTrimmedBottom (14); g.setFont (fonts::body (12));
        for (auto [f, t] : { std::pair { 100, "100" }, std::pair { 1000, "1k" }, std::pair { 5000, "5k" } }) { const float x = hzToX (f, in); g.setColour (col::raised); g.drawVerticalLine ((int) x, in.getY(), in.getBottom()); g.setColour (col::faint); g.drawText (t, Rectangle<float> (40, 14).withCentre ({ x, in.getBottom() + 8 }), Justification::centred); }
        g.setColour (col::raised); g.drawHorizontalLine ((int) in.getCentreY(), in.getX(), in.getRight());
        if (pts.empty()) { g.setColour (col::dim); g.setFont (fonts::body (14)); g.drawFittedText (empty, in.toNearestInt().reduced (10), Justification::centred, 3); return; }
        Path p; bool first = true; for (auto& q : pts) { const Point<float> c { hzToX (q.x, in), jlimit (in.getY(), in.getBottom(), in.getCentreY() - q.y / range * in.getHeight() / 2) }; first ? p.startNewSubPath (c) : p.lineTo (c); first = false; } g.setColour (col::ember); g.strokePath (p, PathStrokeType (2.0f, PathStrokeType::curved));
    }
};
//==============================================================================
/** Gravewake's controls. Compact: the Reverb panel. Full: a page with everything the chosen reverb offers. */
struct GravewakeView : Component
{
    VXProcessor& p; const bool full; int type = -1; OwnedArray<TextButton> keys; std::unique_ptr<ParameterAttachment> keyAtt; OwnedArray<Knob> main; TextButton prev { "<" }, next { ">" }, bank, all { "All controls" }; Switch freeze, infinite; std::function<void()> openAll;
    struct Group { String title; std::vector<Component*> items; Rectangle<int> area; }; std::vector<Group> groups; OwnedArray<Component> extra; String shownName { "-" }; int top = 0;
    GravewakeView (VXProcessor& pr, bool everything) : p (pr), full (everything), freeze (pr, vx::gw_freeze), infinite (pr, vx::gw_infinite)
    {
        for (int i = 0; i < gw::kNumEngines; ++i) { auto* b = keys.add (new TextButton (gw::engineInfo (i).name)); b->setTooltip (gw::engineInfo (i).blurb); b->onClick = [this, i] { if (i != type) p.gravewakeName.clear(); keyAtt->setValueAsCompleteGesture ((float) i); }; b->addMouseListener (&keyMenu, false); addAndMakeVisible (b); }
        keyAtt = std::make_unique<ParameterAttachment> (*p.apvts.getParameter ("gw_engine"), [this] (float v) { for (int i = 0; i < keys.size(); ++i) keys[i]->setToggleState (i == roundToInt (v), dontSendNotification); }); keyAtt->sendInitialUpdate();
        for (int i : { (int) vx::gw_decay, (int) vx::gw_predelay, (int) vx::gw_mix, (int) vx::gw_tone, (int) vx::gw_mod, (int) vx::gw_param1, (int) vx::gw_param2, (int) vx::gw_low, (int) vx::gw_high, (int) vx::gw_width }) addAndMakeVisible (main.add (new Knob (p, i, 16)));
        for (Component* c : std::initializer_list<Component*> { &prev, &next, &bank, &freeze, &infinite }) addAndMakeVisible (c); if (! full) { addAndMakeVisible (all); all.setTooltip ("Opens everything this reverb offers."); all.onClick = [this] { if (openAll) openAll(); }; }
        prev.setTitle ("Previous Gravewake preset"); next.setTitle ("Next Gravewake preset"); prev.onClick = [this] { p.stepGravewake (-1); tick(); }; next.onClick = [this] { p.stepGravewake (1); tick(); }; bank.setTooltip ("315 reverb presets by style. They change only the reverb, never your amp."); bank.onClick = [this] { menu(); }; infinite.t.setButtonText ("Infinite"); setInterceptsMouseClicks (false, true); tick();
    }
    struct KeyMenu : MouseListener { GravewakeView& v; explicit KeyMenu (GravewakeView& x) : v (x) {} void mouseDown (const MouseEvent& e) override { if (e.mods.isPopupMenu()) midiMenu (v.p, vx::gw_engine, &v); } } keyMenu { *this };
    void menu()
    {
        PopupMenu m; const auto& l = p.gravewakeBank->factory(); StringArray cats; for (auto& i : l) cats.addIfNotAlreadyThere (i.category); const SafePointer<GravewakeView> safe (this);
        for (auto& c : cats) { PopupMenu s; bool here = false; for (auto& i : l) if (i.category == c) { const bool now = i.name == p.gravewakeName; here |= now; s.addItem (i.name + "   " + gw::engineInfo ((int) i.values.front().second).name, true, now, [safe, &i] { if (safe) { safe->p.loadGravewake (i); safe->tick(); } }); } m.addSubMenu (c, s, true, nullptr, here); }
        if (const auto own = std::make_shared<std::vector<GravewakeBank::Item>> (p.gravewakeBank->user()); ! own->empty()) { PopupMenu s; for (size_t k = 0; k < own->size(); ++k) s.addItem ((*own)[k].name, [safe, own, k] { if (safe) { safe->p.loadGravewake ((*own)[k]); safe->tick(); } }); m.addSeparator(); m.addSubMenu ("My Gravewake presets", s); }
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (&bank));
    }
    Component* make (int i) { const auto k = vx::kParams[i].kind; Component* c = k == vx::Kind::Float ? (Component*) new Knob (p, i, 14.5f) : k == vx::Kind::Choice ? (Component*) new Choice (p, i) : new Switch (p, i); if (i == vx::gw_spill) static_cast<Switch*> (c)->t.setButtonText ("Spill"); if (auto* q = dynamic_cast<Choice*> (c)) { q->l.setFont (fonts::label (14.5f)); q->l.setJustificationType (Justification::centred); } addAndMakeVisible (extra.add (c)); return c; }
    void tick()
    {
        const int now = jlimit (0, (int) gw::kNumEngines - 1, roundToInt (p.apvts.getRawParameterValue ("gw_engine")->load()));
        if (now != type)
        {
            type = now; p.gravewakeType->store (now); for (auto* k : main) { k->l.setText (gw::paramName (type, vx::gravewakeIndex (k->param)), dontSendNotification); k->s.updateText(); } groups.clear(); extra.clear();
            if (full)
            {
                using S = gw::Section; const std::pair<const char*, std::vector<S>> g[] { { gw::engineInfo (type).name, { S::Engine } }, { "Space", { S::Space } }, { "Decay by frequency", { S::Tone } }, { "Movement", { S::Mod } }, { "Dynamics", { S::Dynamics, S::Hold } }, { "Guitar and filters", { S::Filter } }, { "Stereo and old tails", { S::Routing } } };
                for (auto& [n, ss] : g) { Group q { n, {}, {} }; for (auto s : ss) for (int i = vx::kGwFirst; i < vx::kNumParams; ++i) if (i != vx::gw_freeze && i != vx::gw_infinite && vx::gravewakeUses (type, i) && gw::paramDef (vx::gravewakeIndex (i)).section == s) q.items.push_back (make (i)); if (! q.items.empty()) groups.push_back (std::move (q)); }
            }
            resized(); repaint();
        }
        const auto n = p.gravewakeName.isEmpty() ? String ("Gravewake presets") : p.gravewakeName; if (n != shownName) { shownName = n; bank.setButtonText (n); }
    }
    void resized() override
    {
        auto r = getLocalBounds(); auto h = r.removeFromTop (full ? 34 : 28); const auto put = [&h] (Component& c, int w, int gap) { c.setBounds (h.removeFromLeft (w)); h.removeFromLeft (gap); }; h.removeFromLeft (full ? 150 : 300); put (prev, 30, 3); put (bank, 200, 3); put (next, 30, 18); put (freeze, 96, 4); put (infinite, 100, 4); if (! full) all.setBounds (h.removeFromRight (116));
        r.removeFromTop (full ? 8 : 9); auto k = r.removeFromTop (30); for (int i = 0; i < keys.size(); ++i) { const int x = k.getWidth() * i / keys.size(), y = k.getWidth() * (i + 1) / keys.size(); keys[i]->setBounds (k.getX() + x, k.getY(), y - x - 4, 30); }
        r.removeFromTop (full ? 8 : 10); auto m = r.removeFromTop (full ? 122 : jmin (150, r.getHeight())); for (int i = 0; i < main.size(); ++i) main[i]->setBounds (Rectangle<int> (m.getX() + m.getWidth() * i / main.size(), m.getY(), m.getWidth() / main.size(), m.getHeight()).reduced (4, 0));
        if (! full) return; r.removeFromTop (6); const int cols = 11; std::vector<std::vector<Group*>> rows (1); int used = 0; for (auto& g : groups) { const int n = (int) g.items.size(); if (used + n > cols && used > 0) { rows.push_back ({}); used = 0; } rows.back().push_back (&g); used += n; }
        const int rh = jmin (112, r.getHeight() / jmax (1, (int) rows.size())), cw = r.getWidth() / cols; int y = r.getY(); for (auto& row : rows) { int x = r.getX(); for (auto* g : row) { const int n = (int) g->items.size(); g->area = { x, y, n * cw - 6, rh - 5 }; auto a = g->area.withTrimmedTop (21).withTrimmedBottom (1).withWidth (n * cw - 6); for (int i = 0; i < n; ++i) { auto cell = Rectangle<int> (a.getX() + a.getWidth() * i / n, a.getY(), a.getWidth() / n, a.getHeight()).reduced (3, 0); auto* c = g->items[(size_t) i]; if (dynamic_cast<Knob*> (c)) c->setBounds (cell); else if (dynamic_cast<Choice*> (c)) c->setBounds (cell.withTrimmedTop (4).withHeight (54)); else c->setBounds (cell.withTrimmedTop (24).withHeight (30)); } x += n * cw; } y += rh; }
    }
    void paint (Graphics& g) override { for (size_t i = 0; i < groups.size(); ++i) { const auto r = groups[i].area.toFloat(); g.setColour (col::raised.withAlpha (0.55f)); g.fillRoundedRectangle (r, 5); g.setColour (i == 0 ? col::ember : col::dim); g.setFont (fonts::label (15)); g.drawText (groups[i].title, r.reduced (9, 2).removeFromTop (19), Justification::centredLeft); } }
};
//==============================================================================
struct RigView::Panel : Component
{
    RigView& v; VXProcessor& p; String module; OwnedArray<Component> controls; OwnedArray<Knob> knobs; std::vector<Component*> sides; Plot plot; TextButton act, namAct; Label status; int irSeen = -1, meSeen = -1; std::vector<float> hist = std::vector<float> (150, 0.0f); size_t hi = 0; bool aligning = false;
    std::unique_ptr<GravewakeView> wake; TextButton studio { "Studio" }, wakeB { "Gravewake" }; std::unique_ptr<ParameterAttachment> typeAtt; bool deep = false;
    void showDeep (bool d) { deep = d; studio.setToggleState (! d, dontSendNotification); wakeB.setToggleState (d, dontSendNotification); for (auto* k : knobs) k->setVisible (! d); for (auto* c : controls) c->setVisible (! d); wake->setVisible (d); }
    enum Extra { rvb = 100, nothing = 0, di, autoIn, gate, chug, pitch, cab, par, eq, dly, nam, org, sht } extra = nothing;
    Panel (RigView& r, const String& m) : v (r), p (r.proc), module (m)
    {
        const int sw = switchOf (m);
        for (int i = 0; i < vx::kNumParams; ++i)
        {
            if (m != vx::kParams[i].module || i == sw || i == vx::rvb_type) continue;
            Component* c = nullptr; if (vx::kParams[i].kind == vx::Kind::Float) c = knobs.add (new Knob (p, i, 16, (m == "EQ" && i != vx::eq_level) || (i >= vx::org_b1 && i <= vx::org_b9) || (i >= vx::sht_i1 && i <= vx::sht_i8))); else { c = vx::kParams[i].kind == vx::Kind::Choice ? (Component*) new Choice (p, i) : new Switch (p, i); controls.add (c); sides.push_back (c); }
            addAndMakeVisible (c);
        }
        extra = m == "DI Match" ? di : m == "Auto Input" ? autoIn : m == "Gate" ? gate : m == "Chug" ? chug : m == "Pitch" ? pitch : m == "Cabinet" ? cab : m == "Parallel Amp" ? par : m == "EQ" ? eq : m == "Delay" ? dly : m.startsWith ("NAM") ? nam : m == "Organ" ? org : m == "Stutter-Shutter" ? sht : nothing;
        if (m == "Reverb")
        {
            wake = std::make_unique<GravewakeView> (p, false); wake->openAll = [this] { v.open (gravewakePage); }; addChildComponent (*wake); addAndMakeVisible (studio); addAndMakeVisible (wakeB); studio.setConnectedEdges (Button::ConnectedOnRight); wakeB.setConnectedEdges (Button::ConnectedOnLeft); studio.setTooltip ("The original reverb with six spaces."); wakeB.setTooltip (vx::kParams[vx::rvb_type].tip);
            typeAtt = std::make_unique<ParameterAttachment> (*p.apvts.getParameter ("rvb_type"), [this] (float x) { showDeep (x > 0.5f); }); studio.onClick = [this] { typeAtt->setValueAsCompleteGesture (0); }; wakeB.onClick = [this] { typeAtt->setValueAsCompleteGesture (1); }; typeAtt->sendInitialUpdate();
        }
        status.setFont (fonts::body (14)); status.setColour (Label::textColourId, col::dim); status.setJustificationType (Justification::centredLeft); status.setMinimumHorizontalScale (0.8f);
        if (extra == di || extra == cab || extra == par) addAndMakeVisible (plot);
        if (extra != nothing) addAndMakeVisible (status);
        if (extra == di) { act.setButtonText ("Analyse my guitar"); act.setTooltip ("Then play open strings and some chugs for about six seconds."); plot.empty = "No measurement yet. Press Analyse, then play for six seconds."; act.onClick = [this] { p.engine.match.startAnalysis(); }; }
        if (extra == autoIn) { act.setButtonText ("Start over"); act.setTooltip ("Forgets the learned gain and measures again."); act.onClick = [this] { p.engine.recallAutoGain (0); }; }
        if (extra == cab || extra == par) { act.setTooltip ("Choose a factory cabinet or your own impulse response. You can also drop a WAV file on the window."); act.onClick = [this] { v.open (irPage, slot()); }; }
        if (extra == nam) { act.setTooltip ("Choose a .nam file. You can also drop one on the window."); act.onClick = [this] { v.open (namPage, VXProcessor::mainCab, unit()); }; }
        if (extra == eq) { act.setButtonText ("Flat"); act.setTooltip ("Sets every band back to 0 dB."); act.onClick = [this] { for (int b = vx::eq_b01; b <= vx::eq_level; ++b) { auto* q = p.apvts.getParameter (vx::kParams[b].id); q->beginChangeGesture(); q->setValueNotifyingHost (q->getDefaultValue()); q->endChangeGesture(); } }; }
        if (extra == sht) { act.setButtonText ("Interval patterns..."); act.setTooltip ("Ready-made interval sequences. Edit them with the eight faders."); act.onClick = [this] { intervalMenu(); }; }
        if (extra == org) { act.setButtonText ("Registrations..."); act.setTooltip ("Ready-made drawbar settings."); act.onClick = [this] { drawbarMenu(); }; }
        if (extra == di || extra == autoIn || extra == cab || extra == par || extra == nam || extra == eq || extra == sht || extra == org) addAndMakeVisible (act);
        if (extra == par) { addAndMakeVisible (namAct); namAct.setTooltip ("Choose a NAM capture for the parallel amp. With this panel open you can also drop a .nam file on the window."); namAct.onClick = [this] { v.open (namPage, VXProcessor::parCab, unit()); }; auto* b = new TextButton ("Auto Align"); b->setTooltip ("Play a chug: finds the offset and polarity where both amps add up."); b->onClick = [this] { aligning = true; p.engine.startAlign(); }; controls.add (b); sides.push_back (b); addAndMakeVisible (b); }
    }
    void put (int id, float x) { auto* q = p.apvts.getParameter (vx::kParams[id].id); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (x)); q->endChangeGesture(); }
    struct Pattern { const char* name; std::vector<int> v; int scale; };
    void intervalMenu()
    {
        static const std::vector<Pattern> all { { "No intervals", { 0, 0, 0, 0, 0, 0, 0, 0 }, -1 }, { "Octave jumps", { 0, 12, 0, 12, 0, 12, 0, 12 }, -1 }, { "Fifths and octaves", { 0, 7, 12, 7 }, -1 }, { "Octave drop", { 0, 0, -12, 0, 0, -12, 0, -12 }, -1 }, { "Minor arpeggio", { 0, 3, 7, 12, 7, 3 }, 2 }, { "Major arpeggio", { 0, 4, 7, 12, 7, 4 }, 1 }, { "Diminished climb", { 0, 3, 6, 9, 12, 9, 6, 3 }, 9 }, { "Phrygian crawl", { 0, 1, 3, 1, 0, -2, 0, 1 }, 4 }, { "Phrygian dominant run", { 0, 1, 4, 5, 7, 8, 10, 12 }, 5 }, { "Tritone alarm", { 0, 6, 0, 6, 12, 6, 0, 6 }, 0 }, { "Scale up", { 0, 2, 3, 5, 7, 8, 10, 12 }, 2 }, { "Thirds", { 0, 3 }, 2 }, { "Wide leaps", { 0, 12, 24, 12, 7, 19, 7, -12 }, 0 } };
        PopupMenu m; for (size_t i = 0; i < all.size(); ++i) m.addItem (all[i].name, [safe = SafePointer<Panel> (this), i] { if (! safe) return; const auto& q = all[i]; for (int k = 0; k < 8; ++k) safe->put (vx::sht_i1 + k, k < (int) q.v.size() ? (float) q.v[(size_t) k] : 0.0f); safe->put (vx::sht_steps, (float) q.v.size()); if (q.scale >= 0) safe->put (vx::sht_scale, (float) q.scale); }); m.showMenuAsync (PopupMenu::Options().withTargetComponent (&act));
    }
    void drawbarMenu()
    {
        static const std::vector<Pattern> all { { "Rock 888", { 8, 8, 8, 0, 0, 0, 0, 0, 0 }, 1 }, { "Full organ", { 8, 8, 8, 8, 8, 8, 8, 8, 8 }, 2 }, { "Gospel", { 8, 8, 8, 6, 0, 0, 0, 4, 8 }, 2 }, { "Soft flutes", { 0, 0, 8, 4, 0, 2, 0, 0, 0 }, 1 }, { "Cathedral", { 8, 0, 8, 8, 0, 8, 0, 5, 8 }, 0 }, { "Horror", { 8, 6, 5, 0, 7, 0, 6, 4, 0 }, 2 }, { "Sub drone", { 8, 3, 6, 0, 0, 0, 0, 0, 0 }, 1 }, { "Whistle", { 0, 0, 8, 0, 0, 0, 0, 0, 8 }, 1 } };
        PopupMenu m; for (size_t i = 0; i < all.size(); ++i) m.addItem (all[i].name, [safe = SafePointer<Panel> (this), i] { if (! safe) return; for (int k = 0; k < 9; ++k) safe->put (vx::org_b1 + k, (float) all[i].v[(size_t) k]); safe->put (vx::org_rot, (float) all[i].scale); }); m.showMenuAsync (PopupMenu::Options().withTargetComponent (&act));
    }
    void faderPanel (Rectangle<int> r, int count, int faderW, int perRow, int rows, int sideCols)
    {
        act.setBounds (getWidth() - 180, 11, 160, 28); auto s = r.removeFromRight (sideCols * 138 - 8); int col = 0; auto c = s.removeFromLeft (130); for (auto* k : sides) { const int h = dynamic_cast<Choice*> (k) ? 54 : 30; if (c.getHeight() < h && ++col < sideCols) { s.removeFromLeft (8); c = s.removeFromLeft (130); } k->setBounds (c.removeFromTop (h)); c.removeFromTop (6); } r.removeFromRight (12);
        auto f = r.removeFromLeft (count * faderW).withTrimmedTop (-4).withTrimmedBottom (-6); for (int i = 0; i < count; ++i) knobs[i]->setBounds (f.removeFromLeft (faderW)); r.removeFromLeft (10); const int w = r.getWidth() / perRow, h = rows > 1 ? r.getHeight() / rows : jmin (140, r.getHeight()); auto a = r.withSizeKeepingCentre (r.getWidth(), h * rows);
        for (int i = count; i < knobs.size(); ++i) { const int k = i - count; knobs[i]->setBounds (Rectangle<int> (a.getX() + (k % perRow) * w, a.getY() + (k / perRow) * h, w, h).reduced (2, 0)); }
    }
    int unit() const { return extra == par ? 3 : module == "NAM 2" ? 1 : module == "NAM 3" ? 2 : 0; }
    VXProcessor::Slot slot() const { return extra == par ? VXProcessor::parCab : VXProcessor::mainCab; }
    void resized() override
    {
        auto r = getLocalBounds().reduced (20, 14).withTrimmedTop (34);
        if (wake) { studio.setBounds (112, 11, 90, 28); wakeB.setBounds (202, 11, 100, 28); wake->setBounds (getLocalBounds().reduced (20, 0).withTrimmedTop (11).withTrimmedBottom (8)); }
        if (extra == eq)
        {
            act.setBounds (getWidth() - 110, 12, 90, 28); knobs.getLast()->setBounds (r.removeFromRight (100).withSizeKeepingCentre (100, 146)); r.removeFromRight (10); r = r.withTrimmedTop (-10).withTrimmedBottom (-6); const float w = (float) r.getWidth() / 16;
            for (int i = 0; i < 16; ++i) knobs[i]->setBounds (Rectangle<float> ((float) r.getX() + w * (float) i, (float) r.getY(), w, (float) r.getHeight()).toNearestInt()); return;
        }
        if (extra == org) { faderPanel (r, 9, 46, 5, 1, 1); return; }
        if (extra == sht) { status.setBounds (180, 13, 560, 26); faderPanel (r, 8, 42, 4, 2, 2); return; }
        if (extra == dly) status.setBounds (120, 13, 500, 26);
        else if (extra != nothing) { auto e = r.removeFromRight (extra == par ? 250 : 320); r.removeFromRight (20); status.setBounds (e.removeFromBottom (24)); if (extra == par) { namAct.setBounds (e.removeFromTop (30)); e.removeFromTop (6); } if (act.isVisible()) { act.setBounds (e.removeFromTop (32)); e.removeFromTop (8); } plot.setBounds (e); live = e; }
        if (! sides.empty()) { const int sw = extra == par ? 118 : 150; auto s = r.removeFromRight (sw); r.removeFromRight (16); for (auto* c : sides) { if (s.getHeight() < 32) { s = r.removeFromRight (extra == par ? sw : sw - 26); r.removeFromRight (16); } c->setBounds (s.removeFromTop (dynamic_cast<Choice*> (c) ? 58 : 32)); s.removeFromTop (8); } }
        if (knobs.isEmpty()) return; const int rows = knobs.size() > 7 ? 2 : 1, per = (knobs.size() + rows - 1) / rows; const int w = jmin (rows > 1 ? 150 : 118, r.getWidth() / per), h = rows > 1 ? r.getHeight() / 2 : jmin (150, r.getHeight()); auto area = r.withSizeKeepingCentre (r.getWidth(), h * rows).withX (r.getX());
        for (int i = 0; i < knobs.size(); ++i) knobs[i]->setBounds (Rectangle<int> (area.getX() + (i % per) * w, area.getY() + (i / per) * h, w, h).reduced (4, 0));
    }
    Rectangle<int> live;
    void say (const String& t, bool warn = false) { status.setText (t, dontSendNotification); status.setColour (Label::textColourId, warn ? col::ember : col::dim); }
    void tick()
    {
        auto& e = p.engine; if (wake && deep) wake->tick();
        if (extra == di)
        {
            const double pr = e.match.progress(); act.setEnabled (pr < 0 || pr >= 1); const int key = pr >= 1 ? (int) std::lround (*p.apvts.getRawParameterValue ("di_profile") * 1e6 + *p.apvts.getRawParameterValue ("di_amount") * 1000 + *p.apvts.getRawParameterValue ("di_smooth")) : -2;
            say (pr < 0 ? "Not measured" : pr < 1 ? "Listening... " + String (roundToInt (pr * 100)) + "%  Keep playing." : "Correction curve, " + String (*p.apvts.getRawParameterValue ("di_on") > 0.5f ? "active" : "switched off"));
            if (key != meSeen || pr != lastPr) { meSeen = key; lastPr = pr; plot.pts.clear(); if (pr >= 1) { const auto m = e.match.measured(); double c[vx::DIMatch::kBands]; vx::DIMatch::curve (m.data(), (int) *p.apvts.getRawParameterValue ("di_profile"), *p.apvts.getRawParameterValue ("di_smooth") * 0.01, c); for (int i = 0; i < vx::DIMatch::kBands; ++i) plot.pts.push_back ({ (float) vx::DIMatch::bandHz (i), (float) (c[i] * *p.apvts.getRawParameterValue ("di_amount") * 0.01) }); } plot.repaint(); }
        }
        if (extra == autoIn || extra == chug) repaint (live);
        if (extra == dly) { const auto get = [this] (const char* n) { return (double) p.apvts.getRawParameterValue (n)->load(); }; const bool sync = get ("dly_sync") > 0.5; const double ms = sync ? vx::Engine::syncedMs ((int) get ("dly_div"), e.bpm) : get ("dly_time"); say ("Repeats every " + String (roundToInt (ms)) + " ms" + (sync ? " at " + String (e.bpm.load(), 1) + " BPM" : String())); }
        if (extra == sht)
        {
            const int st = e.shutterStep(), len = roundToInt (p.apvts.getRawParameterValue ("sht_steps")->load()); if (st != meSeen || len != irSeen) { meSeen = st; irSeen = len; for (int i = 0; i < 8; ++i) { knobs[i]->setAlpha (i < len ? 1.0f : 0.35f); knobs[i]->l.setColour (Label::textColourId, i == st ? col::ember : col::dim); } }
            const bool sync = *p.apvts.getRawParameterValue ("sht_sync") > 0.5f; say (sync ? "Locked to " + String (e.bpm.load(), 1) + " BPM. The faders set an interval for each step." : "Free running. The faders set an interval for each step.");
        }
        if (extra == nam && irSeen != p.irVersion) { irSeen = p.irVersion; const auto err = p.namError (unit()); act.setButtonText (p.hasNam (unit()) ? File (p.namPath (unit())).getFileNameWithoutExtension() : "Load a NAM capture..."); say (err.isNotEmpty() ? err : ! p.hasNam (unit()) ? "Nothing loaded yet. The signal passes unchanged." : String(), err.isNotEmpty()); repaint (live); }
        if (extra == autoIn) say (*p.apvts.getRawParameterValue ("ai_on") > 0.5f ? "Strum hard. It settles by itself." : "Switched off");
        if (extra == gate) { hist[hi++ % hist.size()] = e.gateGain(); repaint (live); say ("Gate opening, last 5 seconds"); }
        if (extra == chug) say ("Palm mute detector");
        if (extra == pitch) { const auto get = [this] (const char* n) { return (double) p.apvts.getRawParameterValue (n)->load(); }; const double st = get ("pitch_tune") + 12 * (get ("pitch_oct") - 2) + get ("pitch_wham") * 0.01 * get ("pitch_rng"); if (st != lastPr) { lastPr = st; repaint (live); } say ("Total shift. Adds " + String (1000.0 * vx::PitchShifter::latency (st - get ("pitch_wham") * 0.01 * get ("pitch_rng"), 48000) / 48000, 0) + " ms of delay."); }
        if (extra == par)
        {
            const bool cap = p.hasNam (3) && *p.apvts.getRawParameterValue ("pnam_on") > 0.5f; for (auto* k : knobs) { const int q = k->param; const bool own = q == vx::par_gain || q == vx::par_low || q == vx::par_mid || q == vx::par_high, theirs = q == vx::pnam_in || q == vx::pnam_out; k->setEnabled (own ? ! cap : theirs ? cap : true); k->setAlpha (k->isEnabled() ? 1.0f : 0.4f); }
            for (auto* c : sides) if (auto* q = dynamic_cast<Choice*> (c); q != nullptr && q->param == vx::par_model) { q->setEnabled (! cap); q->setAlpha (cap ? 0.4f : 1.0f); }
            namAct.setButtonText (p.hasNam (3) ? "NAM: " + File (p.namPath (3)).getFileNameWithoutExtension() : String ("Load a NAM capture..."));
        }
        if (extra == cab || extra == par) if (irSeen != p.irVersion) { irSeen = p.irVersion; act.setButtonText (p.irName (slot())); plot.setIR (p.irCopy (slot())); }
        if (extra == cab || extra == par) { const auto err = p.irError (slot()); if (aligning) { say ("Play a chug..."); if (e.alignReady()) { aligning = false; const auto a = e.finishAlign(); if (a.ok) for (auto [n, x] : { std::pair { "par_align", (float) a.ms }, std::pair { "par_inv", a.invert ? 1.0f : 0.0f } }) { auto* q = p.apvts.getParameter (n); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (x)); q->endChangeGesture(); } } } else if (extra == par && p.namError (3).isNotEmpty()) say (p.namError (3), true); else say (err.isNotEmpty() ? err : p.irCopy (slot()).stereo() ? "Stereo response" : "Mono response", err.isNotEmpty()); }
    }
    double lastPr = -99;
    void paint (Graphics& g) override
    {
        g.setColour (col::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 8); g.setColour (col::line); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8, 1); g.setColour (col::text); g.setFont (fonts::label (24)); g.drawText (module, 20, 10, 300, 30, Justification::centredLeft);
        const auto r = live.toFloat();
        if (extra == nam && p.hasNam (unit()))
        {
            const auto i = p.namInfo (unit()); g.setColour (col::bg); g.fillRoundedRectangle (r, 5); auto in = r.reduced (14, 10); const auto row = [&] (const String& k, const String& x) { auto q = in.removeFromTop (24); g.setFont (fonts::body (14.5f)); g.setColour (col::dim); g.drawText (k, q.removeFromLeft (100), Justification::centredLeft); g.setColour (col::text); g.drawFittedText (x, q.toNearestInt(), Justification::centredLeft, 1, 0.8f); };
            if (! i.name.empty()) row ("Name", String::fromUTF8 (i.name.c_str())); row ("Type", String (i.architecture == "SlimmableContainer" ? "A2" : i.architecture) + ", file version " + i.version); row ("Made at", String (i.sampleRate / 1000, 1) + " kHz"); row ("Input level", i.calibrated ? "Stored in the file" : "Not stated, using standard"); if (! i.gear.empty()) row ("Gear", String (i.gear).replaceCharacter ('_', ' '));
        }
        if (extra == autoIn) { const float gdb = p.engine.autoGainDb(); g.setColour (col::text); g.setFont (fonts::label (64)); g.drawText ((gdb > 0 ? "+" : "") + String (gdb, 1) + " dB", r, Justification::centred); }
        if (extra == pitch) { const double st = lastPr < -90 ? 0 : lastPr; g.setColour (col::text); g.setFont (fonts::label (64)); g.drawText ((st > 0 ? "+" : "") + String (st, std::abs (st - std::round (st)) < 0.05 ? 0 : 1) + " st", r, Justification::centred); }
        if (extra == gate) { g.setColour (col::bg); g.fillRoundedRectangle (r, 5); Path q; const auto in = r.reduced (6); q.startNewSubPath (in.getBottomLeft()); for (size_t i = 0; i < hist.size(); ++i) q.lineTo (in.getX() + in.getWidth() * (float) i / (float) (hist.size() - 1), in.getBottom() - in.getHeight() * hist[(hi + i) % hist.size()]); q.lineTo (in.getBottomRight()); q.closeSubPath(); g.setColour (col::ember.withAlpha (0.55f)); g.fillPath (q); }
        if (extra == chug) { const float a = p.engine.palmMute(); auto b = r.withSizeKeepingCentre (r.getWidth(), 40); g.setColour (col::bg); g.fillRoundedRectangle (b, 5); g.setColour (col::ember.withAlpha (0.3f + 0.7f * a)); g.fillRoundedRectangle (b.withWidth (jmax (4.0f, b.getWidth() * a)), 5); g.setColour (col::dim); g.setFont (fonts::body (14)); g.drawText ("Open", b.translated (0, 32), Justification::centredLeft); g.drawText ("Muted", b.translated (0, 32), Justification::centredRight); }
    }
};
//==============================================================================
struct Page : Component
{
    String title; TextButton done { "Close" }; std::function<void()> onClose; explicit Page (String t) : title (std::move (t)) { addAndMakeVisible (done); done.onClick = [this] { onClose(); }; setWantsKeyboardFocus (true); }
    bool keyPressed (const KeyPress& k) override { if (k == KeyPress::escapeKey) { onClose(); return true; } return false; }
    void paint (Graphics& g) override { g.fillAll (col::bg.withAlpha (0.6f)); g.setColour (col::panel); g.fillRoundedRectangle (box().toFloat(), 8); g.setColour (col::line); g.drawRoundedRectangle (box().toFloat(), 8, 1); g.setColour (col::text); g.setFont (fonts::label (28)); g.drawText (title, box().reduced (24, 16).removeFromTop (34), Justification::centredLeft); }
    virtual Rectangle<int> box() const { return getLocalBounds().reduced (70, 14); }
    Rectangle<int> content() { auto r = box().reduced (24, 16); done.setBounds (r.removeFromTop (34).removeFromRight (90)); r.removeFromTop (14); return r; }
    virtual void tick() {}
};
struct Rows : Component, ListBoxModel // simple text list
{
    struct Row { String a, b, c; bool star = false, showStar = false; }; std::vector<Row> rows; ListBox box { {}, this }; std::function<void (int)> pick, star, twice; bool quiet = false; int rowH = 34, cw = 190;
    Rows() { box.setRowHeight (rowH); addAndMakeVisible (box); } void resized() override { box.setBounds (getLocalBounds()); }
    int getNumRows() override { return (int) rows.size(); }
    String getNameForRow (int r) override { return r >= 0 && r < getNumRows() ? rows[(size_t) r].a : String(); }
    void paintListBoxItem (int r, Graphics& g, int w, int h, bool sel) override
    {
        if (r >= getNumRows()) return; const auto& q = rows[(size_t) r]; if (sel) { g.setColour (col::emberDark); g.fillRoundedRectangle (0, 1, (float) w - 10, (float) h - 2, 4); }
        int x = 10; if (q.showStar) { Path s; s.addStar ({ 18.0f, (float) h / 2 }, 5, 3.6f, 8.0f, 0); if (q.star) { g.setColour (col::ember); g.fillPath (s); } else { g.setColour (sel ? col::dim : col::faint); g.strokePath (s, PathStrokeType (1.2f)); } x = 36; }
        g.setColour (col::text); g.setFont (fonts::bold (15.5f)); const int aw = q.b.isEmpty() ? w - x - 20 : 190; g.drawText (q.a, x, 0, aw, h, Justification::centredLeft); g.setFont (fonts::body (14.5f)); g.setColour (sel ? col::text : col::dim); if (q.b.isNotEmpty()) g.drawText (q.b, x + 200, 0, w - x - 200 - (q.c.isEmpty() ? 20 : cw), h, Justification::centredLeft); g.drawText (q.c, w - cw, 0, cw - 22, h, Justification::centredRight);
    }
    void listBoxItemClicked (int r, const MouseEvent& e) override { if (r < getNumRows() && rows[(size_t) r].showStar && e.x < 34 && star) star (r); }
    void selectedRowsChanged (int r) override { if (! quiet && r >= 0 && pick) pick (r); }
    void listBoxItemDoubleClicked (int r, const MouseEvent&) override { if (twice) twice (r); }
    void show (int r) { quiet = true; box.updateContent(); if (r >= 0) box.selectRow (r); else box.deselectAllRows(); box.repaint(); quiet = false; }
};
//==============================================================================
struct PresetPageC : Page
{
    VXProcessor& p; Rows cats, list; TextEditor search, name; ComboBox cat; TextButton save { "Save" }, imp { "Import..." }, exp { "Export..." }, del { "Delete" }; Label msg; std::vector<Preset> shown; String category { "All" }; std::unique_ptr<FileChooser> fc; std::vector<String> catNames; bool sure = false;
    PresetPageC (VXProcessor& q, bool saving) : Page ("Presets"), p (q)
    {
        for (Component* c : std::initializer_list<Component*> { &cats, &list, &search, &name, &cat, &save, &imp, &exp, &del, &msg }) addAndMakeVisible (c);
        for (auto* t : { &search, &name }) { t->setFont (fonts::body (15.5f)); t->setIndents (10, 7); } search.setTextToShowWhenEmpty ("Search presets", col::dim); name.setTextToShowWhenEmpty ("Name for the current sound", col::dim);
        search.onTextChange = [this] { refresh(); }; cat.setEditableText (true); cat.setTooltip ("Pick a category or type a new one."); msg.setFont (fonts::body (14)); msg.setColour (Label::textColourId, col::dim);
        cats.pick = [this] (int r) { category = catNames[(size_t) r]; refresh(); };
        list.pick = [this] (int r) { p.loadPreset (shown[(size_t) r]); sure = false; update(); }; list.twice = [this] (int) { onClose(); }; list.star = [this] (int r) { p.presets.toggleFavorite (shown[(size_t) r].name); refresh(); };
        save.onClick = [this] { const auto e = p.presets.save (name.getText(), cat.getText().isEmpty() ? "User" : cat.getText(), p.getSound()); if (e.isEmpty()) { p.presetName = name.getText().trim(); p.markClean(); category = "User"; search.clear(); refresh(); say ("Saved."); } else say (e, true); };
        imp.onClick = [this] { fc = std::make_unique<FileChooser> ("Import presets", File::getSpecialLocation (File::userDocumentsDirectory), "*.vxpreset"); fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems, [this] (const FileChooser& f) { String e; int n = 0; for (auto& x : f.getResults()) { const auto r = p.presets.importFile (x); if (r.isEmpty()) ++n; else e = r; } if (n + e.length()) { category = "User"; refresh(); say (e.isEmpty() ? String (n) + (n == 1 ? " preset imported." : " presets imported.") : e, e.isNotEmpty()); } }); };
        exp.onClick = [this] { Preset q2; q2.name = p.presetName; q2.category = cat.getText(); q2.sound = p.getSound(); fc = std::make_unique<FileChooser> ("Export the current sound", File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (File::createLegalFileName (q2.name) + ".vxpreset"), "*.vxpreset"); fc->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this, q2] (const FileChooser& f) { if (f.getResult() != File()) { const auto e = PresetLibrary::exportFile (q2, f.getResult()); say (e.isEmpty() ? "Exported." : e, e.isNotEmpty()); } }); };
        del.onClick = [this] { const auto* q2 = p.presets.find (p.presetName); if (! q2 || q2->factory) return; if (! sure) { sure = true; del.setButtonText ("Really delete?"); return; } const auto c = *q2; say (p.presets.remove (c) ? "Moved to the trash." : "Couldn't delete the file.", false); sure = false; refresh(); };
        refresh(); if (saving) MessageManager::callAsync ([s = SafePointer<TextEditor> (&name)] { if (s && s->isShowing()) s->grabKeyboardFocus(); });
    }
    void say (const String& t, bool warn = false) { msg.setText (t, dontSendNotification); msg.setColour (Label::textColourId, warn ? col::ember : col::dim); }
    void refresh()
    {
        catNames = { "All", "Favorites", "User" }; for (auto& c : p.presets.categories()) if (c != "User") catNames.push_back (c); cats.rows.clear(); int sel = 0, i = 0; for (auto& c : catNames) { if (c == category) sel = i; cats.rows.push_back ({ c, {}, {} }); ++i; } cats.show (sel);
        shown.clear(); list.rows.clear(); for (auto* q : p.presets.filter (category, search.getText())) { shown.push_back (*q); list.rows.push_back ({ q->name, q->info, q->category, p.presets.isFavorite (q->name), true }); }
        cat.clear (dontSendNotification); int id = 1; for (auto& c : p.presets.categories()) cat.addItem (c, id++); update(); say (shown.empty() ? "Nothing matches." : String());
    }
    void update()
    {
        int sel = -1; for (size_t i = 0; i < shown.size(); ++i) if (shown[i].name == p.presetName) sel = (int) i; list.show (sel); const auto* q = p.presets.find (p.presetName); del.setEnabled (q && ! q->factory); del.setButtonText ("Delete"); name.setText (q && q->factory ? String() : p.presetName, false); cat.setText (q ? q->category : "User", dontSendNotification);
    }
    void resized() override { auto r = content(); auto f = r.removeFromBottom (36); r.removeFromBottom (12); msg.setBounds (f.removeFromRight (190)); name.setBounds (f.removeFromLeft (250)); f.removeFromLeft (8); cat.setBounds (f.removeFromLeft (170)); f.removeFromLeft (8); save.setBounds (f.removeFromLeft (80)); f.removeFromLeft (24); for (auto* b : { &imp, &exp, &del }) { b->setBounds (f.removeFromLeft (b == &del ? 112 : 88)); f.removeFromLeft (8); } auto l = r.removeFromLeft (190); r.removeFromLeft (16); cats.setBounds (l); search.setBounds (r.removeFromTop (34)); r.removeFromTop (8); list.setBounds (r); }
};
struct IRPageC : Page
{
    VXProcessor& p; VXProcessor::Slot slot; String before; Rows list; std::vector<String> src; TextButton file { "Load a WAV..." }, folder { "Open IR folder" }, riff { "Test riff" }, revert { "Undo change" }; Plot plot; Label msg; Knob* level = nullptr; std::unique_ptr<Knob> lk; std::unique_ptr<FileChooser> fc; int seen = -1;
    IRPageC (VXProcessor& q, VXProcessor::Slot s) : Page (s == VXProcessor::mainCab ? "Cabinet" : "Parallel amp cabinet"), p (q), slot (s), before (q.irSource (s))
    {
        for (Component* c : std::initializer_list<Component*> { &list, &file, &folder, &riff, &revert, &plot, &msg }) addAndMakeVisible (c); msg.setFont (fonts::body (14)); if (s == VXProcessor::mainCab) { lk = std::make_unique<Knob> (p, vx::cab_level); addAndMakeVisible (*lk); }
        riff.setTooltip ("Plays a built-in low-tuned riff through the whole rig, so you can compare without a guitar."); riff.onClick = [this] { p.engine.playRiff (! p.engine.riffPlaying()); };
        list.pick = [this] (int r) { p.loadIR (slot, src[(size_t) r]); }; list.twice = [this] (int) { onClose(); }; revert.onClick = [this] { p.loadIR (slot, before); mark(); };
        file.onClick = [this] { fc = std::make_unique<FileChooser> ("Load an impulse response", File::getSpecialLocation (File::userDocumentsDirectory), "*.wav;*.aif;*.aiff;*.flac"); fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& f) { if (f.getResult().existsAsFile()) { p.loadIR (slot, f.getResult().getFullPathName()); refresh(); } }); };
        folder.setTooltip ("WAV files you put in this folder, or in folders inside it, always show up in this list."); folder.onClick = [this] { p.presets.irFolder().createDirectory(); p.presets.irFolder().revealToUser(); };
        list.cw = 86; refresh();
    }
    ~IRPageC() override { p.engine.playRiff (false); }
    void refresh()
    {
        list.rows.clear(); src.clear(); for (auto& c : vx::factoryCabs()) { list.rows.push_back ({ c.name, c.info, "Factory" }); src.push_back ("factory:" + String (c.name)); }
        auto f = p.presets.irFolder().findChildFiles (File::findFiles, true, "*.wav;*.aif;*.aiff;*.flac"); f.sort(); if (f.size() > 3000) f.removeRange (3000, f.size()); for (auto& x : f) { list.rows.push_back ({ x.getFileNameWithoutExtension(), x.getParentDirectory() == p.presets.irFolder() ? String ("Your IR folder") : x.getParentDirectory().getFileName(), "Yours" }); src.push_back (x.getFullPathName()); }
        const auto now = p.irSource (slot); if (std::find (src.begin(), src.end(), now) == src.end()) { list.rows.push_back ({ p.irName (slot), now, "Yours" }); src.push_back (now); } mark();
    }
    void mark() { const auto i = std::find (src.begin(), src.end(), p.irSource (slot)); list.show (i == src.end() ? -1 : (int) (i - src.begin())); }
    void tick() override { riff.setToggleState (p.engine.riffPlaying(), dontSendNotification); if (seen != p.irVersion) { seen = p.irVersion; plot.setIR (p.irCopy (slot)); const auto e = p.irError (slot); msg.setText (e.isNotEmpty() ? e : "Click a cabinet to hear it straight away.", dontSendNotification); msg.setColour (Label::textColourId, e.isNotEmpty() ? col::ember : col::dim); mark(); } }
    void resized() override { auto r = content(); auto f = r.removeFromBottom (34); r.removeFromBottom (12); file.setBounds (f.removeFromLeft (130)); f.removeFromLeft (8); folder.setBounds (f.removeFromLeft (130)); f.removeFromLeft (8); revert.setBounds (f.removeFromLeft (120)); f.removeFromLeft (16); msg.setBounds (f); auto s = r.removeFromRight (270); r.removeFromRight (16); riff.setBounds (s.removeFromTop (34)); s.removeFromTop (10); plot.setBounds (s.removeFromTop (190)); if (lk) lk->setBounds (s.removeFromBottom (140).withSizeKeepingCentre (120, 140)); list.setBounds (r); }
};
struct NamPageC : Page
{
    VXProcessor& p; Rows list; std::vector<String> src; TextButton file { "Load a file..." }, folder { "Open capture folder" }, riff { "Test riff" }; TextEditor search; Label msg; std::unique_ptr<FileChooser> fc; std::unique_ptr<Choice> mode; Array<File> found; int seen = -1;
    int unit; NamPageC (VXProcessor& q, int u) : Page (u == 3 ? "Parallel amp NAM capture" : u ? "NAM " + String (u + 1) + " captures" : String ("NAM captures")), p (q), unit (u)
    {
        mode = std::make_unique<Choice> (p, u == 3 ? vx::pnam_mode : u == 2 ? vx::nam3_mode : u == 1 ? vx::nam2_mode : vx::nam_mode); for (Component* c : std::initializer_list<Component*> { &list, &file, &folder, &riff, &search, &msg, mode.get() }) addAndMakeVisible (c); msg.setFont (fonts::body (14)); search.setFont (fonts::body (15.5f)); search.setIndents (10, 7); search.setTextToShowWhenEmpty ("Search captures", col::dim); search.onTextChange = [this] { fill(); };
        riff.setTooltip ("Plays a built-in low-tuned riff through the whole rig, so you can compare without a guitar."); riff.onClick = [this] { p.engine.playRiff (! p.engine.riffPlaying()); }; list.cw = 20; list.pick = [this] (int r) { use (src[(size_t) r]); }; list.twice = [this] (int) { onClose(); };
        file.onClick = [this] { fc = std::make_unique<FileChooser> ("Load a NAM capture", File::getSpecialLocation (File::userDocumentsDirectory), "*.nam"); fc->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& f) { if (f.getResult().existsAsFile()) { use (f.getResult().getFullPathName()); scan(); } }); };
        folder.setTooltip ("Captures you put in this folder, or in folders inside it, always show up in this list."); folder.onClick = [this] { p.presets.namFolder().createDirectory(); p.presets.namFolder().revealToUser(); }; scan();
    }
    ~NamPageC() override { p.engine.playRiff (false); }
    void use (const String& f) { if (! p.loadNam (unit, f).isEmpty()) return; const auto on = [this] (const String& id) { if (*p.apvts.getRawParameterValue (id) > 0.5f) return; auto* q = p.apvts.getParameter (id); q->beginChangeGesture(); q->setValueNotifyingHost (1); q->endChangeGesture(); }; on (VXProcessor::namSwitch (unit)); if (unit == 3) on ("par_on"); }
    void scan() { found = p.presets.namFolder().findChildFiles (File::findFiles, true, "*.nam"); found.sort(); if (found.size() > 5000) found.removeRange (5000, found.size()); const File now (p.namPath (unit)); if (p.hasNam (unit) && ! found.contains (now)) found.insert (0, now); fill(); }
    void fill() { list.rows.clear(); src.clear(); for (auto& x : found) if (x.getFileNameWithoutExtension().containsIgnoreCase (search.getText())) { list.rows.push_back ({ x.getFileNameWithoutExtension(), x.getParentDirectory().getFileName(), {} }); src.push_back (x.getFullPathName()); } mark(); }
    void mark() { const auto i = std::find (src.begin(), src.end(), p.namPath (unit)); list.show (i == src.end() ? -1 : (int) (i - src.begin())); }
    void tick() override { riff.setToggleState (p.engine.riffPlaying(), dontSendNotification); if (seen != p.irVersion) { seen = p.irVersion; const auto e = p.namError (unit); msg.setText (e.isNotEmpty() ? e : found.isEmpty() ? "No captures yet. Load a file, or put your .nam files in the capture folder." : "Click a capture to hear it straight away.", dontSendNotification); msg.setColour (Label::textColourId, e.isNotEmpty() ? col::ember : col::dim); mark(); } }
    void resized() override { auto r = content(); auto f = r.removeFromBottom (34); r.removeFromBottom (12); file.setBounds (f.removeFromLeft (130)); f.removeFromLeft (8); folder.setBounds (f.removeFromLeft (160)); f.removeFromLeft (16); msg.setBounds (f); auto s = r.removeFromRight (230); r.removeFromRight (16); riff.setBounds (s.removeFromTop (34)); s.removeFromTop (14); mode->setBounds (s.removeFromTop (58)); search.setBounds (r.removeFromTop (34)); r.removeFromTop (8); list.setBounds (r); }
};
struct TunerPageC : Page
{
    VXProcessor& p; Knob ref; Switch mute; TextButton views[3]; vx::Tuner::Result r; double phase = 0, last = 0; float fade = 0;
    explicit TunerPageC (VXProcessor& q) : Page ("Tuner"), p (q), ref (q, vx::tuner_ref), mute (q, vx::tuner_mute) { addAndMakeVisible (ref); addAndMakeVisible (mute); static const char* n[] { "Strobe", "Needle", "Meter" }; for (int i = 0; i < 3; ++i) { views[i].setButtonText (n[i]); views[i].onClick = [this, i] { auto* q2 = p.apvts.getParameter ("tuner_view"); q2->beginChangeGesture(); q2->setValueNotifyingHost (q2->convertTo0to1 ((float) i)); q2->endChangeGesture(); }; addAndMakeVisible (views[i]); } last = Time::getMillisecondCounterHiRes(); }
    void resized() override { auto c = content(); auto t = box().reduced (24, 16).removeFromTop (34).withTrimmedLeft (110); for (auto& b : views) { b.setBounds (t.removeFromLeft (90)); t.removeFromLeft (6); } auto f = c.removeFromBottom (120); ref.setBounds (f.removeFromRight (110)); mute.setBounds (f.removeFromLeft (200).withSizeKeepingCentre (200, 30)); }
    void tick() override
    {
        const double now = Time::getMillisecondCounterHiRes(), dt = jmin (0.1, (now - last) / 1000); last = now; const auto n = p.engine.tuner.analyse (*p.apvts.getRawParameterValue ("tuner_ref"));
        if (n.valid) { r = n; fade = 1; phase += dt * (r.cents * 0.055); } else fade = jmax (0.0f, fade - 0.03f); needle += 0.3 * ((fade > 0.02f ? jlimit (-50.0, 50.0, r.cents) : 0.0) - needle); for (int i = 0; i < 3; ++i) views[i].setToggleState (i == view(), dontSendNotification); repaint();
    }
    double needle = 0; int view() const { return (int) *p.apvts.getRawParameterValue ("tuner_view"); }
    void drawNeedle (Graphics& g, Rectangle<float> s, Colour c, bool in)
    {
        const Point<float> o { s.getCentreX(), s.getBottom() + 150 }; const float R1 = s.getHeight() + 130; const auto at = [&] (double cents, float rad) { const float a = (float) (cents / 50 * 0.62); return Point<float> (o.x + rad * std::sin (a), o.y - rad * std::cos (a)); };
        g.saveState(); g.reduceClipRegion (s.toNearestInt()); g.setColour (Colour (0xff0b0c0e)); g.fillRoundedRectangle (s, 6); for (int t = -50; t <= 50; t += 5) { const bool big = t % 25 == 0; g.setColour (t == 0 ? (in ? col::ok : col::text) : big ? col::dim : col::faint); g.drawLine ({ at (t, R1), at (t, R1 - (big ? 24.0f : 13.0f)) }, big ? 2.4f : 1.4f); if (big) { g.setFont (fonts::body (14)); g.drawText ((t > 0 ? "+" : "") + String (t), Rectangle<float> (50, 18).withCentre (at (t, R1 - 38)), Justification::centred); } }
        g.setColour (c); g.drawLine ({ at (needle, 100), at (needle, R1 - 8) }, 3.2f); g.restoreState();
    }
    void drawMeter (Graphics& g, Rectangle<float> s, bool in) // 21 lamps, 5 cents each, like a pedal tuner
    {
        g.setColour (Colour (0xff0b0c0e)); g.fillRoundedRectangle (s, 6); auto r = s.reduced (24, 40); const float w = r.getWidth() / 21; const int now = roundToInt (needle / 5);
        for (int i = -10; i <= 10; ++i) { const bool lit = fade > 0.02f && (in ? i == 0 : i == now || (now < 0 ? i > now && i < 0 : i < now && i > 0)); const auto b = Rectangle<float> (w - 7, i == 0 ? r.getHeight() + 22 : r.getHeight()).withCentre ({ r.getX() + w * ((float) i + 10.5f), r.getCentreY() }); const auto c = i == 0 ? col::ok : col::ember; g.setColour (lit ? c.withAlpha (i == now || in ? 1.0f : 0.45f) : col::raised); g.fillRoundedRectangle (b, 3); }
        g.setFont (fonts::body (15)); g.setColour (fade > 0.02f && ! in && r.getWidth() > 0 && needle < 0 ? col::text : col::faint); g.drawText ("Flat", s.reduced (24, 10), Justification::bottomLeft); g.setColour (fade > 0.02f && ! in && needle > 0 ? col::text : col::faint); g.drawText ("Sharp", s.reduced (24, 10), Justification::bottomRight);
    }
    void paint (Graphics& g) override
    {
        Page::paint (g); static const char* n[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }; auto a = box().reduced (24, 60).withTrimmedBottom (90); const bool in = r.valid && std::abs (r.cents) < 2; const auto c = (in ? col::ok : col::ember).withMultipliedAlpha (0.15f + 0.85f * fade);
        // strobe: stands still in tune, runs right when sharp and left when flat; lower rows are finer
        auto s = a.removeFromBottom (170).toFloat(); if (view() == 1) drawNeedle (g, s, c, in); else if (view() == 2) drawMeter (g, s, in);
        else { g.saveState(); Path clip; clip.addRoundedRectangle (s, 6); g.reduceClipRegion (clip); g.setColour (Colour (0xff0b0c0e)); g.fillRect (s); g.setColour (c);
        for (int row = 0; row < 3; ++row) { const float w = s.getWidth() / (float) (6 << row), y = s.getY() + (float) row * s.getHeight() / 3 + 3, h = s.getHeight() / 3 - 6; float x = (float) std::fmod (phase * (1 << row), 1.0) * w; if (x > 0) x -= w; for (x -= 0; x < s.getRight(); x += w) g.fillRect (s.getX() + x, y, w * 0.5f, h); } g.restoreState(); }
        if (fade < 0.02f) { g.setColour (col::dim); g.setFont (fonts::body (18)); g.drawText ("Play a single string", a, Justification::centred); return; }
        const float al = 0.25f + 0.75f * fade; g.setColour (col::text.withAlpha (al)); g.setFont (fonts::label (120)); g.drawText (String (n[((r.note % 12) + 12) % 12]) + String (r.note / 12 - 1), a.withTrimmedBottom (30), Justification::centred); g.setFont (fonts::body (18)); g.setColour (c); g.drawText ((r.cents > 0 ? "+" : "") + String (r.cents, 1) + " cents", a.removeFromBottom (34), Justification::centred); g.setColour (col::dim.withAlpha (al)); g.drawText (String (r.hz, 2) + " Hz", a.withTrimmedRight (20), Justification::centredRight);
    }
};
struct MetroPageC : Page
{
    VXProcessor& p; Knob bpm, vol; Choice beats, sub, sound; Switch sync, accent; TextButton go, tap { "Tap" }, less { "-1" }, more { "+1" }; float flash = 0; int beat = -1;
    explicit MetroPageC (VXProcessor& q) : Page ("Metronome"), p (q), bpm (q, vx::met_bpm, 19), vol (q, vx::met_vol, 19), beats (q, vx::met_beats), sub (q, vx::met_sub), sound (q, vx::met_sound), sync (q, vx::met_sync), accent (q, vx::met_accent)
    {
        for (Component* c : std::initializer_list<Component*> { &bpm, &vol, &beats, &sub, &sound, &sync, &accent, &go, &tap, &less, &more }) addAndMakeVisible (c);
        go.onClick = [this] { set ("met_on", *p.apvts.getRawParameterValue ("met_on") < 0.5f ? 1.0f : 0.0f); }; less.onClick = [this] { set ("met_bpm", std::round (get()) - 1); }; more.onClick = [this] { set ("met_bpm", std::round (get()) + 1); }; tap.setTooltip ("Tap at least three times in the tempo you want.");
        tap.onStateChange = [this] { if (! tap.isDown() || down) { down = tap.isDown(); return; } down = true; p.tapTempo(); };
    }
    bool down = false; float get() const { return *p.apvts.getRawParameterValue ("met_bpm"); }
    void set (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (v)); q->endChangeGesture(); }
    void tick() override { const bool on = *p.apvts.getRawParameterValue ("met_on") > 0.5f; go.setButtonText (on ? "Stop" : "Start"); go.setToggleState (on, dontSendNotification); const int b = p.engine.metronome.beat; if (b != beat) { beat = b; flash = 1; } else flash = jmax (0.35f, flash - 0.06f); repaint(); }
    void paint (Graphics& g) override
    {
        Page::paint (g); const int n = (int) *p.apvts.getRawParameterValue ("met_beats") + 1; auto r = box().reduced (24, 70).removeFromTop (110).toFloat(); g.setColour (Colour (0xff0b0c0e)); g.fillRoundedRectangle (r, 6); const float w = r.getWidth() / (float) n, d = jmin (56.0f, w - 14);
        for (int i = 0; i < n; ++i) { const auto c = Rectangle<float> (d, d).withCentre ({ r.getX() + w * ((float) i + 0.5f), r.getCentreY() }); const bool lit = i == beat; g.setColour (lit ? (i == 0 ? col::ember : col::text).withAlpha (flash) : col::raised); g.fillEllipse (c); g.setColour (lit ? Colour (0xff17110e) : col::faint); g.setFont (fonts::label (d * 0.45f)); g.drawText (String (i + 1), c, Justification::centred); }
        const double host = p.engine.bpm; if (*p.apvts.getRawParameterValue ("met_sync") > 0.5f && std::abs (host - get()) > 0.05) { g.setColour (col::dim); g.setFont (fonts::body (15)); g.drawText ("Following the host at " + String (host, 1) + " BPM", box().reduced (24, 20).removeFromBottom (24), Justification::centredRight); }
    }
    void resized() override
    {
        auto r = content(); r.removeFromTop (136); auto l = r.removeFromLeft (190); bpm.setBounds (l.removeFromTop (190)); l.removeFromTop (8); auto row = l.removeFromTop (34); less.setBounds (row.removeFromLeft (52)); more.setBounds (row.removeFromRight (52)); tap.setBounds (row.reduced (8, 0)); l.removeFromTop (12); go.setBounds (l.removeFromTop (44));
        r.removeFromLeft (50); auto m = r.removeFromLeft (220); for (auto* c : { &beats, &sub, &sound }) { c->setBounds (m.removeFromTop (58)); m.removeFromTop (14); } r.removeFromLeft (50); vol.setBounds (r.removeFromLeft (150).removeFromTop (190)); r.removeFromLeft (40); r.removeFromTop (22); accent.setBounds (r.removeFromTop (32)); r.removeFromTop (8); sync.setBounds (r.removeFromTop (32));
    }
};
struct MidiPageC : Page
{
    struct Row : Component
    {
        MidiPageC& o; MidiControl::Binding b; ComboBox mode; TextButton del { "Remove" }; Slider range { Slider::TwoValueHorizontal, Slider::NoTextBox };
        Row (MidiPageC& q, MidiControl::Binding x) : o (q), b (x)
        {
            addAndMakeVisible (mode); addAndMakeVisible (del); for (int i = 0; i < MidiControl::kModes; ++i) mode.addItem (MidiControl::modeName (i), i + 1); mode.setSelectedId (b.mode + 1, dontSendNotification); mode.setTooltip ("Switch: each press flips it. Hold: on only while pressed. Pedal: follows the pedal's position."); mode.setEnabled (b.target < MidiControl::nextPreset);
            mode.onChange = [this] { b.mode = mode.getSelectedId() - 1; o.change (b); }; del.onClick = [this] { auto t = b.target; auto& m = o.p.midi; MessageManager::callAsync ([&m, t] { m.remove (t); }); };
            if (b.target < MidiControl::nextPreset && vx::kParams[b.target].kind == vx::Kind::Float) { addAndMakeVisible (range); range.setRange (0, 1); range.setMinAndMaxValues (jmin (b.from, b.to), jmax (b.from, b.to), dontSendNotification); range.setTooltip ("Range the pedal covers."); range.onDragEnd = [this] { const bool inv = b.from > b.to; b.from = (float) (inv ? range.getMaxValue() : range.getMinValue()); b.to = (float) (inv ? range.getMinValue() : range.getMaxValue()); o.change (b); }; }
        }
        void paint (Graphics& g) override { g.setColour (col::line); g.drawHorizontalLine (getHeight() - 1, 0, (float) getWidth()); g.setColour (col::text); g.setFont (fonts::bold (15)); g.drawText (MidiControl::targetName (b.target), 6, 0, 250, getHeight(), Justification::centredLeft); g.setColour (col::dim); g.setFont (fonts::body (14.5f)); g.drawText (MidiControl::messageName (b), 262, 0, 180, getHeight(), Justification::centredLeft); }
        void resized() override { auto r = getLocalBounds().reduced (0, 4); del.setBounds (r.removeFromRight (78)); r.removeFromRight (10); mode.setBounds (r.removeFromRight (120)); r.removeFromRight (12); range.setBounds (r.withLeft (450)); }
    };
    VXProcessor& p; ComboBox device; Label deviceL, monitor, hint; TextButton add { "Assign a control..." }; ToggleButton pc { "Program Change selects presets" }; Viewport view; Component body; OwnedArray<Row> rows; int seen = -1; StringArray names; int poll = 0;
    explicit MidiPageC (VXProcessor& q) : Page ("MIDI foot controller"), p (q)
    {
        for (Component* c : std::initializer_list<Component*> { &device, &deviceL, &monitor, &hint, &add, &pc, &view }) addAndMakeVisible (c); view.setViewedComponent (&body, false); view.setScrollBarsShown (true, false);
        deviceL.setText ("Controller", dontSendNotification); deviceL.setFont (fonts::label (16)); deviceL.setColour (Label::textColourId, col::dim); for (auto* l : { &monitor, &hint }) { l->setFont (fonts::body (14.5f)); l->setColour (Label::textColourId, col::dim); } monitor.setJustificationType (Justification::centredRight);
        pc.setToggleState (p.midi.programSelects, dontSendNotification); pc.setTooltip ("Program 1 loads the first preset, and so on. If you have favorites, only those are used."); pc.onClick = [this] { p.midi.programSelects = pc.getToggleState(); ++p.midi.version; }; add.onClick = [this] { if (p.midi.learning() >= 0) p.midi.cancelLearn(); else menu(); };
        device.onChange = [this] { const int i = device.getSelectedId(); if (i == 1) p.midi.setDevice ({}); else if (i > 1) p.midi.setDevice (names[i - 2]); }; device.setTooltip ("Leave this on the host if your DAW sends MIDI to the plugin. Pick the controller here if it doesn't."); refreshDevices();
    }
    ~MidiPageC() override { p.midi.cancelLearn(); }
    void change (MidiControl::Binding b) { auto v = p.midi.bindings(); for (auto& x : v) if (x.target == b.target) x = b; const int before = p.midi.version; p.midi.setBindings (std::move (v)); seen = before + 1; }
    void menu()
    {
        PopupMenu m; const auto pick = [this] (int t) { return [safe = SafePointer<MidiPageC> (this), t] { if (safe) safe->p.midi.learn (t); }; }; for (int a = MidiControl::nextPreset; a < MidiControl::lastAction; ++a) m.addItem (MidiControl::targetName (a), pick (a)); m.addSeparator(); m.addItem ("Whammy pedal", pick (vx::pitch_wham)); m.addSeparator();
        String mod; PopupMenu sub; for (int i = 0; i < vx::kNumParams; ++i) { const String k (vx::kParams[i].module); if (k != mod) { if (mod.isNotEmpty()) m.addSubMenu (mod, sub); sub = {}; mod = k; } sub.addItem (String (vx::kParams[i].name) + (k == vx::kParams[i].name ? " on/off" : ""), pick (i)); } m.addSubMenu (mod, sub); m.showMenuAsync (PopupMenu::Options().withTargetComponent (&add));
    }
    void refreshDevices()
    {
        StringArray n; for (auto& d : MidiInput::getAvailableDevices()) n.addIfNotAlreadyThere (d.name); if (p.midi.device().isNotEmpty()) n.addIfNotAlreadyThere (p.midi.device()); if (n == names && device.getNumItems() > 0) return; names = n;
        device.clear (dontSendNotification); device.addItem (standalone() ? "All connected controllers" : "From the host (DAW)", 1); if (! standalone()) for (int i = 0; i < n.size(); ++i) device.addItem (n[i], i + 2); device.setSelectedId (p.midi.device().isEmpty() || standalone() ? 1 : names.indexOf (p.midi.device()) + 2, dontSendNotification);
    }
    static bool standalone() { return JUCEApplicationBase::isStandaloneApp(); }
    void tick() override
    {
        if (++poll % 45 == 0) refreshDevices(); const bool l = p.midi.learning() >= 0; add.setButtonText (l ? "Cancel" : "Assign a control..."); add.setToggleState (l, dontSendNotification); monitor.setText ("Last message: " + p.midi.lastMessage(), dontSendNotification);
        hint.setText (l ? "Move the pedal or press the switch for " + MidiControl::targetName (p.midi.learning()) + "." : p.midi.device().isNotEmpty() && ! p.midi.deviceOpen() && ! standalone() ? "The controller isn't connected, or another program is using it." : rows.isEmpty() ? "Nothing assigned yet. You can also right-click any knob, switch or module." : String(), dontSendNotification); hint.setColour (Label::textColourId, l ? col::ember : col::dim);
        if (seen != p.midi.version) { seen = p.midi.version; rows.clear(); for (auto& b : p.midi.bindings()) body.addAndMakeVisible (rows.add (new Row (*this, b))); layout(); }
    }
    void layout() { const int w = view.getWidth() - 14; body.setSize (w, rows.size() * 40); for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * 40, w, 40); }
    void resized() override { auto r = content(); auto t = r.removeFromTop (52); auto d = t.removeFromLeft (300); deviceL.setBounds (d.removeFromTop (22)); device.setBounds (d); t.removeFromLeft (24); pc.setBounds (t.removeFromLeft (280).removeFromBottom (30)); monitor.setBounds (t.removeFromBottom (30)); r.removeFromTop (14); auto b = r.removeFromBottom (36); add.setBounds (b.removeFromLeft (180)); b.removeFromLeft (16); hint.setBounds (b); r.removeFromBottom (12); view.setBounds (r); layout(); }
};
struct SettingsPageC : Page
{
    VXProcessor& p; Choice quality, source; Switch lim; ToggleButton tips { "Show tooltips" }; TextButton audio { "Audio device..." }, folder { "Open preset folder" }; Label info; ComboBox size; Label sizeL; juce::AudioProcessorEditor& win;
    SettingsPageC (VXProcessor& q, juce::AudioProcessorEditor& w, std::function<void (bool)> onTips) : Page ("Settings"), p (q), quality (q, vx::quality), source (q, vx::in_source), lim (q, vx::out_limit), win (w)
    {
        for (Component* c : std::initializer_list<Component*> { &quality, &source, &lim, &tips, &folder, &info, &size, &sizeL }) addAndMakeVisible (c); tips.setToggleState (p.apvts.state.getProperty ("tips", true), dontSendNotification); tips.onClick = [this, onTips] { p.apvts.state.setProperty ("tips", tips.getToggleState(), nullptr); if (onTips) onTips (tips.getToggleState()); };
        sizeL.setText ("Window size", dontSendNotification); sizeL.setFont (fonts::label (16)); sizeL.setColour (Label::textColourId, col::dim); size.addItemList ({ "75%", "100%", "125%", "150%", "200%" }, 1); size.setTextWhenNothingSelected (String (roundToInt (100.0 * w.getWidth() / VXEditor::W)) + "%"); size.onChange = [this] { const double k = size.getText().getDoubleValue() / 100; auto s = SafePointer<juce::AudioProcessorEditor> (&win); MessageManager::callAsync ([s, k] { if (s) s->setSize (roundToInt (VXEditor::W * k), roundToInt (VXEditor::H * k)); }); };
        folder.onClick = [this] { p.presets.presetFolder().createDirectory(); p.presets.presetFolder().revealToUser(); };
       #if JucePlugin_Build_Standalone
        if (StandalonePluginHolder::getInstance() != nullptr) { addAndMakeVisible (audio); audio.onClick = [] { if (auto* h = StandalonePluginHolder::getInstance()) h->showAudioSettingsDialog(); }; }
       #endif
        info.setFont (fonts::body (15)); info.setColour (Label::textColourId, col::dim); info.setJustificationType (Justification::topLeft);
    }
    void tick() override { const double sr = p.getSampleRate(); info.setText ("VXAmp " + String (JucePlugin_VersionString) + "\nSample rate  " + (sr > 0 ? String (sr / 1000, 1) + " kHz" : String ("not running")) + "\nDelay reported to the host  " + String (p.getLatencySamples()) + " samples" + (sr > 0 ? " (" + String (1000 * p.getLatencySamples() / sr, 1) + " ms)" : String()) + "\n\nBounces always use 16x oversampling.", dontSendNotification); }
    void resized() override { auto r = content(); auto l = r.removeFromLeft (300); quality.setBounds (l.removeFromTop (58)); l.removeFromTop (10); source.setBounds (l.removeFromTop (58)); l.removeFromTop (10); sizeL.setBounds (l.removeFromTop (22)); size.setBounds (l.removeFromTop (30)); l.removeFromTop (20); lim.setBounds (l.removeFromTop (30)); l.removeFromTop (8); tips.setBounds (l.removeFromTop (30)); l.removeFromTop (20); folder.setBounds (l.removeFromTop (34)); l.removeFromTop (8); audio.setBounds (l.removeFromTop (34)); r.removeFromLeft (60); info.setBounds (r.removeFromTop (260)); }
};
//==============================================================================
struct GravewakePageC : Page
{
    GravewakeView view; explicit GravewakePageC (VXProcessor& p) : Page ("Gravewake"), view (p, true) { addAndMakeVisible (view); }
    Rectangle<int> box() const override { return getLocalBounds().reduced (22, 6); }
    void resized() override { done.setBounds (box().reduced (20, 13).removeFromTop (34).removeFromRight (90)); view.setBounds (box().reduced (20, 13)); view.toBack(); }
    void tick() override { view.tick(); }
};
RigView::RigView (VXProcessor& pr, juce::AudioProcessorEditor& w) : proc (pr), window (w)
{
    for (auto* n : { "Input", "DI Match", "Auto Input" }) addAndMakeVisible (tiles.add (new Tile (*this, n)));
    for (auto m : proc.engine.getOrder()) addAndMakeVisible (tiles.add (new Tile (*this, vx::kModuleNames[m])));
    addAndMakeVisible (tiles.add (new Tile (*this, "Output")));
    face = std::make_unique<AmpFace> (proc); addAndMakeVisible (*face);
    inMeter = std::make_unique<Meter> ("IN", &proc.engine.inPeak, nullptr); outMeter = std::make_unique<Meter> ("OUT", &proc.engine.outPeakL, &proc.engine.outPeakR); addAndMakeVisible (*inMeter); addAndMakeVisible (*outMeter); inMeter->setTooltip ("Level into the gate, after the automatic input gain. Click to clear the clip warning."); outMeter->setTooltip ("Output level, left and right.");
    addAndMakeVisible (fav); for (auto* x : { &prev, &next, &preset, &save, &a, &b, &copy, &cleanse, &tuner, &metro, &midiB, &riff, &settings }) addAndMakeVisible (x);
    prev.onClick = [this] { step (-1); }; next.onClick = [this] { step (1); }; preset.onClick = [this] { open (openPage == presetPage ? none : presetPage); }; save.onClick = [this] { open (presetPage); };
    fav.onClick = [this] { if (proc.presets.find (proc.presetName)) proc.presets.toggleFavorite (proc.presetName); }; fav.setTooltip ("Add the current preset to your favorites."); fav.setTitle ("Favorite"); prev.setTitle ("Previous preset"); next.setTitle ("Next preset");
    a.onClick = [this] { proc.selectAB (0); }; b.onClick = [this] { proc.selectAB (1); }; copy.onClick = [this] { proc.copyAB(); }; a.setTooltip ("Two sounds to compare. Each side keeps its own settings."); b.setTooltip (a.getTooltip()); copy.setTooltip ("Copies the sound you hear to the other side.");
    cleanse.setClickingTogglesState (true); cleanse.setTooltip ("Switches Low Dirt and Thicken off with one press, and back again."); cleanseAtt = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, "cleanse", cleanse);
    midiB.onClick = [this] { open (openPage == midiPage ? none : midiPage); }; midiB.setTooltip ("Foot controllers: footswitches, expression pedals and preset changes.");
    metro.onClick = [this] { open (openPage == metroPage ? none : metroPage); }; metro.setTooltip ("Click track: tempo, beats, sound and volume.");
    tuner.onClick = [this] { open (openPage == tunerPage ? none : tunerPage); }; settings.onClick = [this] { open (openPage == settingsPage ? none : settingsPage); }; riff.setTooltip ("Plays a built-in low-tuned riff through the rig instead of your guitar."); riff.onClick = [this] { proc.engine.playRiff (! proc.engine.riffPlaying()); };
    setSize (VXEditor::W, VXEditor::H); select ("Gate"); if (*proc.apvts.getRawParameterValue ("tuner_on") > 0.5f) open (tunerPage); tick(); startTimerHz (30);
}
RigView::~RigView() { proc.engine.playRiff (false); }
void RigView::select (const String& m) { if (m == "Amplifier") return; current = m; panel = std::make_unique<Panel> (*this, m); addAndMakeVisible (*panel); if (overlay) overlay->toFront (false); resized(); panel->tick(); for (auto* t : tiles) t->repaint(); }
Rectangle<int> RigView::slot (int i) const { const auto c = Rectangle<float> (18, 62, (float) getWidth() - 36, 84); const float w = c.getWidth() / (float) tiles.size(); return Rectangle<float> (c.getX() + w * (float) i, c.getY(), w, c.getHeight()).toNearestInt().reduced (1, 0); }
void RigView::dragTile (Tile& t, int x)
{
    dragging = true; const int from = tiles.indexOf (&t), last = tiles.size() - 2; int to = kFixedStart; for (int i = kFixedStart; i <= last; ++i) if (std::abs (slot (i).getX() - x) < std::abs (slot (to).getX() - x)) to = i;
    if (to != from) { tiles.move (from, to); for (int i = 0; i < tiles.size(); ++i) if (tiles[i] != &t) Desktop::getInstance().getAnimator().animateComponent (tiles[i], slot (i), 1.0f, 120, false, 1, 0); }
    t.setTopLeftPosition (jlimit (slot (kFixedStart).getX(), slot (last).getX(), x), slot (0).getY() - 4);
}
void RigView::dropTile()
{
    vx::ChainOrder o {}; for (int i = 0; i < vx::kNumModules; ++i) o[(size_t) i] = (unsigned char) moduleOf (tiles[i + kFixedStart]->name);
    proc.engine.setOrder (o); proc.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true)); dragging = false; layoutChain (true);
}
void RigView::moveModule (const String& m, int to)
{ for (int i = 0; i < tiles.size(); ++i) if (tiles[i]->name == m && moduleOf (m) >= 0) { tiles.move (i, kFixedStart + jlimit (0, vx::kNumModules - 1, to)); dropTile(); return; } }
void RigView::resetOrder() { proc.engine.setOrder (vx::defaultOrder()); proc.updateHostDisplay (AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true)); layoutChain (true); }
void RigView::layoutChain (bool glide) // follows presets, A/B and sessions as well as dragging
{
    const auto o = proc.engine.getOrder(); for (int i = 0; i < vx::kNumModules; ++i) for (int k = i + kFixedStart; k < tiles.size() - 1; ++k) if (moduleOf (tiles[k]->name) == o[(size_t) i]) { tiles.move (k, i + kFixedStart); break; }
    shownOrder = o; auto& an = Desktop::getInstance().getAnimator(); for (int i = 0; i < tiles.size(); ++i) if (glide) an.animateComponent (tiles[i], slot (i), 1.0f, 120, false, 1, 0); else { an.cancelAnimation (tiles[i], false); tiles[i]->setBounds (slot (i)); }
}
void RigView::step (int d) { proc.stepPreset (d); if (openPage == presetPage) open (presetPage); }
void RigView::open (Page pg, VXProcessor::Slot s, int unit)
{
    const auto tune = [this] (bool on) { auto* q = proc.apvts.getParameter ("tuner_on"); if ((q->getValue() > 0.5f) != on) { q->beginChangeGesture(); q->setValueNotifyingHost (on ? 1.0f : 0.0f); q->endChangeGesture(); } };
    overlay.reset(); openPage = pg; tune (pg == tunerPage); if (pg == none) { repaint(); return; }
    std::unique_ptr<::Page> o; if (pg == presetPage) o = std::make_unique<PresetPageC> (proc, false); else if (pg == irPage) o = std::make_unique<IRPageC> (proc, s); else if (pg == namPage) o = std::make_unique<NamPageC> (proc, unit); else if (pg == metroPage) o = std::make_unique<MetroPageC> (proc); else if (pg == gravewakePage) o = std::make_unique<GravewakePageC> (proc); else if (pg == midiPage) o = std::make_unique<MidiPageC> (proc); else if (pg == tunerPage) o = std::make_unique<TunerPageC> (proc); else o = std::make_unique<SettingsPageC> (proc, window, tooltipsChanged);
    const SafePointer<RigView> self (this); o->onClose = [self] { MessageManager::callAsync ([self] { if (self) self->close(); }); }; o->tick(); overlay = std::move (o); addAndMakeVisible (*overlay); resized();
}
void RigView::close() { open (none); }
void RigView::tick()
{
   #if JucePlugin_Build_Standalone
    if (auto* h = StandalonePluginHolder::getInstance(); h != nullptr && ++midiScan % 60 == 1) // the app listens to every controller that is plugged in
        for (auto& d : MidiInput::getAvailableDevices()) if (! h->deviceManager.isMidiInputDeviceEnabled (d.identifier)) h->deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
   #endif
    face->heat += 0.25f * (jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (jmax (proc.engine.outPeakL.load(), proc.engine.outPeakR.load()), -60.0f) + 40) / 36) - face->heat); face->repaint (0, 0, face->getWidth(), 84);
    if (! dragging && shownOrder != proc.engine.getOrder()) layoutChain();
    inMeter->tick (proc.engine.inClip.exchange (false)); outMeter->tick (false); if (panel) panel->tick(); if (overlay) static_cast<::Page*> (overlay.get())->tick(); for (auto* t : tiles) { const bool l = t->on() && ! t->cleansed(); if (l != t->lit) { t->lit = l; t->repaint(); if (t->name == "Amplifier") face->repaint(); } }
    const auto n = proc.presetName + (proc.isModified() ? " *" : ""); if (preset.getButtonText() != n) preset.setButtonText (n); fav.setToggleState (proc.presets.isFavorite (proc.presetName), dontSendNotification); a.setToggleState (proc.currentAB() == 0, dontSendNotification); b.setToggleState (proc.currentAB() == 1, dontSendNotification); copy.setButtonText (proc.currentAB() == 0 ? "A > B" : "B > A"); tuner.setToggleState (openPage == tunerPage, dontSendNotification); settings.setToggleState (openPage == settingsPage, dontSendNotification); midiB.setToggleState (openPage == midiPage || proc.midi.learning() >= 0, dontSendNotification); metro.setToggleState (openPage == metroPage || *proc.apvts.getRawParameterValue ("met_on") > 0.5f, dontSendNotification); riff.setToggleState (proc.engine.riffPlaying(), dontSendNotification);
    const bool want = *proc.apvts.getRawParameterValue ("tuner_on") > 0.5f; if (want && openPage != tunerPage) open (tunerPage); else if (! want && openPage == tunerPage) close(); // host automation
}
void RigView::paint (Graphics& g)
{
    g.fillAll (col::bg); g.setColour (col::text); g.setFont (fonts::label (32)); g.drawText ("VXAMP", 20, 8, 110, 40, Justification::centredLeft); g.setColour (col::line); g.drawHorizontalLine (107, 60, (float) getWidth() - 60);
}
void RigView::paintOverChildren (Graphics& g) { if (! dropHint) return; g.setColour (col::bg.withAlpha (0.8f)); g.fillAll(); g.setColour (col::ember); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (20), 10, 2); g.setColour (col::text); g.setFont (fonts::label (34)); g.drawText (current == "Parallel Amp" ? "Drop to load into the parallel cabinet" : "Drop to load into the cabinet", getLocalBounds(), Justification::centred); }
void RigView::resized()
{
    auto r = getLocalBounds(); auto top = r.removeFromTop (58).reduced (0, 12).withTrimmedLeft (136).withTrimmedRight (20); const auto put = [&] (Component& c, int w, int gap) { c.setBounds (top.removeFromLeft (w)); top.removeFromLeft (gap); };
    put (prev, 32, 4); put (preset, 212, 4); put (next, 32, 8); put (fav, 34, 4); put (save, 56, 14); put (a, 34, 2); put (b, 34, 4); put (copy, 60, 10); settings.setBounds (top.removeFromRight (76)); top.removeFromRight (6); riff.setBounds (top.removeFromRight (78)); top.removeFromRight (6); midiB.setBounds (top.removeFromRight (50)); top.removeFromRight (6); metro.setBounds (top.removeFromRight (92)); top.removeFromRight (6); tuner.setBounds (top.removeFromRight (62)); top.removeFromRight (6); cleanse.setBounds (top.removeFromRight (74));
    const auto below = r; r.removeFromTop (92); if (! dragging) layoutChain();
    r.removeFromTop (6); r.removeFromBottom (16); inMeter->setBounds (r.removeFromLeft (62)); outMeter->setBounds (r.removeFromRight (62)); face->setBounds (r.removeFromTop (278)); r.removeFromTop (12); if (panel) panel->setBounds (r); if (overlay) overlay->setBounds (below);
}
//==============================================================================
VXEditor::VXEditor (VXProcessor& p) : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&look); LookAndFeel::setDefaultLookAndFeel (&look); rig = std::make_unique<RigView> (p, *this); addAndMakeVisible (*rig);
    const auto tip = [this] (bool on) { tips = on ? std::make_unique<TooltipWindow> (this, 600) : nullptr; if (tips) tips->setLookAndFeel (&look); }; rig->tooltipsChanged = tip; tip (p.apvts.state.getProperty ("tips", true));
    const double k = jlimit (0.5, 2.0, (double) p.apvts.state.getProperty ("scale", 1.0)); // read first: setting the limits already resizes
    setResizable (true, true); setResizeLimits (W / 2, H / 2, W * 2, H * 2); getConstrainer()->setFixedAspectRatio ((double) W / H); setSize (roundToInt (W * k), roundToInt (H * k));
}
VXEditor::~VXEditor() { tips = nullptr; rig = nullptr; setLookAndFeel (nullptr); LookAndFeel::setDefaultLookAndFeel (nullptr); }
void VXEditor::paint (Graphics& g) { g.fillAll (col::bg); }
void VXEditor::resized() { if (! rig) return; const float k = jmin ((float) getWidth() / W, (float) getHeight() / H); rig->setBounds (0, 0, W, H); rig->setTransform (AffineTransform::scale (k).translated (((float) getWidth() - W * k) / 2, ((float) getHeight() - H * k) / 2)); proc.apvts.state.setProperty ("scale", k, nullptr); }
static bool isAudio (const String& f) { return File (f).hasFileExtension ("wav;aif;aiff;flac"); }
bool VXEditor::isInterestedInFileDrag (const StringArray& f) { return f.size() == 1 && (isAudio (f[0]) || File (f[0]).hasFileExtension ("vxpreset;nam")); }
void VXEditor::fileDragEnter (const StringArray& f, int, int) { rig->setDropHint (isAudio (f[0])); }
void VXEditor::fileDragExit (const StringArray&) { rig->setDropHint (false); }
void VXEditor::filesDropped (const StringArray& f, int, int)
{
    rig->setDropHint (false); if (isAudio (f[0])) { const bool par = rig->selected() == "Parallel Amp"; proc.loadIR (par ? VXProcessor::parCab : VXProcessor::mainCab, f[0]); if (! par) rig->select ("Cabinet"); }
    else if (File (f[0]).hasFileExtension ("nam")) { const auto at = rig->selected(); const int u = at == "Parallel Amp" ? 3 : at == "NAM 2" ? 1 : at == "NAM 3" ? 2 : 0; if (proc.loadNam (u, f[0]).isEmpty()) { proc.apvts.getParameter (VXProcessor::namSwitch (u))->setValueNotifyingHost (1); if (u == 3) proc.apvts.getParameter ("par_on")->setValueNotifyingHost (1); } if (u == 0) rig->select ("NAM"); }
    else if (proc.presets.importFile (File (f[0])).isEmpty()) rig->open (RigView::presetPage);
}
AudioProcessorEditor* VXProcessor::createEditor() { return new VXEditor (*this); }
