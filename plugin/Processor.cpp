#include "Processor.h"

using namespace vx;

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout (std::shared_ptr<std::atomic<int>> gwType)
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (auto& p : kParams)
    {
        const int index = (int) (&p - kParams); const juce::ParameterID id (p.id, index >= rvb_type ? 2 : 1);  const juce::String mod (p.module), nm (p.name), full = mod == nm || mod == "Global" ? nm : mod + " " + nm;
        if (p.kind == Kind::Toggle) l.add (std::make_unique<juce::AudioParameterBool> (id, full, p.def > 0.5f));
        else if (p.kind == Kind::Choice) l.add (std::make_unique<juce::AudioParameterChoice> (id, full, juce::StringArray::fromTokens (p.choices, "|", ""), (int) p.def));
        else if (isGravewake (index))
        {
            juce::NormalisableRange<float> r (p.min, p.max); r.setSkewForCentre (p.centre); const int g = gravewakeIndex (index);
            l.add (std::make_unique<juce::AudioParameterFloat> (id, full, r, p.def, juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([g, gwType] (float v, int) { return juce::String (gw::formatParam (*gwType, g, v)); })
                .withValueFromStringFunction ([g, gwType, d = p.def] (const juce::String& s) { float v = d; gw::parseParam (*gwType, g, s.toStdString(), v); return v; })));
        }
        else
        {
            const bool step = juce::String (p.unit) == "st" || juce::String (p.id) == "sht_steps" || juce::String (p.id) == "sht_rep"; juce::NormalisableRange<float> r (p.min, p.max, step ? 1.0f : 0.0f); if (! step) r.setSkewForCentre (p.centre);
            const juce::String u (p.unit); const int dec = step ? 0 : u == "x" ? 2 : u == "Hz" && p.max <= 20 ? (p.min < 1 ? 2 : 1) : p.max - p.min > 500 ? 0 : p.max - p.min > 90 && u != "dB" ? 0 : u == "ms" && p.max <= 2 ? 2 : 1;
            l.add (std::make_unique<juce::AudioParameterFloat> (id, full, r, p.def, juce::AudioParameterFloatAttributes().withLabel (u)
                .withStringFromValueFunction ([dec] (float v, int) { return dec == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, dec); })
                .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue(); })));
        }
    }
    return l;
}
bool VXProcessor::isPresetParam (int p) // these belong to the player's setup, not to a sound
{ for (int q : { (int) in_gain, (int) in_source, (int) quality, (int) tuner_on, (int) tuner_mute, (int) tuner_ref, (int) di_on, (int) di_profile, (int) di_amount, (int) di_smooth, (int) ai_on, (int) ai_target, (int) ai_detect, (int) ai_protect, (int) out_limit, (int) cleanse, (int) tuner_view, (int) met_on, (int) met_bpm, (int) met_sync, (int) met_beats, (int) met_sub, (int) met_sound, (int) met_accent, (int) met_vol, (int) gw_freeze, (int) gw_infinite, (int) gw_spill, (int) gw_spill_time }) if (p == q) return false; return true; }

VXProcessor::VXProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Params", makeLayout (gravewakeType))
{
    for (int i = 0; i < kNumParams; ++i) raw[(size_t) i] = apvts.getRawParameterValue (kParams[i].id);
    if (auto* p = presets.find ("Current")) loadPreset (*p);
    slots[0] = getSound(); slots[1] = getSound();
    if (const auto x = juce::parseXML (midiFile())) midi.restore (juce::ValueTree::fromXml (*x)); // a new instance starts with your pedalboard already set up
    midiSaved = midi.version; startTimerHz (30);
}
VXProcessor::~VXProcessor() { stopTimer(); }

bool VXProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto in = b.getMainInputChannelSet(), out = b.getMainOutputChannelSet(); const auto m = juce::AudioChannelSet::mono(), s = juce::AudioChannelSet::stereo();
    return (in == m || in == s) && (out == s || (out == m && in == m));
}
void VXProcessor::prepareToPlay (double sr, int block)
{
    const juce::ScopedLock l (prepareLock); rate = sr; scratch.assign ((size_t) std::max (block, 8192), 0.0f);
    for (int i = 0; i < kNumParams; ++i) engine.set (i, raw[(size_t) i]->load());
    engine.offline = isNonRealtime(); preparedQuality = (int) raw[quality]->load(); engine.prepare (sr);
    rebuildIR (mainCab); rebuildIR (parCab); for (int u = 0; u < kNams; ++u) rebuildNam (u);
    updateTempo(); setLatencySamples (engine.latency());
}
void VXProcessor::reprepare() { if (rate <= 0) return; suspendProcessing (true); { const juce::ScopedLock cb (getCallbackLock()); prepareToPlay (rate, getBlockSize()); } suspendProcessing (false); }

void VXProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& messages)
{
    const juce::ScopedNoDenormals nd; for (const auto m : messages) midi.handle (m.getMessage()); const int n = b.getNumSamples(), ch = getTotalNumOutputChannels(); if (n == 0 || rate <= 0) return;
    for (int i = 0; i < kNumParams; ++i) engine.set (i, midi.valueOf (i, raw[(size_t) i]->load (std::memory_order_relaxed)));
    updateTempo();
    const float* inL = b.getReadPointer (0); const float* inR = getTotalNumInputChannels() > 1 ? b.getReadPointer (1) : nullptr;
    if (ch > 1) { engine.process (inL, inR, b.getWritePointer (0), b.getWritePointer (1), n); for (int c = 2; c < b.getNumChannels(); ++c) b.clear (c, 0, n); return; }
    for (int at = 0; at < n;) // mono output
    {
        const int k = std::min (n - at, (int) scratch.size()); float* o = b.getWritePointer (0) + at; engine.process (inL + at, nullptr, o, scratch.data(), k);
        for (int i = 0; i < k; ++i) o[i] = 0.5f * (o[i] + scratch[(size_t) i]);
        at += k;
    }
}
void VXProcessor::updateTempo()
{
    double tempo = 0, quarter = 0; bool playing = false;
    if (auto* h = getPlayHead()) if (const auto pos = h->getPosition()) { if (const auto b = pos->getBpm(); b.hasValue() && *b > 10 && *b < 1000) tempo = *b; if (const auto q = pos->getPpqPosition(); q.hasValue()) { quarter = *q; playing = pos->getIsPlaying() && tempo > 0; } }
    engine.setTransport (tempo, playing, quarter);
}
void VXProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&)
{ if (getTotalNumInputChannels() == 1 && getTotalNumOutputChannels() == 2) b.copyFrom (1, 0, b, 0, 0, b.getNumSamples()); }

void VXProcessor::stepPreset (int d)
{ const auto l = presets.filter ("All", {}); if (l.empty()) return; int i = d > 0 ? -1 : 0; for (size_t k = 0; k < l.size(); ++k) if (l[k]->name == presetName) i = (int) k; const int n = (int) l.size(); loadPreset (*l[(size_t) (((i + d) % n + n) % n)]); }
void VXProcessor::loadGravewake (const GravewakeBank::Item& i)
{
    engine.gravewake.beginChange(); gravewakeType->store ((int) i.values.front().second);
    for (auto [p, x] : i.values) { auto* q = apvts.getParameter (kParams[p].id); const float v = q->convertTo0to1 (x); if (std::abs (v - q->getValue()) > 1e-6f) { q->beginChangeGesture(); q->setValueNotifyingHost (v); q->endChangeGesture(); } }
    engine.gravewake.endChange(); gravewakeName = i.name;
}
void VXProcessor::stepGravewake (int d)
{ const auto& l = gravewakeBank->factory(); if (l.empty()) return; const int n = (int) l.size(); int i = d > 0 ? -1 : 0; for (int k = 0; k < n; ++k) if (l[(size_t) k].name == gravewakeName) i = k; loadGravewake (l[(size_t) (((i + d) % n + n) % n)]); }
void VXProcessor::tapTempo()
{
    const double t = juce::Time::getMillisecondCounterHiRes(); if (! taps.empty() && t - taps.back() > 2500) taps.clear(); taps.push_back (t); if (taps.size() > 8) taps.erase (taps.begin());
    if (taps.size() >= 3) { auto* q = apvts.getParameter ("met_bpm"); q->setValueNotifyingHost (q->convertTo0to1 ((float) juce::jlimit (30.0, 300.0, 60000.0 * (double) (taps.size() - 1) / (taps.back() - taps.front())))); }
}
void VXProcessor::saveMidiSetup() { const auto f = midiFile(); f.getParentDirectory().createDirectory(); if (const auto x = midi.save().createXml()) x->writeTo (f); midiSaved = midi.version; }
void VXProcessor::timerCallback()
{
    gravewakeType->store ((int) raw[gw_engine]->load()); midi.flush(); for (int k = midi.takeAction (MidiControl::nextPreset); k > 0; --k) stepPreset (1); for (int k = midi.takeAction (MidiControl::prevPreset); k > 0; --k) stepPreset (-1); if (midi.takeAction (MidiControl::abSwitch) & 1) selectAB (1 - ab); if (midi.takeAction (MidiControl::tapTempo) > 0) tapTempo();
    if (const int p = midi.takeProgram(); p >= 0) { const auto fav = presets.filter ("Favorites", {}); const auto l = fav.empty() ? presets.filter ("All", {}) : fav; if (p < (int) l.size()) loadPreset (*l[(size_t) p]); }
    if (midi.learning() < 0 && midi.version != midiSaved) saveMidiSetup(); if (++tick % 60 == 0) midi.checkDevice();
    engine.mainCab.collect(); engine.sideCab.collect(); engine.parCab.collect(); for (auto& n : engine.namSlots) n.collect();
    if (rate > 0 && (int) raw[quality]->load() != preparedQuality) reprepare(); // offline rendering is picked up in prepareToPlay, never mid-bounce
    updateLatency();
}
void VXProcessor::updateLatency()
{
    for (int i : { (int) pitch_on, (int) pitch_tune, (int) pitch_oct, (int) par_on, (int) par_align, (int) nam_on, (int) nam_mode, (int) nam2_on, (int) nam2_mode, (int) nam3_on, (int) nam3_mode, (int) pnam_on, (int) flt_on }) engine.set (i, raw[(size_t) i]->load());
    if (rate > 0 && engine.latency() != getLatencySamples()) setLatencySamples (engine.latency());
}

