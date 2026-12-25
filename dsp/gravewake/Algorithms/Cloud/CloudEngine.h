// CLOUD: a scheduler sprays up to 40 overlapping Hann grains from the recent past, with random time, pan and an
// optional pitched share. The cloud passes a sideband shifter and long diffusers, then a deep 16-line network.
#pragma once
#include "../Algorithm.h"
namespace gw {
class CloudEngine : public Algorithm {
public:
    static constexpr int kGrains = 40;
    void prepare (double f) override
    {
        fs = f; for (auto& l : in) l.prepare (arena, 3.2 * fs);
        const float a[5] = { 13.7f,21.1f,33.9f,47.3f,61.7f }, b[5] = { 12.9f,23.3f,31.7f,49.9f,59.3f };
        dif[0].prepare (arena, fs, a, 1.7f); dif[1].prepare (arena, fs, b, 1.7f); net.prepare (arena, fs, 260, 101); reset();
    }
    void resetState() override { reset(); for (auto& d : dif) d.reset(); net.reset(); for (auto& s : shift) s.reset(); gi.reset(); go.reset(); gn.reset(); for (auto& m : mv) m.reset(); }
    void tick (const Context& c) override
    {
        grain = macro (c, Cloud, P::Param1) * 0.001f * (float) fs; haze = c.p[P::Param2]; overlap = 5 + 17 * haze;
        spray = c.p[P::CloudSpray] * 0.001f * (float) fs; pmix = c.pct (P::CloudPitchMix); pch = c.choice (P::CloudPitch); motion = c.pct (P::Motion); hz = c.p[P::CloudShift]; smix = c.pct (P::CloudShiftMix);
        const float t60 = macro (c, Cloud, P::Decay), h = c.hold();
        net.tick (ms, 1.2f, decaySpec (c, t60), h, 0.2f + 2.0f * c.pct (P::Mod), c.p[P::ModRate]);
        for (auto& d : dif) d.tick (1.25f, 0.7f * c.pct (P::Mod), c.p[P::ModRate]); kd = 0.3f + 0.4f * c.pct (P::Diffusion);
        const float r = lfo.tick (0.07 + 0.2 * motion, fs, 0.5f) * motion * 0.6f; mv[0].set (1 + r); mv[1].set (1 - r);
        gi.set (c.gate()); go.set (0.85f * levelFor (t60)); gn.set (1.0f / std::sqrt (0.375f * overlap));
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], y[2][kChunk] = {}, inj[kChunk][16], fr[kChunk][16];
        for (int k = 0; k < n; ++k) { const float g = gi.next(); t[0][k] = x[0][k] * g; t[1][k] = x[1][k] * g; }
        in[0].write (t[0], n); in[1].write (t[1], n);
        next -= n; while (next <= 0) { spawn (n + (int) next); next += std::max (8.0f, grain / overlap * (0.6f + 0.8f * rng.uni())); }
        for (auto& g : gr) if (g.on) render (g, y, n);
        for (int k = 0; k < n; ++k) { const float g = gn.next(); y[0][k] *= g; y[1][k] *= g; }
        shift[0].run (y[0], n, hz, fs, smix); shift[1].run (y[1], n, -hz, fs, smix);
        dif[0].run (y[0], n, kd); dif[1].run (y[1], n, kd);
        inject<16> (y[0], y[1], inj, n, 1); net.process (inj, fr, n); collect<16> (fr, o[0], o[1], n, 1);
        for (int k = 0; k < n; ++k) { const float g = go.next(); o[0][k] = g * mv[0].next() * (o[0][k] + 0.25f * y[0][k]); o[1][k] = g * mv[1].next() * (o[1][k] + 0.25f * y[1][k]); }
    }
private:
    struct Grain { bool on = false; int src = 0, wait = 0; double d = 0, inc = 0; float c = 1, s = 0, dc = 1, ds = 0, l = 0, r = 0; int left = 0; };
    void reset() { for (auto& g : gr) g.on = false; next = 0; rng = Rng (9); turn = 0; }
    void spawn (int at)
    {
        for (auto& g : gr) if (! g.on)
        {
            const int len = std::max (128, (int) (grain * (0.8f + 0.4f * rng.uni()))); float st = 0; static const float S[6] = { -12, -5, 5, 7, 12, 12 };
            if (rng.uni() < pmix) st = pch == 5 && rng.uni() < 0.5f ? -12.0f : S[pch]; else st = 0.05f * rng.bi();
            const double ratio = semis (st); g.inc = 1 - ratio;
            g.d = kChunk * 2 + 8 + spray * rng.uni() * rng.uni() + (g.inc < 0 ? -g.inc * (len + kChunk) : 0); g.d = std::min (g.d, 3.1 * fs - std::max (0.0, g.inc * len));
            const float w = (float) (2 * kPi / len); g.c = 1; g.s = 0; g.dc = std::cos (w); g.ds = std::sin (w); g.left = len; g.wait = std::clamp (at, 0, kChunk - 1); g.src = (turn ^= 1);
            const float pan = 0.5f + (g.src ? 0.5f : -0.5f) * (0.35f + 0.65f * rng.uni() * (0.4f + 0.6f * motion)); g.l = std::sqrt (1 - pan); g.r = std::sqrt (pan); g.on = true; return;
        }
    }
    void render (Grain& g, float (*y)[kChunk], int n)
    {
        int k0 = std::min (g.wait, n); g.wait -= k0; const int m = std::min (n - k0, g.left); if (m <= 0) return;
        float b[kChunk]; in[g.src].read (g.d + (n - k0), g.inc, b, m); g.d += g.inc * m;
        for (int k = 0; k < m; ++k)
        {
            const float v = b[k] * (0.5f - 0.5f * g.c); y[0][k0 + k] += v * g.l; y[1][k0 + k] += v * g.r;
            const float c = g.c * g.dc - g.s * g.ds; g.s = g.s * g.dc + g.c * g.ds; g.c = c;
        }
        if ((g.left -= m) <= 0) g.on = false;
    }
    static constexpr float ms[16] = { 53.9f,121.3f,67.1f,103.7f,59.3f,139.1f,79.9f,97.3f,56.3f,131.9f,73.3f,113.9f,62.9f,149.3f,85.1f,91.7f };
    DelayLine in[2]; Grain gr[kGrains]; Diffuser<5> dif[2]; Fdn<16> net; FrequencyShifter shift[2]; Lfo lfo; Ramp gi, go, gn, mv[2]; Rng rng { 9 };
    float next = 0, grain = 4000, haze = 0.5f, overlap = 8, spray = 1000, pmix = 0, motion = 0, hz = 0, smix = 0, kd = 0.6f; int pch = 4, turn = 0;
};
constexpr float CloudEngine::ms[16];
}
