#include "Presets.h"
#include "Processor.h"

namespace
{
struct Factory { const char* name; const char* category; const char* info; const char* cab; const char* par; const char* values; const char* order = nullptr; };
const Factory kFactory[] = {
#include "FactoryPresets.inc"
};
}

juce::File PresetLibrary::defaultRoot()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support/VXAmp");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("VXAmp");
   #endif
}
juce::ValueTree PresetLibrary::baseSound()
{
    juce::ValueTree t ("Sound");
    for (int p = 0; p < vx::kNumParams; ++p) if (VXProcessor::isPresetParam (p)) t.setProperty (vx::kParams[p].id, vx::kParams[p].def, nullptr);
    t.setProperty ("cab", "factory:Monolith 4x12", nullptr); t.setProperty ("parcab", "factory:Vulture 2x12", nullptr); for (int u = 0; u < VXProcessor::kNams; ++u) t.setProperty (VXProcessor::namKey (u), "", nullptr); t.setProperty ("order", VXProcessor::orderText (vx::defaultOrder()), nullptr); t.setProperty ("gwname", "", nullptr);
    return t;
}
PresetLibrary::PresetLibrary (juce::File r) : root (std::move (r)) { favorites.addLines (root.getChildFile ("favorites.txt").loadFileAsString()); favorites.removeEmptyStrings(); refresh(); }

void PresetLibrary::refresh()
{
    list.clear();
    for (auto& f : kFactory)
    {
        Preset p; p.name = f.name; p.category = f.category; p.info = f.info; p.factory = true; p.sound = baseSound();
        p.sound.setProperty ("cab", "factory:" + juce::String (f.cab), nullptr); p.sound.setProperty ("parcab", "factory:" + juce::String (f.par), nullptr);
        for (auto& kv : juce::StringArray::fromTokens (f.values, " ", "")) if (kv.isNotEmpty()) { jassert (p.sound.hasProperty (kv.upToFirstOccurrenceOf ("=", false, false))); p.sound.setProperty (kv.upToFirstOccurrenceOf ("=", false, false), kv.fromFirstOccurrenceOf ("=", false, false).getDoubleValue(), nullptr); }
        if (f.order != nullptr) p.sound.setProperty ("order", VXProcessor::orderText (VXProcessor::orderFrom (f.order)), nullptr);
        list.push_back (std::move (p));
    }
    for (auto& f : presetFolder().findChildFiles (juce::File::findFiles, true, "*.vxpreset")) { Preset p; if (read (f, p)) list.push_back (std::move (p)); }
}
bool PresetLibrary::read (const juce::File& f, Preset& p)
{
    const auto xml = juce::parseXML (f); if (xml == nullptr || ! xml->hasTagName ("VXAmpPreset")) return false;
    const auto t = juce::ValueTree::fromXml (*xml); p.name = t["name"].toString().trim(); p.category = t["category"]; p.info = t["info"]; p.file = f; p.factory = false; p.sound = baseSound();
    const auto s = t.getChildWithName ("Sound"); if (! s.isValid() || p.name.isEmpty()) return false;
    for (int i = 0; i < p.sound.getNumProperties(); ++i) { const auto n = p.sound.getPropertyName (i); if (s.hasProperty (n)) p.sound.setProperty (n, s[n], nullptr); } // unknown entries are ignored, missing ones keep defaults
    return true;
}
const Preset* PresetLibrary::find (const juce::String& n) const { for (auto it = list.rbegin(); it != list.rend(); ++it) if (it->name == n) return &*it; return nullptr; }
juce::StringArray PresetLibrary::categories() const { juce::StringArray c; for (auto& p : list) c.addIfNotAlreadyThere (p.category.isEmpty() ? "Uncategorised" : p.category); return c; }
std::vector<const Preset*> PresetLibrary::filter (const juce::String& cat, const juce::String& text) const
{
    std::vector<const Preset*> r; const auto words = juce::StringArray::fromTokens (text.toLowerCase(), " ", "");
    for (auto& p : list)
    {
        if (! (cat == "All" || cat.isEmpty() || (cat == "Favorites" && isFavorite (p.name)) || (cat == "User" && ! p.factory) || p.category == cat)) continue;
        const auto hay = (p.name + " " + p.category + " " + p.info).toLowerCase(); bool ok = true; for (auto& w : words) ok &= hay.contains (w); if (ok) r.push_back (&p);
    }
    return r;
}
static juce::String writePreset (const juce::File& f, const juce::String& name, const juce::String& cat, const juce::String& info, const juce::ValueTree& sound)
{
    juce::ValueTree t ("VXAmpPreset"); t.setProperty ("format", 1, nullptr); t.setProperty ("name", name, nullptr); t.setProperty ("category", cat, nullptr); t.setProperty ("info", info, nullptr); t.appendChild (sound.createCopy(), nullptr);
    if (! f.getParentDirectory().createDirectory()) return "Can't create " + f.getParentDirectory().getFullPathName();
    const auto xml = t.createXml(); return xml != nullptr && xml->writeTo (f) ? juce::String() : "Can't write " + f.getFullPathName();
}
juce::String PresetLibrary::save (const juce::String& name, const juce::String& cat, const juce::ValueTree& sound)
{
    const auto n = name.trim(); if (n.isEmpty()) return "Give the preset a name.";
    for (auto& p : list) if (p.factory && p.name == n) return "That name belongs to a factory preset. Choose another.";
    juce::File target = presetFolder().getChildFile (juce::File::createLegalFileName (n) + ".vxpreset"); for (auto& p : list) if (! p.factory && p.name == n) target = p.file;
    const auto e = writePreset (target, n, cat, {}, sound); if (e.isEmpty()) refresh(); return e;
}
juce::String PresetLibrary::importFile (const juce::File& f)
{
    Preset p; if (! read (f, p)) return f.getFileName() + " is not a VXAmp preset.";
    juce::String n = p.name; for (int i = 2; find (n) != nullptr; ++i) n = p.name + " " + juce::String (i);
    return save (n, p.category, p.sound);
}
juce::String PresetLibrary::exportFile (const Preset& p, const juce::File& f) { return writePreset (f.withFileExtension ("vxpreset"), p.name, p.category, p.info, p.sound); }
bool PresetLibrary::remove (const Preset& p) { if (p.factory) return false; const bool ok = p.file.moveToTrash() || p.file.deleteFile(); refresh(); return ok; }
void PresetLibrary::toggleFavorite (const juce::String& n) { if (favorites.contains (n)) favorites.removeString (n); else favorites.add (n); root.createDirectory(); root.getChildFile ("favorites.txt").replaceWithText (favorites.joinIntoString ("\n")); }