juce::String VXProcessor::loadIR (Slot s, const juce::String& source)
{
    Impulse ir; juce::String error;
    if (source.startsWith ("factory:"))
    {
        const auto name = source.fromFirstOccurrenceOf ("factory:", false, false); const CabSpec* spec = nullptr; for (auto& c : factoryCabs()) if (name == c.name) spec = &c;
        if (spec == nullptr) error = "There is no factory cabinet called " + name + "."; else ir = makeFactoryCab (*spec);
    }
    else
    {
        const juce::File f (source); juce::AudioFormatManager fm; fm.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> r (juce::File::isAbsolutePath (source) && f.existsAsFile() ? fm.createReaderFor (f) : nullptr);
        if (! f.existsAsFile()) error = f.getFileName() + " was not found.";
        else if (r == nullptr || r->lengthInSamples < 8 || r->sampleRate < 8000) error = f.getFileName() + " is not a readable audio file.";
        else if (r->lengthInSamples > r->sampleRate * 10) error = f.getFileName() + " is longer than 10 seconds, so it isn't an impulse response.";
        else
        {
            const int n = (int) r->lengthInSamples, ch = std::min (2, (int) r->numChannels); juce::AudioBuffer<float> b (ch, n); r->read (&b, 0, n, 0, true, ch > 1);
            if (b.getMagnitude (0, n) < 1e-6f) error = f.getFileName() + " is silent.";
            ir.fs = r->sampleRate; ir.l.assign (b.getReadPointer (0), b.getReadPointer (0) + n); if (ch > 1 && b.getMagnitude (1, 0, n) > 1e-6f) ir.r.assign (b.getReadPointer (1), b.getReadPointer (1) + n);
        }
    }
    {
        const juce::ScopedLock l (irLock); irs[s].error = error;
        if (error.isNotEmpty()) { ++irVersion; if (irs[s].original.l.empty()) { irs[s].source = "factory:" + juce::String (factoryCabs()[0].name); irs[s].original = makeFactoryCab (factoryCabs()[0]); } else return error; }
        else { irs[s].source = source; irs[s].original = std::move (ir); }
    }
    rebuildIR (s); return error;
}
void VXProcessor::rebuildIR (Slot s)
{
    const juce::ScopedLock l (irLock); if (irs[s].original.l.empty()) return;
    irs[s].ready = conditionImpulse (irs[s].original, rate > 0 ? rate : 48000.0); if (s == mainCab) engine.giveCab (irs[s].ready); else engine.parCab.give (std::make_unique<Convolver> (irs[s].ready)); ++irVersion;
}
juce::String VXProcessor::loadNam (int unit, const juce::String& path)
{
    const juce::ScopedLock l (irLock); auto& u = nams[(size_t) unit]; juce::String e; vx::NamFile f;
    if (! juce::File::isAbsolutePath (path)) e = "That isn't a file.";
    else
    {
       #if JUCE_WINDOWS
        const std::filesystem::path p (path.toWideCharPointer());
       #else
        const std::filesystem::path p (path.toStdString());
       #endif
        e = juce::String::fromUTF8 (f.load (p).c_str());
        if (e.isEmpty() && f.make (rate > 0 ? rate : 48000.0) == nullptr) e = juce::File (path).getFileName() + " can't be run.";
    }
    u.error = e; ++irVersion; if (e.isNotEmpty()) return e;
    u.file = std::move (f); u.source = path; rebuildNam (unit); return {};
}
void VXProcessor::rebuildNam (int unit) { const juce::ScopedLock l (irLock); if (auto c = nams[(size_t) unit].file.make (rate > 0 ? rate : 48000.0)) engine.namSlots[(size_t) unit].give (std::move (c)); }
juce::String VXProcessor::irName (Slot s) const { const auto n = irSource (s); return n.startsWith ("factory:") ? n.substring (8) : juce::File::isAbsolutePath (n) ? juce::File (n).getFileNameWithoutExtension() : n; }

