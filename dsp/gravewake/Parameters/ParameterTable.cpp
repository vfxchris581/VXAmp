#include "ParameterTable.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace gw {

static const ParamDef kDefs[] = {
#define X(id,key,name,lo,hi,def,mid,unit,type,mask,sec,ch) { key, name, (float)(lo), (float)(hi), (float)(def), (float)(mid), unit, PType::type, (uint32_t)(mask), Section::sec, ch },
    GW_PARAMS (X)
#undef X
};

static const EngineInfo kEngines[kNumEngines] = {
 { "Room", "Image-source early field into a tight 16-line network",
   {"Decay",0.15f,6,true,"s",2}, {"Room Size",0,100,false,"%",0}, {"Absorption",0,100,false,"%",0}, true },
 { "Hall", "16-line network with diffusion inside every line",
   {"Decay",0.4f,60,true,"s",2}, {"Hall Size",0,100,false,"%",0}, {"Distance",0,100,false,"%",0}, true },
 { "Plate", "Four-segment allpass ring with bending-wave dispersion",
   {"Decay",0.3f,30,true,"s",2}, {"Plate Size",0,100,false,"%",0}, {"Metal",0,100,false,"%",0}, true },
 { "Spring", "Dispersive waveguide springs with a driven transducer",
   {"Decay",0.4f,8,true,"s",2}, {"Dwell",0,100,false,"%",0}, {"Tension",0,100,false,"%",0}, false },
 { "Swell", "Pick-triggered swell into two counter-rotating tanks",
   {"Decay",0.5f,60,true,"s",2}, {"Rise Time",0.05f,8,true,"s",2}, {"Sensitivity",0,100,false,"%",0}, true },
 { "Bloom", "Long recirculating diffusers that open into a tank",
   {"Decay",0.5f,60,true,"s",2}, {"Bloom Length",0,100,false,"%",0}, {"Feedback",0,100,false,"%",0}, true },
 { "Cloud", "Overlapping grains smeared through a deep network",
   {"Decay",1,60,true,"s",1}, {"Texture",30,500,true,"ms",0}, {"Haze",0,100,false,"%",0}, true },
 { "Chorale", "Vibrato voices and vocal formants feeding a hall",
   {"Decay",0.8f,60,true,"s",2}, {"Vowel",0,100,false,"%",0}, {"Resonance",0,100,false,"%",0}, true },
 { "Shimmer", "Correlation-aligned pitch voices regenerated in the tank",
   {"Decay",0.8f,60,true,"s",2}, {"Shimmer",0,100,false,"%",0}, {"Regeneration",0,100,false,"%",0}, true },
 { "Magneto", "Four-head tape loop with wow, flutter and saturation",
   {"Repeats",0,100,false,"%",0}, {"Tape Time",60,1500,true,"ms",0}, {"Diffusion",0,100,false,"%",0}, false },
 { "Nonlinear", "Velvet-noise convolution with drawn envelopes",
   {"Length",60,1200,true,"ms",0}, {"Contour",0,100,false,"%",0}, {"Diffusion",0,100,false,"%",0}, false },
 { "Reflections", "Up to 256 traced reflection paths around a head",
   {"Tail Decay",0.1f,4,true,"s",2}, {"Space Size",0,100,false,"%",0}, {"Distance",0,100,false,"%",0}, false },
};

const ParamDef& paramDef (int id) { return kDefs[id]; }
int paramIndex (const std::string& key) { for (int i = 0; i < kNumParams; ++i) if (key == kDefs[i].key) return i; return -1; }
const EngineInfo& engineInfo (int e) { return kEngines[std::clamp (e, 0, (int) kNumEngines - 1)]; }
const MacroDef* macroFor (int e, int p)
{
    auto& i = engineInfo (e);
    return p == P::Decay ? &i.decay : p == P::Param1 ? &i.p1 : p == P::Param2 ? &i.p2 : nullptr;
}
float macroValue (const MacroDef& m, float n)
{
    n = std::clamp (n, 0.0f, 1.0f);
    return m.log ? m.min * std::pow (m.max / m.min, n) : m.min + (m.max - m.min) * n;
}
float macroNorm (const MacroDef& m, float v)
{
    v = std::clamp (v, m.min, m.max);
    return m.log ? std::log (v / m.min) / std::log (m.max / m.min) : (v - m.min) / (m.max - m.min);
}
int numChoices (int p)
{
    std::string s = kDefs[p].choices;
    return s.empty() ? 0 : 1 + (int) std::count (s.begin(), s.end(), '|');
}
std::string choiceName (int p, int idx)
{
    std::string s = kDefs[p].choices; size_t a = 0;
    while (idx-- > 0) { a = s.find ('|', a); if (a == std::string::npos) return {}; ++a; }
    return s.substr (a, s.find ('|', a) - a);
}
std::string paramName (int e, int p) { if (auto* m = macroFor (e, p)) return m->name; return kDefs[p].name; }

static std::string num (float v, int dec, const char* unit)
{
    char b[64]; std::snprintf (b, sizeof b, "%.*f%s%s", dec, (double) v, *unit && *unit != '%' ? " " : "", unit); return b;
}
std::string formatParam (int e, int p, float v)
{
    auto& d = kDefs[p];
    if (d.type == PType::Bool) return v > 0.5f ? "On" : "Off";
    if (d.type == PType::Choice) return choiceName (p, (int) std::lround (v));
    if (auto* m = macroFor (e, p)) return num (macroValue (*m, v), m->decimals, m->unit);
    std::string u = d.unit;
    if (u == "Hz" && v >= 1000) return num (v / 1000, 1, "kHz");
    int dec = p == P::ChorVoices ? 0 : u == "%" || (u == "Hz" && d.max > 100) || (u == "ms" && v >= 100) || u == "deg" ? 0 : u == "ms" || u == "dB" || u == "ct" ? 1 : 2;
    return num (v, dec, d.unit);
}
bool parseParam (int e, int p, const std::string& t, float& out)
{
    auto& d = kDefs[p];
    if (d.type == PType::Bool) { out = (t == "On" || t == "on" || t == "1") ? 1.0f : 0.0f; return true; }
    if (d.type == PType::Choice)
    {
        for (int i = 0, n = numChoices (p); i < n; ++i) if (choiceName (p, i) == t) { out = (float) i; return true; }
        return false;
    }
    char* end = nullptr; float v = std::strtof (t.c_str(), &end);
    if (end == t.c_str()) return false;
    std::string rest (end); rest.erase (std::remove_if (rest.begin(), rest.end(), [] (unsigned char c) { return std::isspace (c); }), rest.end());
    std::transform (rest.begin(), rest.end(), rest.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
    auto* m = macroFor (e, p);
    std::string unit = m ? m->unit : d.unit;
    if (unit == "Hz" && (rest == "k" || rest == "khz")) v *= 1000;
    if (unit == "s" && rest == "ms") v *= 0.001f;
    if (unit == "ms" && rest == "s") v *= 1000;
    out = m ? macroNorm (*m, v) : std::clamp (v, d.min, d.max);
    return true;
}
} // namespace gw
