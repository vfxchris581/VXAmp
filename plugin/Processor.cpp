#include "Processor.h"

using namespace vx;

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (auto& p : kParams)
    {
        const juce::ParameterID id (p.id, 1);  const juce::String mod (p.module), nm (p.name), full = mod == nm || mod == "Global" ? nm : mod + " " + nm;
        if (p.kind == Kind::Toggle) l.add (std::make_unique<juce::AudioParameterBool> (id, full, p.def > 0.5f));
        else if (p.kind == Kind::Choice) l.add (std::make_unique<juce::AudioParameterChoice> (id, full, juce::StringArray::fromTokens (p.choices, "|", ""), (int) p.def));
        else
        {
            const bool step = juce::String (p.unit) == "st"; juce::NormalisableRange<float> r (p.min, p.max, step ? 1.0f : 0.0f); if (! step) r.setSkewForCentre (p.centre);
            const juce::String u (p.unit); const int dec = step ? 0 : u == "x" ? 2 : u == "Hz" && p.max <= 20 ? (p.min < 1 ? 2 : 1) : p.max - p.min > 500 ? 0 : p.max - p.min > 90 && u != "dB" ? 0 : u == "ms" && p.max <= 2 ? 2 : 1;
            l.add (std::make_unique<juce::AudioParameterFloat> (id, full, r, p.def, juce::AudioParameterFloatAttributes().withLabel (u)
                .withStringFromValueFunction ([dec] (float v, int) { return dec == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, dec); })
                .withValueFromStringFunction ([] (const juce::String& s) { return s.getFloatValue(); })));
        }
    }
    return l;
}
bool VXProcessor::isPresetParam (int p) // these belong to the player's setup, not to a sound
{ for (int q : { (int) in_gain, (int) in_source, (int) quality, (int) tuner_on, (int) tuner_mute, (int) tuner_ref, (int) di_on, (int) di_profile, (int) di_amount, (int) di_smooth, (int) ai_on, (int) ai_target, (int) ai_detect, (int) ai_protect, (int) out_limit, (int) cleanse, (int) tuner_view, (int) met_on, (int) met_bpm, (int) met_sync, (int) met_beats, (int) met_sub, (int) met_sound, (int) met_accent, (int) met_vol }) if (p == q) return false; return true; }

VXProcessor::VXProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Params", makeLayout())
{
    for (int i = 0; i < kNumParams; ++i) raw[(size_t) i] = apvts.getRawParameterValue (kParams[i].id);
    if (auto* p = presets.find ("Current")) loadPreset (*p);
    slots[0] = getSound(); slots[1] = getSound(); startTimerHz (10);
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
    rebuildIR (mainCab); rebuildIR (parCab); rebuildNam (0); rebuildNam (1); updateTempo(); setLatencySamples (engine.latency());
}
void VXProcessor::reprepare() { if (rate <= 0) return; suspendProcessing (true); { const juce::ScopedLock cb (getCallbackLock()); prepareToPlay (rate, getBlockSize()); } suspendProcessing (false); }

void VXProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals nd; const int n = b.getNumSamples(), ch = getTotalNumOutputChannels(); if (n == 0 || rate <= 0) return;
    for (int i = 0; i < kNumParams; ++i) engine.set (i, raw[(size_t) i]->load (std::memory_order_relaxed));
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

