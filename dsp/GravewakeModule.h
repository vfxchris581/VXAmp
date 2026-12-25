#pragma once
/** Hosts Gravewake inside the Reverb module: maps its parameters, keeps its tail alive after switching off, and sleeps when it is silent. */
#include "Params.h"
#include "gravewake/AudioEngine/ReverbEngine.h"
#include <array>
#include <atomic>
#include <cstring>
#include <string>

namespace vx
{
inline constexpr int kGwFirst = gw_engine, kGwCount = kNumParams - gw_engine;
inline bool isGravewake (int p) { return p >= kGwFirst; }
/** Gravewake's own index of a VXAmp parameter. */
inline int gravewakeIndex (int p) { static const auto t = [] { std::array<int, (size_t) kGwCount> a {}; for (int i = 0; i < kGwCount; ++i) a[(size_t) i] = gw::paramIndex (std::string (kParams[kGwFirst + i].id).substr (3)); return a; }(); return t[(size_t) (p - kGwFirst)]; }
/** True when the reverb type has a use for this control. */
inline bool gravewakeUses (int type, int p) { return gw::relevant (type, gravewakeIndex (p)); }

class GravewakeModule
{
    using Targets = std::array<std::atomic<float>, kNumParams>;
    gw::ReverbEngine engine; std::array<float, gw::kNumParams> t {}; std::array<int, (size_t) kGwCount> map {}; double fs = 48000, bpm = 120, quiet = 0; bool awake = false, want = false; int warm = 0;
    std::atomic<bool> loading { false }; std::atomic<uint32_t> generation { 0 }; uint32_t gen = 0;
public:
    GravewakeModule() { for (int i = 0; i < gw::kNumParams; ++i) t[(size_t) i] = gw::paramDef (i).def; for (int i = 0; i < kGwCount; ++i) map[(size_t) i] = gravewakeIndex (kGwFirst + i); t[gw::P::Protect] = 0; t[gw::P::Persist] = 1; }
    void prepare (double rate) { fs = rate; engine.prepare (rate); awake = want = false; warm = 0; }
    /** Message thread: brackets a group of changes, so the audio thread hears them as one step and lets the old tail ring out. */
    void beginChange() { loading.store (true, std::memory_order_release); }
    void endChange() { generation.fetch_add (1, std::memory_order_release); loading.store (false, std::memory_order_release); }
    void control (const Targets& target, bool on, double tempo)
    {
        want = on; bpm = tempo; if (on && ! awake) { awake = true; warm = 2 * gw::kChunk; quiet = 0; }
        if (! awake || loading.load (std::memory_order_acquire)) return;
        const auto g = generation.load (std::memory_order_acquire); for (int i = 0; i < kGwCount; ++i) t[(size_t) map[(size_t) i]] = target[(size_t) (kGwFirst + i)].load (std::memory_order_relaxed); gen = g;
        if (! on) t[gw::P::Freeze] = t[gw::P::Infinite] = 0; // a held tail lets go when the module is switched off
    }
    void process (float* l, float* r, int n)
    {
        if (! awake) return; if (warm > 0) warm -= n;
        t[gw::P::Bypass] = want && warm <= 0 ? 0.0f : 1.0f; engine.process (l, r, l, r, n, t.data(), gen, bpm);
        if (want || engine.wetLevel.exchange (0, std::memory_order_relaxed) > 2e-6f) quiet = 0; else if ((quiet += n / fs) > 1.5) awake = false;
    }
    bool sleeping() const { return ! awake; }
    static double tail (const Targets& t)
    {
        const auto v = [&] (int p) { return (double) t[(size_t) p].load (std::memory_order_relaxed); }; const int e = (int) v (gw_engine); const double d = v (gw_decay), s = gw::macroValue (gw::engineInfo (e).decay, (float) d);
        return v (gw_freeze) > 0.5 || v (gw_infinite) > 0.5 ? 120 : v (gw_predelay) * 0.001 + (e == gw::Magneto ? 4 + 40 * d * d : e == gw::Nonlinear ? s * 0.006 : s * 1.5);
    }
};
}
