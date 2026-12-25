// PLATE: a ring of four segments (modulated allpass, delay, loss, allpass, delay) tapped at many points for an
// immediate dense onset, plus an optional dispersive allpass cascade and inharmonic plate modes for metal.
#pragma once
#include "../Algorithm.h"
namespace gw {
class PlateEngine : public Algorithm {
public:
    void prepare (double f) override
    {
        fs = f; coef = 1 - std::exp (-kChunk / (0.12 * fs));
        const float a[4] = { 1.31f,1.97f,3.29f,4.73f }, b[4] = { 1.49f,1.83f,3.61f,4.37f };
        dif[0].prepare (arena, fs, a, 1.6f); dif[1].prepare (arena, fs, b, 1.6f);
        for (int s = 0; s < 4; ++s) { a1[s].prepare (arena, 0.034 * fs); a2[s].prepare (arena, 0.052 * fs); d1[s].prepare (arena, 0.09 * fs); d2[s].prepare (arena, 0.09 * fs); lfo[s].seed (300u + (uint32_t) s, s * 0.25); }
        // Bending-plate modes: proportional to m^2 + (r n)^2 for an off-square sheet.
        int k = 0; for (int m = 1; m <= 5 && k < kModes; ++m) for (int q = 1; q <= 4 && k < kModes; ++q, ++k) modeHz[k] = 118.0 * (m * m + 1.618 * q * q);
    }
    void resetState() override
    {
        for (auto& d : dif) d.reset(); for (auto& a : a1) a.reset(); for (auto& a : a2) a.reset(); for (int i = 0; i < 4; ++i) { g1[i].reset(); g2[i].reset(); lo[i].z = hi[i].z = 0; }
        for (auto& c : modes) for (auto& m : c) m.reset(); std::memset (disp, 0, sizeof disp); gi.reset(); go.reset(); gm.reset(); gd.reset(); lastReso = -1; std::memset (loss, 0, sizeof loss); energy = acc = 0;
    }
    void tick (const Context& c) override
    {
        const float s = 0.55f + 0.95f * c.p[P::Param1], h = c.hold(), t60 = macro (c, Plate, P::Decay), metal = c.p[P::Param2];
        const auto ds = decaySpec (c, t60);
        const float limit = energy > 0.05f ? std::max (0.6f, std::sqrt (0.05f / energy)) : 1.0f; energy = lerp (energy, acc / (4 * kChunk), 0.05f); acc = 0;
        for (int i = 0; i < 4; ++i)
        {
            const float m = lfo[i].tick (c.p[P::ModRate], fs, 0.4f) * (0.03f + 0.55f * c.pct (P::Mod)) * (1 - h);
            a1[i].tick (A1[i] * s * 0.001 * fs, m * 0.001 * fs, coef); a2[i].tick (A2[i] * s * 0.001 * fs, 0, coef);
            g1[i].tick (D1[i] * s * 0.001 * fs, 0, coef); g2[i].tick (D2[i] * s * 0.001 * fs, 0, coef);
            const double k = -6.907755 * (a1[i].g.len + a2[i].g.len + g1[i].len + g2[i].len) / fs;
            const double mid = std::exp (k / t60);
            loss[i][0] = (float) lerp (mid, 1.0, (double) h) * limit; loss[i][1] = (float) (std::exp (k / (t60 * ds.low)) / mid - 1) * (1 - h); loss[i][2] = (float) (std::exp (k / (t60 * ds.high)) / mid - 1) * (1 - h);
            lo[i].set (ds.fLow, fs); hi[i].set (ds.fHigh, fs);
        }
        for (auto& x : dif) x.tick (0.7f + 0.6f * c.p[P::Param1]);
        kd = 0.4f + 0.32f * c.pct (P::Diffusion); kt = 0.35f + 0.3f * c.pct (P::Diffusion);
        const float reso = std::round (c.p[P::PlateReso]);
        if (reso != lastReso) { lastReso = reso; for (int ch = 0; ch < 2; ++ch) for (int m = 0; m < kModes; ++m) modes[ch][m].bandpass (modeHz[m] * (1 + (ch ? 0.011 : -0.007) * ((m & 1) ? 1 : -1)), 8 + 0.9 * reso, fs); }
        gi.set (c.gate()); go.set (0.50f * levelFor (t60)); gm.set (metal * metal * (0.05f + 0.25f * reso * 0.01f)); gd.set (0.72f * metal);
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], y[2][kChunk] = {}, m[2][kChunk] = {};
        for (int k = 0; k < n; ++k) { const float g = gi.next(); t[0][k] = x[0][k] * g; t[1][k] = x[1][k] * g; }
        for (int k = 0; k < n; ++k)
        {   // bending waves: high frequencies arrive first
            const float mix = gd.next();
            for (int ch = 0; ch < 2; ++ch) { float v = t[ch][k]; for (auto& z : disp[ch]) { const float w = v - mix * z; v = mix * w + z; z = w; } t[ch][k] = v; }
        }
        dif[0].run (t[0], n, kd); dif[1].run (t[1], n, kd);
        float seg[4][kChunk], rd1[4][kChunk], rd2[4][kChunk];
        static const float st[4][2] = { {1,1}, {1,-1}, {-1,1}, {1,1} };
        for (int i = 0; i < 4; ++i) { const double inc = g2[i].inc; start2[i] = g2[i].take (n); d2[i].read (start2[i], inc, rd2[i], n); }
        for (int i = 0; i < 4; ++i)
        {
            const float* prev = rd2[(i + 3) & 3]; const float* src = t[i & 1]; const float* other = t[(i & 1) ^ 1];
            for (int k = 0; k < n; ++k) seg[i][k] = prev[k] + (i < 2 ? src[k] : 0.5f * (src[k] - other[k]));
            a1[i].run (seg[i], n, -kt);
            const double inc = g1[i].inc, s1 = g1[i].take (n); d1[i].read (s1, inc, rd1[i], n);
            tap (d1[i], s1, inc, 0.31, y[0], n, 0.6f * st[i][0]); tap (d1[i], s1, inc, 0.67, y[1], n, 0.6f * st[i][1]);
            tap (d2[i], start2[i], g2[i].inc, 0.43, y[1], n, -0.55f * st[i][0]); tap (d2[i], start2[i], g2[i].inc, 0.79, y[0], n, 0.55f * st[i][1]);
            for (int k = 0; k < n; ++k) { y[i & 1][k] += 0.42f * st[i][1] * rd1[i][k]; y[1 - (i & 1)][k] += 0.38f * st[i][0] * rd2[i][k]; }
            d1[i].write (seg[i], n);
            const float g = loss[i][0], rl = loss[i][1], rh = loss[i][2];
            for (int k = 0; k < n; ++k) { float v = rd1[i][k]; v += rl * lo[i].lp (v); v += rh * hi[i].hp (v); acc += v * v; rd1[i][k] = v * g; }
            a2[i].run (rd1[i], n, kt * 0.8f);
        }
        for (int i = 0; i < 4; ++i) d2[i].write (rd1[i], n);
        for (int ch = 0; ch < 2; ++ch) for (auto& q : modes[ch]) for (int k = 0; k < n; ++k) m[ch][k] += q.tick (y[ch][k]);
        for (int k = 0; k < n; ++k) { const float g = go.next(), w = gm.next(); o[0][k] = g * (y[0][k] + 2.2f * w * m[0][k]); o[1][k] = g * (y[1][k] + 2.2f * w * m[1][k]); }
    }
private:
    static void tap (const DelayLine& l, double s, double inc, double frac, float* y, int n, float g)
    { float b[kChunk]; const double d = inc == 0 ? std::floor (s * frac) + kChunk : s * frac + kChunk + 4; l.read (std::max (d, kChunk + 4.0), inc * frac, b, n); for (int k = 0; k < n; ++k) y[k] += g * b[k]; }
    static constexpr int kModes = 14;
    static constexpr float A1[4] = { 8.9f,12.7f,10.3f,14.9f }, A2[4] = { 23.1f,17.9f,28.7f,20.3f }, D1[4] = { 37.3f,49.1f,43.7f,31.9f }, D2[4] = { 41.9f,33.1f,29.3f,46.3f };
    Diffuser<4> dif[2]; Allpass a1[4], a2[4]; DelayLine d1[4], d2[4]; Glide g1[4], g2[4]; Lfo lfo[4]; OnePole lo[4], hi[4]; Biquad modes[2][kModes]; double modeHz[kModes] {}, start2[4] {}, coef = 0;
    float disp[2][20] {}, loss[4][3] {}, kd = 0.6f, kt = 0.5f, lastReso = -1, energy = 0, acc = 0; Ramp gi, go, gm, gd;
};
constexpr float PlateEngine::A1[4]; constexpr float PlateEngine::A2[4]; constexpr float PlateEngine::D1[4]; constexpr float PlateEngine::D2[4];
}