juce::String VXProcessor::orderText (const ChainOrder& o) { juce::StringArray a; for (auto m : o) a.add (kModuleNames[m]); return a.joinIntoString ("|"); }
ChainOrder VXProcessor::orderFrom (const juce::String& t)
{
    std::vector<int> o; for (auto& n : juce::StringArray::fromTokens (t, "|", "")) for (int m = 0; m < kNumModules; ++m) if (n == kModuleNames[m] && std::find (o.begin(), o.end(), m) == o.end()) o.push_back (m);
    for (int m = 0; m < kNumModules; ++m) if (std::find (o.begin(), o.end(), m) == o.end()) // a module the file doesn't know goes behind its usual neighbour
    { const auto before = m == 0 ? o.end() : std::find (o.begin(), o.end(), m - 1); o.insert (before == o.end() ? o.begin() : before + 1, m); }
    ChainOrder r {}; for (int i = 0; i < kNumModules; ++i) r[(size_t) i] = (unsigned char) o[(size_t) i]; return r;
}
juce::ValueTree VXProcessor::getSound() const
{
    juce::ValueTree t ("Sound"); for (int p = 0; p < kNumParams; ++p) if (isPresetParam (p)) t.setProperty (kParams[p].id, raw[(size_t) p]->load(), nullptr);
    t.setProperty ("cab", irSource (mainCab), nullptr); t.setProperty ("parcab", irSource (parCab), nullptr); for (int u = 0; u < kNams; ++u) t.setProperty (namKey (u), namPath (u), nullptr);
    t.setProperty ("gwname", gravewakeName, nullptr); t.setProperty ("order", orderText (engine.getOrder()), nullptr); return t;
}
void VXProcessor::setSound (const juce::ValueTree& t)
{
    if (t.hasProperty ("order")) engine.setOrder (orderFrom (t["order"].toString()));
    engine.gravewake.beginChange(); if (t.hasProperty ("gwname")) gravewakeName = t["gwname"].toString();
    for (int p = 0; p < kNumParams; ++p) if (isPresetParam (p) && t.hasProperty (kParams[p].id))
    { auto* q = apvts.getParameter (kParams[p].id); const float v = q->convertTo0to1 ((float) t[kParams[p].id]); if (std::abs (v - q->getValue()) > 1e-6f) q->setValueNotifyingHost (v); }
    gravewakeType->store ((int) raw[gw_engine]->load()); engine.gravewake.endChange();
    for (auto [s, k] : { std::pair { mainCab, "cab" }, std::pair { parCab, "parcab" } }) if (t.hasProperty (k) && t[k].toString() != irSource (s)) loadIR (s, t[k].toString());
    for (int u = 0; u < kNams; ++u) if (const auto n = t[namKey (u)].toString(); n.isNotEmpty() && n != namPath (u)) loadNam (u, n); // presets without a capture leave the loaded one in place
}
void VXProcessor::loadPreset (const Preset& p) { const auto s = p.sound.createCopy(); const auto n = p.name; setSound (s); presetName = n; markClean(); }
void VXProcessor::markClean() { clean = getSound(); }
bool VXProcessor::isModified() const
{
    const auto now = getSound(); if (! clean.isValid()) return false; static const auto base = PresetLibrary::baseSound(); // settings an older version didn't know count as their defaults
    for (int i = 0; i < now.getNumProperties(); ++i) { const auto n = now.getPropertyName (i); bool skip = false; for (int u = 0; u < kNams; ++u) skip |= n.toString() == namKey (u) && ! ((double) now[juce::Identifier (namSwitch (u))] > 0.5);
        if (skip) continue;
         if (n.toString() == "order" && ! clean.hasProperty (n) ? engine.getOrder() != defaultOrder() : [&] { const auto& was = clean.hasProperty (n) ? clean[n] : base[n]; return now[n].isString() ? now[n].toString() != was.toString() : std::abs ((double) now[n] - (double) was) > 1e-3; }()) return true; }
    return false;
}
void VXProcessor::selectAB (int n) { if (n == ab) return; slots[(size_t) ab] = getSound(); ab = n; setSound (slots[(size_t) n]); }
void VXProcessor::copyAB() { slots[(size_t) (1 - ab)] = getSound(); }

