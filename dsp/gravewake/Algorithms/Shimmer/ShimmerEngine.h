// SHIMMER: two stereo pitch voices feed a 16-line tank. Regeneration does not add gain: a rotation inside the loop
// diverts part of two lines into the pitch voices, so octaves stack as the tail decays without ever running away.
#pragma once
#include "../Algorithm.h"
namespace gw {
class ShimmerEngine : public Algorithm {
public:
    void prepare (double f) override
    {
        fs = f; const float a[4] = { 8.7f,13.9f,20.9f,33.1f }, b[4] = { 7.9f,14.7f,22.3f,31.3f };
        dif[0].prepare (arena, fs, a, 1.4f); dif[1].prepare (arena, fs, b, 1.4f); const float p[2] = { 16.3f, 27.1f }, q[2] = { 17.9f, 25.3f }; post[0].prepare (arena, fs, p, 1.2f); post[1].prepare (arena, fs, q, 1.2f);
        net.prepare (arena, fs, 240, 171); for (int i = 0; i < 4; ++i) sh[i].prepare (arena, fs, 0.15f + 0.23f * i);
    }
    void resetState() override { for (auto& d : dif) d.reset(); for (auto& d : post) d.reset(); net.reset(); for (auto& s : sh) s.reset(); for (auto& l : lp) l.z = 0; for (auto& h : hp) h.z = 0; std::memset (re, 0, sizeof re); reN = 0; gi.reset(); go.reset(); gs.reset(); gb.reset(); gv.reset(); cw.reset(); gc.reset(); ang.reset(); }
    void tick (const Context& c) override
    {
        static const float st[9] = { -24, -12, -5, 5, 7, 12, 19, 24, 0 }; const int v1 = c.choice (P::ShimVoice1), v2 = c.choice (P::ShimVoice2); const float det = c.p[P::ShimDetune] * 0.01f;
        sh[0].set (semis (st[v1] - det)); sh[1].set (semis (st[v1] + det)); sh[2].set (semis (st[v2] + det * 0.8f)); sh[3].set (semis (st[v2] - det * 0.8f));
        const float amt = c.p[P::Param1], reg = c.p[P::Param2], t60 = macro (c, Shimmer, P::Decay), b = c.pct (P::ShimBlend), h = c.hold();
        const float on1 = v1 == 8 ? 0.0f : 1.0f, on2 = v2 == 8 ? 0.0f : 1.0f, a1 = on1, a2 = on2 * b, nn = 1 / std::sqrt (std::max (1.0f, a1 * a1 + a2 * a2));
        gs.set (amt * 1.15f); gb.set (1 - 0.45f * amt); gv.set (a1 * nn); gc.set (a2 * nn); cw.set (0.5f + 0.5f * c.pct (P::ShimSpread));
        ang.set (1.35f * reg * (1 - h) * std::max (on1, on2)); // freeze closes the pitch loop so the held chord stays put
        net.tick (ms, 1.1f, decaySpec (c, t60), h, 0.15f + 1.2f * c.pct (P::Mod), c.p[P::ModRate]);
        for (auto& d : dif) d.tick (1.1f, 0.25f * c.pct (P::Mod), c.p[P::ModRate]); for (auto& d : post) d.tick (1); kd = 0.3f + 0.4f * c.pct (P::Diffusion);
        for (auto& l : lp) l.set (c.p[P::ShimTone], fs); for (auto& l : hp) l.set (110, fs); gi.set (c.gate()); go.set (0.85f * levelFor (t60));
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], in[2][kChunk], y[2][kChunk], z[4][kChunk], inj[kChunk][16], fr[kChunk][16];
        for (int k = 0; k < n; ++k)
        {
            const float g = gi.next(); t[0][k] = x[0][k] * g; t[1][k] = x[1][k] * g;
            const float d = gs.next(); in[0][k] = t[0][k] * d + re[0][(reN + k) & 63]; in[1][k] = t[1][k] * d + re[1][(reN + k) & 63];
        }
        for (int i = 0; i < 4; ++i) sh[i].run (in[i & 1], z[i], n);
        for (int k = 0; k < n; ++k)
        {
            const float a = gv.next(), b = gc.next(), w = cw.next(), s = std::sqrt (std::max (0.0f, 1 - w * w));
            const float vl = a * z[0][k], vr = a * z[1][k], ul = b * z[2][k], ur = b * z[3][k];  // voice 1 opens left-to-right, voice 2 mirrored
            y[0][k] = hp[0].hp (lp[2].lp (lp[0].lp (w * vl + s * vr + w * ur + s * ul))); y[1][k] = hp[1].hp (lp[3].lp (lp[1].lp (w * vr + s * vl + w * ul + s * ur)));
        }
        post[0].run (y[0], n, 0.55f); post[1].run (y[1], n, 0.55f);
        for (int k = 0; k < n; ++k) { const float g = gb.next(); t[0][k] = t[0][k] * g + y[0][k]; t[1][k] = t[1][k] * g + y[1][k]; }
        dif[0].run (t[0], n, kd); dif[1].run (t[1], n, kd); inject<16> (t[0], t[1], inj, n, 1);
        net.process (inj, fr, n, Fdn<16>::Nop(), [this] (float (*f)[16], int m)
        {
            for (int k = 0; k < m; ++k)
            {
                const float a = ang.next(), c = std::cos (a), s = std::sin (a); const int w = (reN + k + 32) & 63;
                re[0][w] = 0.7071f * s * (f[k][6] + f[k][14]); re[1][w] = 0.7071f * s * (f[k][3] + f[k][11]); f[k][6] *= c; f[k][14] *= c; f[k][3] *= c; f[k][11] *= c;
            }
            reN = (reN + m) & 63;
        });
        collect<16> (fr, o[0], o[1], n, 1);
        for (int k = 0; k < n; ++k) { const float g = go.next(); o[0][k] = g * (o[0][k] + 0.22f * y[0][k]); o[1][k] = g * (o[1][k] + 0.22f * y[1][k]); }
    }
private:
    static constexpr float ms[16] = { 49.3f,107.1f,59.9f,93.7f,54.7f,127.1f,74.3f,86.9f,51.7f,113.3f,68.3f,99.1f,57.1f,133.7f,78.7f,81.9f };
    Diffuser<4> dif[2]; Diffuser<2> post[2]; Fdn<16> net; PitchShifter sh[4]; OnePole lp[4], hp[2]; Ramp gi, go, gs, gb, gv, gc, cw, ang; float re[2][64] {}, kd = 0.6f; int reN = 0;
};
constexpr float ShimmerEngine::ms[16];
}
