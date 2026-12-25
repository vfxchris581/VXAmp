#include "GravewakeBank.h"
#include <BinaryData.h>
using namespace juce;

bool GravewakeBank::read (const var& v, Item& out)
{
    const auto* o = v["params"].getDynamicObject(); out.name = v["name"].toString().substring (0, 80); out.category = v["category"].toString(); if (o == nullptr || out.name.isEmpty()) return false;
    out.values.clear();
    for (int p = vx::kGwFirst; p < vx::kNumParams; ++p)
    {
        if (! GravewakeBank::belongs (p)) continue; const auto& i = vx::kParams[p]; const int g = vx::gravewakeIndex (p); float x = i.def; const Identifier key (String (i.id).substring (3));
        if (o->hasProperty (key))
        {
            const var q = o->getProperty (key); if (i.kind == vx::Kind::Choice && q.isString()) { for (int c = 0; c < gw::numChoices (g); ++c) if (q.toString() == String (gw::choiceName (g, c))) x = (float) c; }
            else if (const float f = (float) (double) q; std::isfinite (f)) x = f;
        }
        const auto& d = gw::paramDef (g); out.values.emplace_back (p, jlimit (d.min, d.max, x));
    }
    return true;
}
GravewakeBank::GravewakeBank() { const auto v = JSON::parse (String::fromUTF8 (BinaryData::gravewake_presets_json, BinaryData::gravewake_presets_jsonSize)); if (auto* a = v["presets"].getArray()) for (auto& e : *a) { Item i; if (read (e, i)) bank.push_back (std::move (i)); } }
File GravewakeBank::userFolder()
{
   #if JUCE_MAC
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Application Support/Gravewake/Presets");
   #else
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Gravewake/Presets");
   #endif
}
std::vector<GravewakeBank::Item> GravewakeBank::user() const { std::vector<Item> r; for (auto& f : userFolder().findChildFiles (File::findFiles, true, "*.gwpreset")) { Item i; if (f.getSize() < 1 << 20 && read (JSON::parse (f), i)) r.push_back (std::move (i)); } return r; }
