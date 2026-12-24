#pragma once
/** Post-cabinet effects. Delay, reverb, graphic EQ, delay line and filters (dsp/fx) come from the author's Nam KNoB project;
    Flutter extends that project's tape wow/flutter model and Chorus is built from its delay line and filters. */
#include "fx/PostFx.h"
#include "fx/StudioDelay.h"
#include "fx/StudioReverb.h"

namespace vx
{
/** Pitch flutter, wow and matching volume flutter on a stereo signal. */
class Flutter
{
    static constexpr double tau = 6.283185307179586;
    double fs = 48000, p1 = 0, p2 = 0, r = 0, rTarget = 0, rStep = 0, hum = 0, humT = 0; int left = 0; unsigned seed = 77; vfxa::fxdetail::DelayLine l, rr;
    double rnd() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 8388608.0 - 1.0; }
public:
    struct Set { double depth = 0, rate = 6.3, wow = 0, random = 0, volume = 0, blend = 1; };
    static constexpr double kBase = 0.0055; // seconds; the delay the movement swings around, reported to the host
    static int latency (double fs) { return (int) std::lround (kBase * fs); }
    void prepare (double sr) { fs = sr; for (auto* d : { &l, &rr }) d->prepare ((int) (0.02 * fs)); reset(); }
    void reset() { l.clear(); rr.clear(); p1 = p2 = r = rTarget = rStep = hum = humT = 0; left = 0; }
    void feed (double a, double b) { l.push (a); rr.push (b); } // keeps the line filled while off, so switching on is seamless
    void process (double& a, double& b, const Set& s)
    {
        feed (a, b);
        if (--left <= 0) { left = std::max (1, (int) (fs / (s.rate * 2.3))); rTarget = rnd(); rStep = (rTarget - r) / left; humT = rnd(); }
        r += rStep; hum += (humT - hum) * std::min (1.0, 6.0 / fs * s.rate);
        p1 += tau * s.rate * (1 + 0.45 * s.random * hum) / fs; if (p1 > tau) p1 -= tau;
        p2 += tau * 0.55 / fs; if (p2 > tau) p2 -= tau;
        // Depth is a pitch deviation (a semitone at full), so it feels the same at every speed.
        const double cents = s.depth * s.depth * 0.0578, amp = std::min (cents / (tau * s.rate), 0.0030) * fs;
        const double wave = (1 - 0.55 * s.random) * std::sin (p1) + 0.55 * s.random * r;
        const double wow = 0.0019 * s.wow * fs * (std::sin (p2) * (1 - 0.3 * s.random) + 0.3 * s.random * hum);
        const double d = kBase * fs + 1 + amp * wave + wow, g = 1 - s.volume * (0.5 - 0.5 * wave) * 0.85;
        const double base = kBase * fs + 1, da = l.read (std::round (base)), db = rr.read (std::round (base));
        a = da + s.blend * (l.read (d) * g - da); b = db + s.blend * (rr.read (d) * g - db);
    }
};

/** Stereo chorus: two voices per side, lows left untouched. */
class Chorus
{
    static constexpr double tau = 6.283185307179586;
    double fs = 48000, ph = 0; vfxa::fxdetail::DelayLine l, r; vfxa::Svf hpL, hpR, lpL, lpR;
public:
    struct Set { double rate = 0.6, depth = 0.4, width = 1, blend = 0.5; };
    void prepare (double sr) { fs = sr; l.prepare ((int) (0.05 * fs)); r.prepare ((int) (0.05 * fs)); for (auto* f : { &hpL, &hpR, &lpL, &lpR }) f->setSampleRate (fs); setFilters (180, 8000); reset(); }
    void reset() { l.clear(); r.clear(); ph = 0; for (auto* f : { &hpL, &hpR, &lpL, &lpR }) f->reset(); }
    void setFilters (double low, double tone) { for (auto* f : { &hpL, &hpR }) f->set (vfxa::Svf::Type::HighPass, low, 0.7071); for (auto* f : { &lpL, &lpR }) f->set (vfxa::Svf::Type::LowPass, tone, 0.7071); }
    void feed (double a, double b) { l.push (lpL.process (hpL.process (a))); r.push (lpR.process (hpR.process (b))); }
    void process (double& a, double& b, const Set& s)
    {
        feed (a, b);
        ph += tau * s.rate / fs; if (ph > tau) ph -= tau;
        // depth also is a pitch deviation, limited so slow settings don't run out of delay
        const double swing = std::min (s.depth * 0.012 / (tau * s.rate), 0.0055 * (0.25 + 0.75 * s.depth)) * fs * (s.depth > 0 ? 1 : 0);
        const auto voice = [&] (const vfxa::fxdetail::DelayLine& d, double ms, double off) { return d.read (ms * 0.001 * fs + swing * std::sin (ph + off)); };
        const double vl = voice (l, 8.3, 0) + voice (l, 14.9, 2.2), vr = voice (r, 9.7, 1.5708) + voice (r, 17.1, 3.9);
        const double mid = 0.5 * (vl + vr), side = 0.5 * (vl - vr) * s.width, k = 0.72 * s.blend, dry = 1 - 0.25 * s.blend;
        a = a * dry + k * (mid + side); b = b * dry + k * (mid - side);
    }
};
}
