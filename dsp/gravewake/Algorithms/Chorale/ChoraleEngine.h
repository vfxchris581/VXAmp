// CHORALE: up to eight voices, each a drifting vibrato tap of the input, optionally joined by a second register.
// The ensemble sings through a morphing five-formant vowel bank, then into a 16-line hall.
#pragma once
#include "../Algorithm.h"
namespace gw {
class ChoraleEngine : public Algorithm {
public:
    static constexpr int V = 8, F = 5;
    void prepare (double f) override
    {
        fs = f; for (auto& l : in) l.prepare (arena, 0.12 * fs); for (int v = 0; v < V; ++v) { vib[v].seed (800u + (uint32_t) v, v * 0.37); drift[v].seed (850u + (uint32_t) v, v * 0.61); }
        for (int i = 0; i < 4; ++i) reg[i].prepare (arena, fs, 0.2f + 0.2f * i);
        const float a[4] = { 9.1f,14.3f,21.7f,30.1f }, b[4] = { 8.3f,15.1f,20.3f,31.9f }; dif[0].prepare (arena, fs, a, 1.4f); dif[1].prepare (arena, fs, b, 1.4f); net.prepare (arena, fs, 210, 131); coef = 1 - std::exp (-kChunk / (0.2 * fs));
    }
    void resetState() override { for (auto& g : tap) g.reset(); for (auto& r : reg) r.reset(); for (auto& c : form) for (auto& b : c) b.reset(); for (auto& d : dif) d.reset(); net.reset(); for (auto& r : pl) r.reset(); for (auto& r : pr) r.reset(); for (auto& r : fg) r.reset(); gi.reset(); go.reset(); gr.reset(); gf.reset(); rot = 0; }
    void tick (const Context& c) override
    {
        // Formant centres (Hz), levels (dB) for u o a e i, a choir-like average of published vowel data.
        static const float fz[5][F] = { {330,750,2450,3300,4400}, {430,820,2550,3350,4500}, {740,1180,2650,3400,4600}, {480,1800,2600,3500,4700}, {300,2150,2900,3600,4800} };
        static const float lv[5][F] = { {0,-9,-22,-26,-34}, {0,-7,-20,-25,-33}, {0,-4,-14,-19,-28}, {0,-8,-11,-16,-26}, {0,-13,-14,-18,-27} };
        const float pos = c.p[P::Param1] * 4; const int a = std::min (3, (int) pos); const float t = pos - a, q = c.p[P::Param2], sh = semis (c.p[P::ChorShift]);
        for (int i = 0; i < F; ++i)
        {
            const double hz = lerp (fz[a][i], fz[a + 1][i], t) * sh; for (int ch = 0; ch < 2; ++ch) form[ch][i].bandpass (hz * (ch ? 1.02 : 0.98), 2.0 + 10 * q, fs);
            fg[i].set (dbToGain (lerp (lv[a][i], lv[a + 1][i], t) * 0.75f));
        }
        const float n = std::clamp (c.p[P::ChorVoices], 2.0f, 8.0f), dep = c.pct (P::Mod), mot = c.pct (P::Motion), rate = 2.2f + 2.6f * std::sqrt (c.p[P::ModRate] / 8);
        rot += (0.02 + 0.2 * mot) * kChunk / fs; rot -= std::floor (rot); float sum = 0; float g[V]; for (int v = 0; v < V; ++v) { g[v] = clamp01 (n - v); sum += g[v] * g[v]; }
        for (int v = 0; v < V; ++v)
        {
            // Vibrato depth is set in cents, so it stays natural at any rate: delay swing = cents * ln2/1200 / (2 pi f)
            const double hz = rate * (0.85 + 0.06 * v), cents = 3 + 32 * dep, sw = cents * 0.000577623 / (2 * kPi * hz) * fs;
            const double m = vib[v].tick (hz, fs, 0.25f) * sw + drift[v].tick (0.17 + 0.03 * v, fs, 1) * 0.0011 * fs * dep;
            tap[v].tick ((14 + 7.7 * v + (v & 1) * 3.1) * 0.001 * fs, m, coef);
            const float x = 0.5f + 0.5f * (float) std::sin (2 * kPi * (rot * ((v & 1) ? 1 : -1) + v / (double) V)) * (0.45f + 0.55f * mot), k = g[v] / std::sqrt (sum);
            pl[v].set (k * std::sqrt (clamp01 (1 - x))); pr[v].set (k * std::sqrt (clamp01 (x)));
        }
        static const float R[5][2] = { {0,0}, {12,12}, {-12,-12}, {7,7}, {12,-12} }; const int r = c.choice (P::ChorInterval);
        if (r > 0) { for (int i = 0; i < 4; ++i) reg[i].set (semis (R[r][i >> 1] + 0.06f * ((i & 1) ? 1 : -1))); } gr.set (r > 0 ? 0.75f * c.pct (P::ChorRegMix) : 0.0f);
        const float t60 = macro (c, Chorale, P::Decay); net.tick (ms, 1, decaySpec (c, t60), c.hold(), 0.15f + 0.9f * dep, c.p[P::ModRate]);
        for (auto& d : dif) d.tick (1.1f, 0.25f * dep, c.p[P::ModRate]); kd = 0.3f + 0.4f * c.pct (P::Diffusion); gi.set (c.gate()); go.set (0.82f * levelFor (t60)); gf.set (0.25f + 0.75f * q);
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], y[2][kChunk] = {}, b[kChunk], inj[kChunk][16], fr[kChunk][16];
        for (int v = 0; v < V; ++v) { const double inc = tap[v].inc; in[v & 1].read (tap[v].take (n), inc, b, n); for (int k = 0; k < n; ++k) { y[0][k] += pl[v].next() * b[k]; y[1][k] += pr[v].next() * b[k]; } }
        for (int k = 0; k < n; ++k) { const float g = gi.next(); t[0][k] = x[0][k] * g; t[1][k] = x[1][k] * g; }
        in[0].write (t[0], n); in[1].write (t[1], n);
        if (gr.end > 0 || gr.cur > 0)
        {
            float p[4][kChunk]; for (int i = 0; i < 4; ++i) reg[i].run (y[i & 1], p[i], n);
            for (int k = 0; k < n; ++k) { const float g = gr.next(); y[0][k] += g * (p[0][k] + 0.8f * p[2][k]) * 0.75f; y[1][k] += g * (p[1][k] + 0.8f * p[3][k]) * 0.75f; }
        }
        else for (int k = 0; k < n; ++k) gr.next();
        for (int k = 0; k < n; ++k)
        {
            float g[F]; for (int i = 0; i < F; ++i) g[i] = fg[i].next(); const float w = gf.next();
            for (int ch = 0; ch < 2; ++ch) { float s = 0; for (int i = 0; i < F; ++i) s += g[i] * form[ch][i].tick (y[ch][k]); y[ch][k] = lerp (y[ch][k], 2.6f * s, w); }
        }
        dif[0].run (y[0], n, kd); dif[1].run (y[1], n, kd); inject<16> (y[0], y[1], inj, n, 1); net.process (inj, fr, n); collect<16> (fr, o[0], o[1], n, 1);
        for (int k = 0; k < n; ++k) { const float g = go.next(); o[0][k] = g * (o[0][k] + 0.3f * y[0][k]); o[1][k] = g * (o[1][k] + 0.3f * y[1][k]); }
    }
private:
    static constexpr float ms[16] = { 47.9f,101.3f,61.7f,89.1f,53.3f,117.7f,71.9f,83.9f,50.1f,107.9f,66.1f,95.3f,56.9f,123.1f,75.7f,79.3f };
    DelayLine in[2]; Glide tap[V]; Lfo vib[V], drift[V]; PitchShifter reg[4]; Biquad form[2][F]; Diffuser<4> dif[2]; Fdn<16> net; Ramp pl[V], pr[V], fg[F], gi, go, gr, gf; double rot = 0, coef = 0; float kd = 0.6f;
};
constexpr float ChoraleEngine::ms[16];
}
