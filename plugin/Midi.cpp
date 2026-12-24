#include "Midi.h"
using namespace juce;

static uint32_t packed (int kind, int ch, int num, int val) { return 0x80000000u | (uint32_t) kind << 24 | (uint32_t) ch << 16 | (uint32_t) num << 8 | (uint32_t) val; }
String MidiControl::targetName (int t)
{
    if (t >= nextPreset) { static const char* n[] { "Next preset", "Previous preset", "Switch A/B", "Tap tempo" }; return n[jlimit (0, 3, t - nextPreset)]; }
    const auto& p = vx::kParams[jlimit (0, vx::kNumParams - 1, t)]; const String m (p.module), n (p.name); return m == n || m == "Global" ? n + (m == n ? " on/off" : "") : m + ": " + n;
}
String MidiControl::messageName (const Binding& b)
{ const String ch = b.channel ? ", channel " + String (b.channel) : String(); return (b.kind == cc ? "CC " + String (b.number) : b.kind == note ? "Note " + MidiMessage::getMidiNoteName (b.number, true, true, 3) : "Program " + String (b.number + 1)) + ch; }
bool MidiControl::isSwitch (int t) { return t >= nextPreset || vx::kParams[t].kind != vx::Kind::Float; }

MidiControl::MidiControl (AudioProcessorValueTreeState& s) : state (s)
{ for (int i = 0; i < vx::kNumParams; ++i) { raw[(size_t) i] = s.getRawParameterValue (vx::kParams[i].id); params[(size_t) i] = s.getParameter (vx::kParams[i].id); live[(size_t) i] = -1e9f; dirty[(size_t) i] = false; } setBindings ({}); }
MidiControl::~MidiControl() { if (input) input->stop(); }

void MidiControl::handle (const MidiMessage& m)
{
    int kind, num, val; if (m.isController()) { kind = cc; num = m.getControllerNumber(); val = m.getControllerValue(); } else if (m.isNoteOnOrOff()) { kind = note; num = m.getNoteNumber(); val = m.isNoteOn() ? jmax (1, (int) m.getVelocity()) : 0; } else if (m.isProgramChange()) { kind = program; num = m.getProgramChangeNumber(); val = 127; } else return;
    if (kind == cc && num >= 120) return; // channel mode messages
    const int ch = m.getChannel(); last = packed (kind, ch, num, val); ++activity;
    if (learnFor >= 0 && (val > 0 || kind == cc)) { uint32_t none = 0; learned.compare_exchange_strong (none, packed (kind, ch, num, val)); return; }
    const size_t id = (size_t) ((ch - 1) * 128 + num); const bool on = val >= 64 || (kind == note && val > 0); bool press = kind == program, release = false; if (kind == cc) { const bool was = down[id].exchange (on); press = on && ! was; release = ! on && was; } else if (kind == note) { press = on; release = ! on; }
    bool used = false; for (auto& b : *table.load (std::memory_order_acquire)) if (b.kind == kind && b.number == num && (b.channel == 0 || b.channel == ch)) { apply (b, kind == note ? (on ? 127 : 0) : val, press, release); used = true; }
    if (kind == program && ! used && programSelects) programRequest = num;
}
void MidiControl::apply (const Binding& b, int value, bool press, bool release)
{
    if (b.target >= nextPreset) { if (press) ++actions[(size_t) (b.target - nextPreset)]; return; }
    const size_t t = (size_t) b.target; const auto& p = vx::kParams[t]; const int mode = b.mode != automatic ? b.mode : isSwitch (b.target) ? toggle : b.kind == cc ? pedal : toggle;
    auto* q = params[t]; const float now = q->convertTo0to1 (valueOf (b.target, raw[t]->load())); float v;
    if (mode == pedal) v = b.from + (b.to - b.from) * (float) value / 127.0f;
    else if (mode == momentary) { if (! press && ! release) return; v = press ? b.to : b.from; }
    else
    {
        if (! press) return;
        if (p.kind == vx::Kind::Choice) { const float n = p.max > 0 ? p.max : (float) (q->getNumSteps() - 1), idx = q->convertFrom0to1 (now); v = q->convertTo0to1 (idx + 1 > n ? 0.0f : std::round (idx) + 1); }
        else v = std::abs (now - b.to) < std::abs (now - b.from) ? b.from : b.to; // flips between the two ends
    }
    live[t] = q->convertFrom0to1 (jlimit (0.0f, 1.0f, v)); dirty[t] = true;
}
void MidiControl::flush()
{
    for (size_t t = 0; t < vx::kNumParams; ++t)
    {
        const float v = live[t].load(); if (v < -1e8f) continue;
        if (dirty[t].exchange (false)) { params[t]->beginChangeGesture(); params[t]->setValueNotifyingHost (params[t]->convertTo0to1 (v)); params[t]->endChangeGesture(); }
        else { float x = v; live[t].compare_exchange_strong (x, -1e9f); } // the host has it now
    }
    if (const auto l = learned.exchange (0); l != 0 && learnFor >= 0)
    {
        Binding b; b.kind = (int) (l >> 24 & 0x7f); b.channel = (int) (l >> 16 & 0xff); b.number = (int) (l >> 8 & 0xff); b.target = learnFor; learnFor = -1; auto v = bindings(); v.erase (std::remove_if (v.begin(), v.end(), [&] (const Binding& o) { return o.target == b.target; }), v.end()); v.push_back (b); setBindings (std::move (v));
    }
}
void MidiControl::setBindings (std::vector<Binding> v) { tables.push_back (std::make_unique<std::vector<Binding>> (std::move (v))); table.store (tables.back().get(), std::memory_order_release); ++version; }
void MidiControl::remove (int target) { auto v = bindings(); v.erase (std::remove_if (v.begin(), v.end(), [&] (const Binding& o) { return o.target == target; }), v.end()); setBindings (std::move (v)); }
const MidiControl::Binding* MidiControl::find (int target) const { for (auto& b : *table.load()) if (b.target == target) return &b; return nullptr; }
String MidiControl::lastMessage() const
{ const uint32_t l = last; if (l == 0) return "Nothing received yet"; Binding b; b.kind = (int) (l >> 24 & 0x7f); b.channel = (int) (l >> 16 & 0xff); b.number = (int) (l >> 8 & 0xff); return messageName (b) + (b.kind == program ? String() : ", value " + String ((int) (l & 0xff))); }

