// NONLINEAR: convolution with velvet noise (sparse random impulses) under a drawn envelope. The response simply has
// the requested shape: gates stop, reverses build and cut. Four tone segments per side allow swept colour.
#pragma once
#include "../Algorithm.h"
namespace gw {
class NonlinearEngine : public Algorithm {
public:
    static constexpr int Seg = 4, Taps = 520;   // taps per side
    void prepare (double f) override
    {
        fs = f; for (auto& l : in) l.prepare (arena, 1.35 * fs); for (auto& l : fb) l.prepare (arena, 0.05 * fs);
        const float a[4] = { 1.7f,2.9f,4.3f,6.7f }, b[4] = { 1.9f,2.7f,4.7f,6.1f }; dif[0].prepare (arena, fs, a, 2.2f); dif[1].prepare (arena, fs, b, 2.2f);
    }
    void resetState() override { fir.reset(); for (auto& d : dif) d.reset(); for (auto& c : lp) for (auto& q : c) q.reset(); gi.reset(); gf.reset(); key = -1; for (auto& s : sat) s.reset(); fs1.reset(); fs2.reset(); }
    void tick (const Context& c) override
    {
        const float len = macro (c, Nonlinear, P::Decay), con = c.p[P::Param1], dens = c.pct (P::Density); const int shape = c.choice (P::NlShape);
        const float k = shape * 1000 + std::round (c.p[P::Decay] * 300) + std::round (con * 60) * 7001 + std::round (dens * 30) * 911003;
        if (k != key && fir.ready()) { key = k; build (shape, len, con, dens); fir.commit (fs); }
        for (auto& d : dif) d.tick (0.6f + 1.5f * c.p[P::Param2], 0.4f * c.pct (P::Mod), c.p[P::ModRate]); kd = 0.7f * std::sqrt (c.p[P::Param2]);
        const float sw = c.p[P::NlSweep] * 0.01f, base = c.p[P::Damping];
        for (int s = 0; s < Seg; ++s) { const double hz = std::clamp (base * 1.5f * std::pow (6.0f, sw * (s / (Seg - 1.0f) - 0.5f) * 2), 500.0f, 18000.0f); lp[0][s].lowpass (hz, 0.65, fs); lp[1][s].lowpass (hz * 0.97, 0.65, fs); }
        gi.set (c.gate()); gf.set (0.55f * c.pct (P::NlFeedback));
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], b[Seg * 2][kChunk], f[2][kChunk]; const int d = kChunk + (int) (0.012 * fs); fb[0].read (d, 0, f[0], n); fb[1].read (d + 29, 0, f[1], n);
        fs1.run (f[0], n, 6.5, fs, 1); fs2.run (f[1], n, -4.5, fs, 1);      // a few Hz of shift stops the feedback from ringing at one pitch
        for (int k = 0; k < n; ++k) { const float g = gi.next(), q = gf.next(); t[0][k] = x[0][k] * g + q * sat[0].tick (f[1][k]); t[1][k] = x[1][k] * g + q * sat[1].tick (f[0][k]); }
        dif[0].run (t[0], n, kd); dif[1].run (t[1], n, kd); in[0].write (t[0], n); in[1].write (t[1], n);
        fir.process ([this] (int g) -> const DelayLine& { return in[g & 1]; }, b, n);
        for (int s = 0; s < Seg; ++s) { lp[0][s].run (b[s * 2], n); lp[1][s].run (b[s * 2 + 1], n); }
        for (int k = 0; k < n; ++k)
        {
            float l = 0, r = 0; for (int s = 0; s < Seg; ++s) { l += b[s * 2][k]; r += b[s * 2 + 1][k]; }
            o[0][k] = 0.98f * l + 0.12f * r; o[1][k] = 0.98f * r + 0.12f * l;
        }
        fb[0].write (o[0], n); fb[1].write (o[1], n);
    }
private:
    static float env (int shape, float u, float c)
    {
        auto ss = [] (float x) { x = clamp01 (x); return x * x * (3 - 2 * x); };
        switch (shape)
        {
            case 0: return std::exp (-u * 3.0f * c) * ss (u / 0.012f) * ss ((1 - u) / 0.05f);                      // Gate
            case 1: return std::pow (u, 0.7f + 3.3f * c) * ss ((1 - u) / 0.015f);                                   // Reverse
            case 2: return (u < 0.15f + 0.7f * c ? u / (0.15f + 0.7f * c) : std::exp (-4.5f * (u - 0.15f - 0.7f * c) / (0.85f - 0.7f * c + 0.05f))) * ss ((1 - u) / 0.08f);  // Ramp
            case 3: { const float a = 0.5f + 0.4f * c; return u < a ? std::pow (u / a, 2.6f) : std::exp (-9.0f * (u - a) / (1 - a)); }   // Swoosh
            default: { const float w = 0.10f + 0.16f * (1 - c), z = (u - 0.5f) / w; return std::exp (-0.5f * z * z); }                    // Pulse
        }
    }
    void build (int shape, float lenMs, float c, float dens)
    {
        auto& s = fir.spare(); const double L = lenMs * 0.001 * fs; const int count = std::min (Taps, std::max (60, (int) (lenMs * (0.5f + 1.6f * dens)))); int tap = 0; const double cell = L / count;
        double e2 = 0;
        for (int seg = 0; seg < Seg; ++seg) for (int ch = 0; ch < 2; ++ch)
        {
            Rng r (1234u + (uint32_t) (seg * 2 + ch)); s.start[seg * 2 + ch] = tap;
            for (int i = seg * count / Seg; i < (seg + 1) * count / Seg; ++i)
            {
                const double pos = (i + r.uni()) * cell; const float g = env (shape, (float) (pos / L), c) * (r.next() & 1 ? 1.0f : -1.0f);
                s.d[tap] = (int) pos; s.g[tap] = g; e2 += g * g; ++tap;
            }
        }
        s.start[Seg * 2] = tap; const float nrm = (float) (0.95 / std::sqrt (std::max (1e-6, e2 * 0.5))); for (int i = 0; i < tap; ++i) s.g[i] *= nrm;
    }
    DelayLine in[2], fb[2]; Diffuser<4> dif[2]; SparseFir<Taps * 2, Seg * 2> fir; Biquad lp[2][Seg]; Saturator sat[2]; FrequencyShifter fs1, fs2; Ramp gi, gf; float key = -1, kd = 0.5f;
};
}
