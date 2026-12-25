// REFLECTIONS: up to 256 image-source paths between a movable source and listener, with interaural delay, head
// shadow and three tone classes. A small 8-line tail can be blended in behind the traced field.
#pragma once
#include "../Algorithm.h"
#include "../../DSP/ImageSource.h"
namespace gw {
class ReflectionsEngine : public Algorithm {
public:
    void prepare (double f) override
    {
        fs = f; for (auto& l : in) l.prepare (arena, 0.62 * fs); const float a[4] = { 3.1f,5.3f,8.9f,12.7f }, b[4] = { 3.3f,4.9f,9.7f,11.9f };
        dif[0].prepare (arena, fs, a, 1.3f); dif[1].prepare (arena, fs, b, 1.3f); tail.prepare (arena, fs, 170, 211);
    }
    void resetState() override { fir.reset(); for (auto& q : lp) q.z = 0; for (auto& d : dif) d.reset(); tail.reset(); ge.reset(); gl.reset(); gi.reset(); key = -1; }
    void tick (const Context& c) override
    {
        static const double dim[5][3] = { {6,6,6}, {8,6.2,3.4}, {24,13,10}, {30,2.6,3}, {17,14,2.5} };
        static const float mat[6][2] = { {.95f,1.0f}, {.86f,.72f}, {.92f,.85f}, {.94f,1.15f}, {.80f,.80f}, {.58f,.32f} };   // reflectance, brightness
        const int sh = c.choice (P::ReflShape), mt = c.choice (P::ReflMaterial); const float size = c.p[P::Param1], dist = c.p[P::Param2], dens = c.pct (P::Density), az = c.p[P::ReflAngle], li = c.pct (P::ReflListener), sp = c.pct (P::ReflSpatial);
        const float now[7] = { (float) (sh * 10 + mt), std::round (size * 100), std::round (dist * 100), std::round (dens * 50), std::round (az), std::round (li * 50), std::round (sp * 25) };
        if (fir.ready() && (key < 0 || std::memcmp (now, last, sizeof now) != 0))
        {
            std::memcpy (last, now, sizeof now); key = 1; auto& set = fir.spare(); int tap = 0; const double s = 0.45 * std::pow (4.0, size);
            for (int ch = 0; ch < 2; ++ch)
            {
                RoomGeometry g; for (int a = 0; a < 3; ++a) g.dim[a] = dim[sh][a] * s;
                g.lis[0] = g.dim[0] * (0.12 + 0.72 * li); g.lis[1] = g.dim[1] * 0.52; g.lis[2] = std::min (1.6, g.dim[2] * 0.5);
                const double ang = (az + (ch ? 14 : -14)) * kPi / 180, room = std::max (g.lis[0], g.dim[0] - g.lis[0]), r = std::max (0.4, (0.08 + 0.82 * dist) * room), dir = g.lis[0] > g.dim[0] * 0.5 ? -1 : 1;
                g.src[0] = std::clamp (g.lis[0] + dir * r * std::cos (ang), 0.04 * g.dim[0], 0.96 * g.dim[0]); g.src[1] = std::clamp (g.lis[1] + r * std::sin (ang), 0.05 * g.dim[1], 0.95 * g.dim[1]); g.src[2] = std::min (1.1, g.dim[2] * 0.4);
                g.reflect = mat[mt][0]; g.maxPaths = 12 + (int) std::lround (116 * dens); g.order = 3; g.seed = 21u + (uint32_t) ch; g.shadow = sp; g.ear = 0.09 + 0.05 * sp;
                img.build (g, fs, set, ch * 6, tap, (int) (0.6 * fs));
            }
            float e = 1e-6f; for (int i = 0; i < tap; ++i) e += set.g[i] * set.g[i]; const float q = std::pow (e, -0.35f); for (int i = 0; i < tap; ++i) set.g[i] *= q;      // hard rooms get denser more than louder
            fir.commit (fs, 45);
        }
        const float br = mat[mt][1] * c.p[P::Damping] / 5000.0f; const double fc[3] = { 13000.0 * br, 6000.0 * br, 2600.0 * br };
        for (int t = 0; t < 3; ++t) for (int j = 0; j < 4; ++j) lp[t * 4 + j].set (std::clamp (fc[t], 300.0, 20000.0), fs);
        static const float ms[8] = { 31.3f,53.9f,37.7f,61.3f,34.1f,57.1f,41.9f,47.3f }; const float t60 = macro (c, Reflections, P::Decay);
        tail.tick (ms, 0.5f + 1.3f * size, decaySpec (c, t60), 0, 0.05f + 0.6f * c.pct (P::Mod), c.p[P::ModRate]); for (auto& d : dif) d.tick (0.6f + 0.6f * size, 0.1f * c.pct (P::Mod), c.p[P::ModRate]);
        ge.set (1.5f * c.pct (P::EarlyLevel)); gl.set (0.42f * c.pct (P::LateLevel) * levelFor (t60)); gi.set (c.gate());
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], b[12][kChunk], fr[kChunk][8], inj[kChunk][8], l[kChunk], r[kChunk];
        for (int k = 0; k < n; ++k) { const float g = gi.next(); t[0][k] = x[0][k] * g; t[1][k] = x[1][k] * g; }
        in[0].write (t[0], n); in[1].write (t[1], n); fir.process ([this] (int g) -> const DelayLine& { return in[g / 6]; }, b, n);
        for (int g = 0; g < 12; ++g) { auto& q = lp[(g % 6) / 2 * 4 + (g / 6) * 2 + (g & 1)]; for (int k = 0; k < n; ++k) b[g][k] = q.lp (b[g][k]); }
        for (int k = 0; k < n; ++k) { l[k] = b[0][k] + b[2][k] + b[4][k] + b[6][k] + b[8][k] + b[10][k]; r[k] = b[1][k] + b[3][k] + b[5][k] + b[7][k] + b[9][k] + b[11][k]; t[0][k] = l[k]; t[1][k] = r[k]; }
        dif[0].run (t[0], n, 0.6f); dif[1].run (t[1], n, 0.6f); inject<8> (t[0], t[1], inj, n, 1); tail.process (inj, fr, n); collect<8> (fr, o[0], o[1], n, 1);
        for (int k = 0; k < n; ++k) { const float e = ge.next(), g = gl.next(); o[0][k] = o[0][k] * g + l[k] * e; o[1][k] = o[1][k] * g + r[k] * e; }
    }
private:
    DelayLine in[2]; SparseFir<520, 12> fir; ImageSource img; Diffuser<4> dif[2]; Fdn<8> tail; OnePole lp[12]; Ramp ge, gl, gi; float key = -1, last[7] {};
};
}