void VXProcessor::getStateInformation (juce::MemoryBlock& m)
{
    juce::ValueTree t ("VXAmpState"); t.setProperty ("version", 1, nullptr); t.setProperty ("preset", presetName, nullptr); t.setProperty ("ab", ab, nullptr); t.setProperty ("gwname", gravewakeName, nullptr); t.setProperty ("autoGain", engine.autoGainDb(), nullptr);
    t.setProperty ("cab", irSource (mainCab), nullptr); t.setProperty ("parcab", irSource (parCab), nullptr); for (int u = 0; u < kNams; ++u) t.setProperty (namKey (u), namPath (u), nullptr); t.setProperty ("order", orderText (engine.getOrder()), nullptr);
    if (engine.match.progress() >= 1) { juce::StringArray a; for (float v : engine.match.measured()) a.add (juce::String (v, 3)); t.setProperty ("diMatch", a.joinIntoString (" "), nullptr); }
    for (auto* k : { "scale", "tips" }) if (apvts.state.hasProperty (k)) t.setProperty (k, apvts.state[k], nullptr);
    juce::ValueTree p ("Values"); for (int i = 0; i < kNumParams; ++i) p.setProperty (kParams[i].id, raw[(size_t) i]->load(), nullptr); t.appendChild (p, nullptr);
    t.appendChild (midi.save(), nullptr);
    juce::ValueTree o ("Other"); o.appendChild (slots[(size_t) (1 - ab)].createCopy(), nullptr); t.appendChild (o, nullptr);
    if (clean.isValid()) { juce::ValueTree c ("Clean"); c.appendChild (clean.createCopy(), nullptr); t.appendChild (c, nullptr); }
    if (const auto x = t.createXml()) copyXmlToBinary (*x, m);
}
void VXProcessor::setStateInformation (const void* d, int n)
{
    const auto x = getXmlFromBinary (d, n); if (x == nullptr) return; const auto t = juce::ValueTree::fromXml (*x); if (! t.hasType ("VXAmpState")) return;
    engine.setOrder (orderFrom (t["order"].toString())); // sessions from before 0.7 have none and get the standard order
    midi.restore (t.getChildWithName ("Midi")); midiSaved = midi.version;
    gravewakeName = t["gwname"].toString(); engine.gravewake.beginChange(); const auto v = t.getChildWithName ("Values"); for (int i = 0; i < kNumParams; ++i) if (v.hasProperty (kParams[i].id)) { auto* q = apvts.getParameter (kParams[i].id); q->setValueNotifyingHost (q->convertTo0to1 ((float) v[kParams[i].id])); } else if (i >= rvb_type) { auto* q = apvts.getParameter (kParams[i].id); q->setValueNotifyingHost (q->getDefaultValue()); } // sessions from before 0.8
    gravewakeType->store ((int) raw[gw_engine]->load()); engine.gravewake.endChange();
    for (auto [s, k] : { std::pair { mainCab, "cab" }, std::pair { parCab, "parcab" } }) if (t.hasProperty (k)) loadIR (s, t[k].toString());
    for (int u = 0; u < kNams; ++u) if (const auto n = t[namKey (u)].toString(); n.isNotEmpty()) loadNam (u, n);
    for (auto* k : { "scale", "tips" }) if (t.hasProperty (k)) apvts.state.setProperty (k, k[0] == 's' ? juce::var ((double) t[k]) : juce::var ((bool) t[k]), nullptr);
    ab = juce::jlimit (0, 1, (int) t["ab"]); if (const auto o = t.getChildWithName ("Other").getChild (0); o.isValid()) slots[(size_t) (1 - ab)] = o.createCopy(); slots[(size_t) ab] = getSound();
    if (const auto c = t.getChildWithName ("Clean").getChild (0); c.isValid()) clean = c.createCopy(); presetName = t["preset"].toString(); engine.recallAutoGain ((float) (double) t["autoGain"]);
    const auto a = juce::StringArray::fromTokens (t["diMatch"].toString(), " ", ""); if (a.size() == DIMatch::kBands) { float m[DIMatch::kBands]; for (int i = 0; i < DIMatch::kBands; ++i) m[i] = a[i].getFloatValue(); engine.match.setMeasured (m, true); }
    updateLatency();
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VXProcessor(); }