void VXProcessor::timerCallback()
{
    engine.mainCab.collect(); engine.parCab.collect(); engine.namSlot.collect(); engine.nam2Slot.collect();
    if (rate > 0 && (int) raw[quality]->load() != preparedQuality) reprepare(); // offline rendering is picked up in prepareToPlay, never mid-bounce
    updateLatency();
}
void VXProcessor::updateLatency()
{
    for (int i : { (int) pitch_on, (int) pitch_tune, (int) pitch_oct, (int) par_on, (int) par_align, (int) nam_on, (int) nam_mode, (int) nam2_on, (int) nam2_mode, (int) dual_on, (int) flt_on }) engine.set (i, raw[(size_t) i]->load());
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
    irs[s].ready = conditionImpulse (irs[s].original, rate > 0 ? rate : 48000.0); (s == mainCab ? engine.mainCab : engine.parCab).give (std::make_unique<Convolver> (irs[s].ready)); ++irVersion;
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
void VXProcessor::rebuildNam (int unit) { const juce::ScopedLock l (irLock); if (auto c = nams[(size_t) unit].file.make (rate > 0 ? rate : 48000.0)) (unit ? engine.nam2Slot : engine.namSlot).give (std::move (c)); }
juce::String VXProcessor::orderText (const ChainOrder& o) { juce::StringArray a; for (auto m : o) a.add (kModuleNames[m]); return a.joinIntoString (","); }
bool VXProcessor::readOrder (const juce::String& t, ChainOrder& o)
{
    const auto a = juce::StringArray::fromTokens (t, ",", ""); if (a.size() != kNumModules) return false;
    for (int i = 0; i < kNumModules; ++i) { o[(size_t) i] = 255; for (int m = 0; m < kNumModules; ++m) if (a[i].trim() == kModuleNames[m]) o[(size_t) i] = (unsigned char) m; } return isValidOrder (o);
}
juce::String VXProcessor::irName (Slot s) const { const auto n = irSource (s); return n.startsWith ("factory:") ? n.substring (8) : juce::File::isAbsolutePath (n) ? juce::File (n).getFileNameWithoutExtension() : n; }

juce::ValueTree VXProcessor::getSound() const
{
    juce::ValueTree t ("Sound"); for (int p = 0; p < kNumParams; ++p) if (isPresetParam (p)) t.setProperty (kParams[p].id, raw[(size_t) p]->load(), nullptr);
    t.setProperty ("cab", irSource (mainCab), nullptr); t.setProperty ("parcab", irSource (parCab), nullptr); t.setProperty ("nam", namPath (0), nullptr); t.setProperty ("nam2", namPath (1), nullptr); t.setProperty ("chain", orderText (engine.getOrder()), nullptr); return t;
}
void VXProcessor::setSound (const juce::ValueTree& t)
{
    for (int p = 0; p < kNumParams; ++p) if (isPresetParam (p) && t.hasProperty (kParams[p].id))
    { auto* q = apvts.getParameter (kParams[p].id); const float v = q->convertTo0to1 ((float) t[kParams[p].id]); if (std::abs (v - q->getValue()) > 1e-6f) q->setValueNotifyingHost (v); }
    for (auto [s, k] : { std::pair { mainCab, "cab" }, std::pair { parCab, "parcab" } }) if (t.hasProperty (k) && t[k].toString() != irSource (s)) loadIR (s, t[k].toString());
    for (int u : { 0, 1 }) if (const auto n = t[u ? "nam2" : "nam"].toString(); n.isNotEmpty() && n != namPath (u)) loadNam (u, n); // presets without a capture leave the loaded one in place
    if (ChainOrder o; readOrder (t["chain"].toString(), o)) engine.setOrder (o);
}
void VXProcessor::loadPreset (const Preset& p) { const auto s = p.sound.createCopy(); const auto n = p.name; setSound (s); presetName = n; markClean(); }
void VXProcessor::markClean() { clean = getSound(); }
bool VXProcessor::isModified() const
{
    const auto now = getSound(); if (! clean.isValid()) return false;
    for (int i = 0; i < now.getNumProperties(); ++i) { const auto n = now.getPropertyName (i); if ((n.toString() == "nam" && ! ((double) now["nam_on"] > 0.5)) || (n.toString() == "nam2" && ! ((double) now["nam2_on"] > 0.5))) continue; if (now[n].isString() ? now[n] != clean[n] : std::abs ((double) now[n] - (double) clean[n]) > 1e-3) return true; }
    return false;
}
void VXProcessor::selectAB (int n) { if (n == ab) return; slots[(size_t) ab] = getSound(); ab = n; setSound (slots[(size_t) n]); }
void VXProcessor::copyAB() { slots[(size_t) (1 - ab)] = getSound(); }

void VXProcessor::getStateInformation (juce::MemoryBlock& m)
{
    juce::ValueTree t ("VXAmpState"); t.setProperty ("version", 1, nullptr); t.setProperty ("preset", presetName, nullptr); t.setProperty ("ab", ab, nullptr); t.setProperty ("autoGain", engine.autoGainDb(), nullptr);
    t.setProperty ("cab", irSource (mainCab), nullptr); t.setProperty ("parcab", irSource (parCab), nullptr); t.setProperty ("nam", namPath (0), nullptr); t.setProperty ("nam2", namPath (1), nullptr); t.setProperty ("chain", orderText (engine.getOrder()), nullptr);
    if (engine.match.progress() >= 1) { juce::StringArray a; for (float v : engine.match.measured()) a.add (juce::String (v, 3)); t.setProperty ("diMatch", a.joinIntoString (" "), nullptr); }
    for (auto* k : { "scale", "tips" }) if (apvts.state.hasProperty (k)) t.setProperty (k, apvts.state[k], nullptr);
    juce::ValueTree p ("Values"); for (int i = 0; i < kNumParams; ++i) p.setProperty (kParams[i].id, raw[(size_t) i]->load(), nullptr); t.appendChild (p, nullptr);
    juce::ValueTree o ("Other"); o.appendChild (slots[(size_t) (1 - ab)].createCopy(), nullptr); t.appendChild (o, nullptr);
    if (clean.isValid()) { juce::ValueTree c ("Clean"); c.appendChild (clean.createCopy(), nullptr); t.appendChild (c, nullptr); }
    if (const auto x = t.createXml()) copyXmlToBinary (*x, m);
}
void VXProcessor::setStateInformation (const void* d, int n)
{
    const auto x = getXmlFromBinary (d, n); if (x == nullptr) return; const auto t = juce::ValueTree::fromXml (*x); if (! t.hasType ("VXAmpState")) return;
    const auto v = t.getChildWithName ("Values"); for (int i = 0; i < kNumParams; ++i) if (v.hasProperty (kParams[i].id)) { auto* q = apvts.getParameter (kParams[i].id); q->setValueNotifyingHost (q->convertTo0to1 ((float) v[kParams[i].id])); }
    for (auto [s, k] : { std::pair { mainCab, "cab" }, std::pair { parCab, "parcab" } }) if (t.hasProperty (k)) loadIR (s, t[k].toString());
    for (int u : { 0, 1 }) if (const auto n = t[u ? "nam2" : "nam"].toString(); n.isNotEmpty()) loadNam (u, n);
    if (ChainOrder o; readOrder (t["chain"].toString(), o)) engine.setOrder (o);
    for (auto* k : { "scale", "tips" }) if (t.hasProperty (k)) apvts.state.setProperty (k, k[0] == 's' ? juce::var ((double) t[k]) : juce::var ((bool) t[k]), nullptr);
    ab = juce::jlimit (0, 1, (int) t["ab"]); if (const auto o = t.getChildWithName ("Other").getChild (0); o.isValid()) slots[(size_t) (1 - ab)] = o.createCopy(); slots[(size_t) ab] = getSound();
    if (const auto c = t.getChildWithName ("Clean").getChild (0); c.isValid()) clean = c.createCopy(); presetName = t["preset"].toString(); engine.recallAutoGain ((float) (double) t["autoGain"]);
    const auto a = juce::StringArray::fromTokens (t["diMatch"].toString(), " ", ""); if (a.size() == DIMatch::kBands) { float m[DIMatch::kBands]; for (int i = 0; i < DIMatch::kBands; ++i) m[i] = a[i].getFloatValue(); engine.match.setMeasured (m, true); }
    updateLatency();
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VXProcessor(); }
