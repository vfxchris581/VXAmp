// HALL: authored lateral early pattern, long input diffusion, and a 16-line network with a modulated allpass
// nested inside every line, so echo density keeps building throughout the tail.
#pragma once
#include "../Algorithm.h"
namespace gw {
class HallEngine : public Algorithm {
public:
    void prepare (double f) override
    {
        fs = f; for (auto& l : in) l.prepare (arena, 0.45 * fs);
        const float a[6] = { 4.7f,6.13f,9.7f,13.1f,19.3f,27.1f }, b[6] = { 4.3f,6.71f,8.9f,14.3f,17.9f,29.3f };
        dif[0].prepare (arena, fs, a, 1.5f); dif[1].prepare (arena, fs, b, 1.5f); late.prepare (arena, fs, 260, 31);
        for (int i = 0; i < 16; ++i) { ap[i].prepare (arena, 0.032 * fs); apLfo[i].seed (90u + (uint32_t) i, i * 0.31); }
        coef = 1 - std::exp (-kChunk / (0.15 * fs));
    }
    void resetState() override { fir.reset(); for (auto& d : dif) d.reset(); late.reset(); for (auto& a : ap) a.reset(); for (auto& q : lp) q.z = 0; ge.reset(); gl.reset(); gi.reset(); key = -1; }
    void tick (const Context& c) override
    {
        const int type = c.choice (P::HallType); const float size = c.p[P::Param1], dist = c.p[P::Param2], dens = c.pct (P::Density), dif01 = c.pct (P::Diffusion);
        const float ts[3] = { 1.0f, 1.5f, 1.85f }, dark[3] = { 1, 0.85f, 0.65f }, low[3] = { 1, 0.9f, 1.12f };
        const float s = (0.5f + 0.8f * size) * ts[type];
        const float k = type * 1000 + std::round (size * 100) + std::round (dens * 30) * 7001;
        if (k != key && fir.ready())
        {
            key = k; auto& set = fir.spare(); int tap = 0;
            const int count = 6 + (int) (16 * dens);
            for (int g = 0; g < 4; ++g)        // LL, LR, RL, RR
            {
                Rng rng (77u + (uint32_t) (g * 13 + type)); set.start[g] = tap; const bool cross = g == 1 || g == 2;
                for (int i = 0; i < count; ++i)
                {
                    const float u = (i + 0.2f + 0.6f * rng.uni()) / count, tm = (cross ? 17.0f : 9.0f) + 88 * s * std::pow (u, 1.25f);
                    set.d[tap] = std::min ((int) (tm * 0.001 * fs), (int) (0.44 * fs)); set.g[tap] = (cross ? 0.62f : 0.85f) * std::exp (-1.9f * u) * (rng.next() & 1 ? 1.f : -1.f) / std::sqrt (count * 0.32f); ++tap;
                }
            }
            set.start[4] = tap; fir.commit (fs, 60);
        }
        float ms[16], ex[16];
        for (int i = 0; i < 16; ++i)
        {
            ms[i] = base[i] * s; ex[i] = apMs[i] * (0.5f + 0.5f * size);
            ap[i].tick (ex[i] * 0.001 * fs, apLfo[i].tick (c.p[P::ModRate] * (0.6 + 0.05 * i), fs, 0.6f) * 0.25 * c.pct (P::Mod) * 0.001 * fs * (1 - c.hold()), coef);
        }
        const float t60 = macro (c, Hall, P::Decay); auto d = decaySpec (c, t60); d.high *= dark[type]; d.low *= low[type];
        late.tick (ms, 1, d, c.hold(), 0.05f + 0.75f * c.pct (P::Mod), c.p[P::ModRate], ex);
        for (auto& x : dif) x.tick (0.55f + 0.75f * size, 0.2f * c.pct (P::Mod), c.p[P::ModRate]);
        kd = 0.25f + 0.45f * dif01; ka = 0.2f + 0.4f * dif01;
        for (auto& q : lp) q.set (9000 - 5000 * dist, fs);
        ge.set (0.85f * c.pct (P::EarlyLevel) * std::cos (dist * 1.25f)); gl.set (0.62f * c.pct (P::LateLevel) * (0.55f + 0.45f * std::sin (dist * 1.57f)) * levelFor (t60)); gi.set (c.gate());
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], b[4][kChunk], fr[kChunk][16], inj[kChunk][16], l[kChunk], r[kChunk];
        for (int k = 0; k < n; ++k) { const float g = gi.next(); t[0][k] = x[0][k] * g; t[1][k] = x[1][k] * g; }
        in[0].write (t[0], n); in[1].write (t[1], n);
        fir.process ([this] (int g) -> const DelayLine& { return in[g / 2]; }, b, n);
        for (int k = 0; k < n; ++k) { l[k] = lp[0].lp (b[0][k] + b[2][k]); r[k] = lp[1].lp (b[1][k] + b[3][k]); t[0][k] += 0.35f * l[k]; t[1][k] += 0.35f * r[k]; }
        dif[0].run (t[0], n, kd); dif[1].run (t[1], n, kd);
        inject<16> (t[0], t[1], inj, n, 1);
        late.process (inj, fr, n, [this] (int i, float* v, int m) { ap[i].run (v, m, ka); });
        collect<16> (fr, o[0], o[1], n, 1);
        for (int k = 0; k < n; ++k) { const float e = ge.next(), g = gl.next(); o[0][k] = o[0][k] * g + l[k] * e; o[1][k] = o[1][k] * g + r[k] * e; }
    }
private:
    static constexpr float base[16] = { 41.3f,97.1f,53.9f,83.3f,47.7f,109.3f,61.1f,73.7f,44.9f,103.1f,57.7f,89.9f,50.3f,115.9f,67.3f,78.1f };
    static constexpr float apMs[16] = { 11.3f,23.9f,13.7f,19.1f,9.7f,27.7f,15.1f,17.3f,12.1f,25.3f,14.3f,21.1f,10.7f,28.9f,16.1f,18.7f };
    DelayLine in[2]; SparseFir<160, 4> fir; Diffuser<6> dif[2]; Fdn<16> late; Allpass ap[16]; Lfo apLfo[16]; OnePole lp[2]; Ramp ge, gl, gi; double coef = 0; float key = -1, kd = 0.6f, ka = 0.5f;
};
constexpr float HallEngine::base[16]; constexpr float HallEngine::apMs[16];
}
