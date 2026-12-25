// BLOOM: eight long allpass stages per side recirculate through a rotation. Energy spreads from stage to stage, so
// weighting the later taps makes the reverb open up after the note. The result pours into an 8-line tank.
#pragma once
#include "../Algorithm.h"
namespace gw {
class BloomEngine : public Algorithm {
public:
    static constexpr int S = 8;
    void prepare (double f) override
    {
        fs = f; coef = 1 - std::exp (-kChunk / (0.2 * fs));
        for (int c = 0; c < 2; ++c) { for (int i = 0; i < S; ++i) { ap[c][i].prepare (arena, 0.215 * fs); lfo[c][i].seed (700u + (uint32_t) (c * 20 + i), i * 0.13 + c * 0.4); } fb[c].prepare (arena, 0.06 * fs); }
        tank.prepare (arena, fs, 200, 71);
    }
    void resetState() override { for (auto& c : ap) for (auto& a : c) a.reset(); tank.reset(); for (auto& r : w) r.reset(); gi.reset(); go.reset(); gf.reset(); gn.reset(); for (auto& q : lp) q.z = 0; for (auto& q : hp) q.z = 0; }
    void tick (const Context& c) override
    {
        const float len = c.p[P::Param1], f = c.p[P::Param2], in = c.pct (P::BloomInt), t60 = macro (c, Bloom, P::Decay), h = c.hold();
        const float s = 0.18f + 1.3f * len, m = (0.05f + 1.2f * c.pct (P::Mod)) * (1 - h);
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < S; ++i)
            ap[ch][i].tick (base[ch][i] * s * 0.001 * fs, lfo[ch][i].tick (c.p[P::ModRate] * (0.6 + 0.1 * i), fs, 0.6f) * m * 0.001 * fs, coef);
        float sum = 0, v[S]; for (int i = 0; i < S; ++i) { const float u = i / (S - 1.0f); v[i] = std::pow (0.12f + 0.88f * lerp (1 - 0.6f * u, u, in), 1.6f); sum += v[i] * v[i]; }
        for (int i = 0; i < S; ++i) w[i].set (v[i] / std::sqrt (sum));
        k1 = 0.42f + 0.27f * c.pct (P::Diffusion);
        static const float ms[8] = { 67.3f,101.9f,79.7f,122.3f,73.1f,109.1f,86.3f,131.7f };
        tank.tick (ms, 1.1f, decaySpec (c, t60), h, 0.1f + 1.2f * c.pct (P::Mod), c.p[P::ModRate]);
        const float g = 0.93f * std::pow (f, 0.8f); gf.set (g); gn.set (std::sqrt (1 - g * g) + 0.12f); for (auto& q : lp) q.set (c.p[P::Damping] * 1.4, fs); for (auto& q : hp) q.set (90, fs);
        gi.set (c.gate()); go.set (0.95f * levelFor (t60));
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], y[2][kChunk] = {}, z[2][kChunk], inj[kChunk][8], fr[kChunk][8]; const int d = kChunk + (int) (0.021 * fs);
        for (int c = 0; c < 2; ++c) fb[c].read (d + (c ? 37 : 0), 0, z[c], n);
        for (int k = 0; k < n; ++k)
        {   // the feedback path is a rotation with gain below one, so it cannot run away
            const float g = gi.next(), f = gf.next(), a = hp[0].hp (lp[0].lp (z[0][k])), b = hp[1].hp (lp[1].lp (z[1][k]));
            t[0][k] = x[0][k] * g + f * (0.8f * a - 0.6f * b); t[1][k] = x[1][k] * g + f * (0.6f * a + 0.8f * b);
        }
        for (int i = 0; i < S; ++i)
        {
            ap[0][i].run (t[0], n, (i & 1) ? -k1 : k1); ap[1][i].run (t[1], n, (i & 1) ? -k1 : k1); Ramp r = w[i];
            for (int k = 0; k < n; ++k) { const float g = r.next(); y[0][k] += g * t[0][k]; y[1][k] += g * t[1][k]; }
            w[i] = r;
        }
        for (int c = 0; c < 2; ++c) fb[c].write (t[c], n);
        for (int k = 0; k < n; ++k) { const float g = gn.next(); y[0][k] *= g; y[1][k] *= g; }
        inject<8> (y[0], y[1], inj, n, 0.9f); tank.process (inj, fr, n); collect<8> (fr, o[0], o[1], n, 1);
        for (int k = 0; k < n; ++k) { const float g = go.next(); o[0][k] = g * (0.8f * o[0][k] + 0.35f * y[0][k]); o[1][k] = g * (0.8f * o[1][k] + 0.35f * y[1][k]); }
    }
private:
    static constexpr float base[2][S] = { { 23.9f,31.3f,43.1f,55.7f,71.9f,88.7f,107.3f,131.9f }, { 22.3f,33.7f,41.3f,58.1f,69.7f,91.1f,104.9f,134.3f } };
    Allpass ap[2][S]; Lfo lfo[2][S]; DelayLine fb[2]; Fdn<8> tank; Ramp w[S], gi, go, gf, gn; OnePole lp[2], hp[2]; double coef = 0; float k1 = 0.6f;
};
constexpr float BloomEngine::base[2][BloomEngine::S];
}