ValueTree MidiControl::save() const
{
    ValueTree t ("Midi"); t.setProperty ("device", wanted, nullptr); t.setProperty ("programs", programSelects, nullptr);
    for (auto& b : *table.load()) { ValueTree c ("Map"); c.setProperty ("target", b.target >= nextPreset ? "action" + String (b.target - nextPreset) : String (vx::kParams[b.target].id), nullptr); c.setProperty ("kind", b.kind, nullptr); c.setProperty ("channel", b.channel, nullptr); c.setProperty ("number", b.number, nullptr); c.setProperty ("mode", b.mode, nullptr); c.setProperty ("from", b.from, nullptr); c.setProperty ("to", b.to, nullptr); t.appendChild (c, nullptr); }
    return t;
}
void MidiControl::restore (const ValueTree& t)
{
    if (! t.hasType ("Midi")) return; std::vector<Binding> v;
    for (const auto& c : t)
    {
        Binding b; b.target = -1; const auto n = c["target"].toString(); if (n.startsWith ("action")) { const int a = n.substring (6).getIntValue(); if (a >= 0 && a < lastAction - nextPreset) b.target = nextPreset + a; } else for (int i = 0; i < vx::kNumParams; ++i) if (n == vx::kParams[i].id) b.target = i;
        if (b.target < 0) continue; b.kind = jlimit (0, 2, (int) c["kind"]); b.channel = jlimit (0, 16, (int) c["channel"]); b.number = jlimit (0, 127, (int) c["number"]); b.mode = jlimit (0, kModes - 1, (int) c["mode"]); b.from = jlimit (0.0f, 1.0f, (float) c["from"]); b.to = jlimit (0.0f, 1.0f, (float) c.getProperty ("to", 1.0)); v.push_back (b);
    }
    programSelects = t.getProperty ("programs", true); setBindings (std::move (v)); setDevice (t["device"].toString());
}
void MidiControl::setDevice (const String& n) { if (n == wanted && (n.isEmpty() || input)) return; if (input) input->stop(); input = nullptr; wanted = n; checkDevice(); ++version; }
void MidiControl::checkDevice() // also reconnects a controller that was unplugged
{
    if (wanted.isEmpty()) return; const MidiDeviceInfo* found = nullptr; const auto all = MidiInput::getAvailableDevices(); for (auto& d : all) if (d.name == wanted) found = &d;
    if (found == nullptr) { if (input) { input->stop(); input = nullptr; ++version; } return; }
    if (input == nullptr) { input = MidiInput::openDevice (found->identifier, this); if (input) input->start(); ++version; }
}
