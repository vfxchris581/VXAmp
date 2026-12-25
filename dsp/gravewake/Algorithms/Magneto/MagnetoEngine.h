// MAGNETO: one stereo tape loop, one record head, up to four playback heads. All heads ride the same transport, so
// wow, flutter and speed changes bend them together. Record-side saturation bounds the regeneration.
#pragma once
#include "../Algorithm.h"
namespace gw {
class MagnetoEngine : public Algorithm {
public:
    void prepare (double f) override
    {
        fs = f; for (auto& t : tape) t.prepare (arena, 4.3 * fs); coef = 1 - std::exp (-kChunk / (0.28 * fs)); wow.seed (900, 0.1); wow2.seed (901, 0.6); flut.seed (902, 0.3);
        const float a[5] = { 11.3f,17.9f,29.1f,41.3f,57.7f }, b[5] = { 10.7f,19.3f,27.7f,43.9f,55.3f }; dif[0].prepare (arena, fs, a, 1.5f); dif[1].prepare (arena, fs, b, 1.5f);
    }
    void resetState() override { for (auto& h : head) h.reset(); for (auto& d : dif) d.reset(); for (auto& s : sat) s.reset(); for (auto& c : eq) for (auto& b : c) b.reset(); for (auto& r : pl) r.reset(); for (auto& r : pr) r.reset(); for (auto& r : hf) r.reset(); gi.reset(); gfb.reset(); gs.reset(); gd.reset(); rot = 0; for (auto& d : dc) d.z = 0; }
    void tick (const Context& c) override
    {
        static const double beats[9] = { 0, .25, 1/3.0, .5, .75, 1, 1.5, 2, 4 }; const int sy = c.choice (P::TapeSync);
        double T = sy ? beats[sy] * 60.0 / std::max (20.0, c.bpm) : macro (c, Magneto, P::Param1) * 0.001; T = std::clamp (T, 0.05, 4.0) * fs;
        static const double sp[5][4] = { {.25,.5,.75,1}, {1/3.0,2/3.0,.8333,1}, {.375,.5625,.75,1}, {.236,.382,.618,1}, {.62,.74,.87,1} };
        const int nh = c.choice (P::TapeHeads) + 1, ss = c.choice (P::TapeSpacing); const float mod = 0.3f + 1.4f * c.pct (P::Mod);
        const double w = (wow.tick (0.55, fs, 0.35f) + 0.5 * wow2.tick (1.13, fs, 0.6f)) * 0.0022 * c.pct (P::TapeWow) * mod, fl = (flut.tick (6.3, fs, 0.55f)) * 0.00016 * c.pct (P::TapeFlutter) * mod;
        rot += 0.18 * c.pct (P::Motion) * kChunk / fs; rot -= std::floor (rot); const float mot = c.pct (P::Motion);
        for (int h = 0; h < 4; ++h)
        {
            // with fewer heads the remaining ones keep the farthest positions
            const double d = std::max (T * sp[ss][h], kChunk + 0.006 * fs); head[h].tick (d, (w * (0.4 + 0.6 * d / T) + fl) * fs, coef, 0.6); const float on = h >= 4 - nh ? 1.0f : 0.0f;
            const float px = 0.5f + (h == 3 ? 0.0f : (h & 1 ? 0.32f : -0.32f)) + 0.45f * mot * (float) std::sin (2 * kPi * (rot + h * 0.25)), p = clamp01 (px), g = on / std::sqrt ((float) nh) * (h == 3 ? 1.0f : 0.85f);
            pl[h].set (g * std::sqrt (1 - p) * 1.414f); pr[h].set (g * std::sqrt (p) * 1.414f); hf[h].set (on * (h == 3 ? 1.0f : 0.35f) / (1 + 0.35f * (nh - 1)));
        }
        for (int ch = 0; ch < 2; ++ch) { eq[ch][0].highpass (c.p[P::TapeLow], 0.62, fs); eq[ch][1].peak (95, 0.9, 2.2 * c.pct (P::TapeSat), fs); eq[ch][2].lowpass (c.p[P::TapeHigh], 0.6, fs); dc[ch].set (12, fs); }
        gi.set (c.gate()); gfb.set (lerp (c.p[P::Decay] * 1.02f, 1.0f, 0.0f)); gs.set (0.35f + 2.6f * c.pct (P::TapeSat)); gd.set (c.p[P::Param2]); for (auto& d : dif) d.tick (0.5f + 0.9f * c.p[P::Param2], 0.3f * c.pct (P::Mod), 0.6f);
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float r[2][kChunk], y[2][kChunk] = {}, fb[2][kChunk] = {}, w[2][kChunk];
        for (int h = 0; h < 4; ++h)
        {
            const double inc = head[h].inc, s = head[h].take (n); tape[0].read (s, inc, r[0], n); tape[1].read (s, inc, r[1], n);
            for (int k = 0; k < n; ++k) { const float a = pl[h].next(), b = pr[h].next(), f = hf[h].next(); y[0][k] += a * r[0][k]; y[1][k] += b * r[1][k]; fb[0][k] += f * r[0][k]; fb[1][k] += f * r[1][k]; }
        }
        for (int k = 0; k < n; ++k)
        {
            const float g = gi.next(), f = gfb.next(), s = gs.next();
            for (int c = 0; c < 2; ++c)
            {   // slight cross-feed widens the repeats as they age
                float v = x[c][k] * g + f * (0.96f * fb[c][k] + 0.04f * fb[1 - c][k]); v = dc[c].hp (sat[c].tick (v * s) / s); for (auto& b : eq[c]) v = b.tick (v); w[c][k] = v;
            }
        }
        tape[0].write (w[0], n); tape[1].write (w[1], n);
        float z[2][kChunk]; for (int c = 0; c < 2; ++c) { std::memcpy (z[c], y[c], sizeof z[c]); dif[c].run (z[c], n, 0.62f); }
        for (int k = 0; k < n; ++k) { const float m = std::min (1.0f, 1.25f * gd.next()), a = std::cos (m * 1.5708f), b = std::sin (m * 1.5708f); o[0][k] = 0.95f * (a * y[0][k] + b * z[0][k]); o[1][k] = 0.95f * (a * y[1][k] + b * z[1][k]); }
    }
private:
    DelayLine tape[2]; Glide head[4]; Lfo wow, wow2, flut; Diffuser<5> dif[2]; Saturator sat[2]; Biquad eq[2][3]; OnePole dc[2]; Ramp pl[4], pr[4], hf[4], gi, gfb, gs, gd; double rot = 0, coef = 0;
};
}
