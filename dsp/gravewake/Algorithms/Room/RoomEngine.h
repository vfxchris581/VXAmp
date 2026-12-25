// ROOM: traced early reflections (separate source position per input channel) that feed, and are heard over,
// a short 16-line network whose line lengths follow the room's mean free path.
#pragma once
#include "../Algorithm.h"
#include "../../DSP/ImageSource.h"
namespace gw {
class RoomEngine : public Algorithm {
public:
    void prepare (double f) override
    {
        fs = f; for (auto& l : in) l.prepare (arena, 0.16 * fs);
        const float a[4] = { 2.1f, 3.37f, 4.91f, 7.3f }, b[4] = { 2.3f, 3.11f, 5.23f, 6.9f };
        dif[0].prepare (arena, fs, a, 1.6f); dif[1].prepare (arena, fs, b, 1.6f); late.prepare (arena, fs, 75, 11);
    }
    void resetState() override { fir.reset(); for (auto& d : dif) d.reset(); late.reset(); for (auto& q : lp) q.z = 0; ge.reset(); gl.reset(); gi.reset(); key = -1; }
    void tick (const Context& c) override
    {
        static const double base[4][3] = { {1.6,1.3,2.2}, {5.2,4.1,2.9}, {9.5,7.4,4.6}, {18,13,5.5} };
        const int type = c.choice (P::RoomType); const float size = c.p[P::Param1], ab = c.p[P::Param2], dens = c.pct (P::Density);
        const double s = 0.6 + 1.1 * size;
        const float k = type * 1000 + std::round (size * 200) + std::round (ab * 100) * 7001 + std::round (dens * 40) * 911003;
        if (k != key && fir.ready())
        {
            key = k; auto& set = fir.spare(); int tap = 0;
            for (int ch = 0; ch < 2; ++ch)
            {
                RoomGeometry g; for (int a = 0; a < 3; ++a) g.dim[a] = base[type][a] * s;
                const double y = ch ? 0.66 : 0.31;
                g.src[0] = 0.23 * g.dim[0]; g.src[1] = y * g.dim[1]; g.src[2] = 0.41 * g.dim[2];
                g.lis[0] = 0.71 * g.dim[0]; g.lis[1] = 0.53 * g.dim[1]; g.lis[2] = 0.47 * g.dim[2];
                g.reflect = 0.93 - 0.42 * ab; g.maxPaths = 14 + (int) (46 * dens); g.seed = 5u + (uint32_t) ch; g.shadow = 0.7; g.ear = 0.14; g.order = 2;
                img.build (g, fs, set, ch * 6, tap, (int) (0.15 * fs));
            }
            fir.commit (fs);
        }
        const float mfp = (float) (4 * base[type][0] * base[type][1] * base[type][2] / (2 * (base[type][0]*base[type][1] + base[type][1]*base[type][2] + base[type][0]*base[type][2])) * s / 343.0 * 1000);
        const float t60 = macro (c, Room, P::Decay) * (1 - 0.45f * ab);
        float ms[16]; for (int i = 0; i < 16; ++i) ms[i] = std::clamp (mfp * spread[i], 1.2f, 72.0f);
        auto d = decaySpec (c, t60); d.high *= 1 - 0.5f * ab;
        late.tick (ms, 1, d, c.hold(), 0.02f + 0.35f * c.pct (P::Mod), c.p[P::ModRate]);
        for (auto& x : dif) x.tick (0.6f + 0.9f * size, 0.12f * c.pct (P::Mod), c.p[P::ModRate]);
        kd = 0.35f + 0.33f * c.pct (P::Diffusion);
        const double fc[3] = { 14000.0 - 7000 * ab, 6500.0 - 3500 * ab, 3000.0 - 1500 * ab };
        for (int t = 0; t < 3; ++t) for (int j = 0; j < 4; ++j) lp[t * 4 + j].set (fc[t], fs);
        ge.set (1.25f * c.pct (P::EarlyLevel)); gl.set (0.50f * c.pct (P::LateLevel) * levelFor (t60)); gi.set (c.gate());
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], b[12][kChunk], fr[kChunk][16], inj[kChunk][16], l[kChunk], r[kChunk], f[2][kChunk];
        for (int k = 0; k < n; ++k) { const float g = gi.next(); t[0][k] = x[0][k] * g; t[1][k] = x[1][k] * g; }
        in[0].write (t[0], n); in[1].write (t[1], n);
        fir.process ([this] (int g) -> const DelayLine& { return in[g / 6]; }, b, n);
        for (int g = 0; g < 12; ++g) { auto& q = lp[(g % 6) / 2 * 4 + (g / 6) * 2 + (g & 1)]; for (int k = 0; k < n; ++k) b[g][k] = q.lp (b[g][k]); }
        for (int k = 0; k < n; ++k)
        {
            l[k] = b[0][k] + b[2][k] + b[4][k] + b[6][k] + b[8][k] + b[10][k];
            r[k] = b[1][k] + b[3][k] + b[5][k] + b[7][k] + b[9][k] + b[11][k];
            f[0][k] = 0.55f * t[0][k] + 0.45f * l[k]; f[1][k] = 0.55f * t[1][k] + 0.45f * r[k];
        }
        dif[0].run (f[0], n, kd); dif[1].run (f[1], n, kd);
        inject<16> (f[0], f[1], inj, n, 1); late.process (inj, fr, n); collect<16> (fr, o[0], o[1], n, 1);
        for (int k = 0; k < n; ++k) { const float e = ge.next(), g = gl.next(); o[0][k] = o[0][k] * g + l[k] * e; o[1][k] = o[1][k] * g + r[k] * e; }
    }
private:
    static constexpr float spread[16] = { 0.61f,1.93f,0.89f,1.47f,1.13f,2.21f,0.73f,1.69f,1.01f,2.53f,0.79f,1.33f,1.21f,1.79f,0.67f,2.03f };
    DelayLine in[2]; SparseFir<480, 12> fir; ImageSource img; Diffuser<4> dif[2]; Fdn<16> late; OnePole lp[12]; Ramp ge, gl, gi; float key = -1, kd = 0.6f;
};
constexpr float RoomEngine::spread[16];
}
