// SWELL: a pick detector restarts a drawn rise on every new note. The swelled signal feeds two 8-line tanks whose
// outputs rotate against each other. Optionally the dry guitar swells too, like a volume pedal.
#pragma once
#include "../Algorithm.h"
namespace gw {
class SwellEngine : public Algorithm {
public:
    void prepare (double f) override
    {
        fs = f; const float a[4] = { 7.3f,11.9f,17.1f,24.7f }, b[4] = { 6.7f,12.7f,15.7f,26.3f };
        dif[0].prepare (arena, fs, a, 1.6f); dif[1].prepare (arena, fs, b, 1.6f); A.prepare (arena, fs, 190, 41); B.prepare (arena, fs, 190, 61);
    }
    void resetState() override { for (auto& d : dif) d.reset(); A.reset(); B.reset(); fast = slow = 0; pos = 0; holdoff = 0; open = false; rot = 0; vca = 0; for (auto& r : pan) r.reset(); gi.reset(); gd.reset(); }
    void tick (const Context& c) override
    {
        rise = (float) (1.0 / (macro (c, Swell, P::Param1) * fs)); fall = (float) (1.0 / (c.p[P::SwellFall] * fs)); curve = c.p[P::SwellCurve];
        const float sens = c.p[P::Param2]; thr = dbToGain (-22 - 38 * sens); ratio = 3.2f - 1.9f * sens;
        const float t60 = macro (c, Swell, P::Decay), h = c.hold(); const auto d = decaySpec (c, t60);
        static const float la[8] = { 59.3f,83.9f,71.3f,103.7f,64.9f,92.3f,77.9f,113.1f }, lb[8] = { 61.7f,87.1f,69.1f,107.9f,66.7f,95.9f,75.1f,118.3f };
        const float m = 0.08f + 1.1f * c.pct (P::Mod), r = c.p[P::ModRate];
        A.tick (la, 1.25f, d, h, m, r); B.tick (lb, 1.25f, d, h, m, r * 1.17f);
        for (auto& x : dif) x.tick (1.2f, 0.3f * c.pct (P::Mod), r); kd = 0.3f + 0.42f * c.pct (P::Diffusion);
        rot += (0.04 + 0.25 * c.pct (P::Motion)) * kChunk / fs; rot -= std::floor (rot);
        const float dep = 0.5f * c.pct (P::Motion), s = dep * (float) std::sin (2 * kPi * rot), g = 0.8f * levelFor (t60);
        pan[0].set (g * std::sqrt (0.5f + s)); pan[1].set (g * std::sqrt (0.5f - s)); gi.set (c.gate()); gd.set (c.choice (P::SwellMode) ? 1.0f : 0.0f);
        cf = (float) (1 - std::exp (-1 / (0.0015 * fs))); cr = (float) (1 - std::exp (-1 / (0.045 * fs))); cs = (float) (1 - std::exp (-1 / (0.09 * fs))); declick = (float) (1 - std::exp (-1 / (0.004 * fs)));
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float t[2][kChunk], inj[kChunk][8], fr[kChunk][8], l[kChunk], r[kChunk];
        for (int k = 0; k < n; ++k)
        {
            const float a = std::max (std::abs (x[0][k]), std::abs (x[1][k]));
            fast += (a > fast ? cf : cr) * (a - fast); const bool pick = fast > slow * ratio && fast > thr; slow += cs * (fast - slow);
            if (holdoff > 0) --holdoff;
            if (pick && holdoff == 0) { pos = 0; open = true; holdoff = (int) (0.08 * fs); }
            if (fast < thr * 0.4f) open = false;
            pos = open ? std::min (1.0f, pos + rise) : std::max (0.0f, pos - fall);
            const float target = pos <= 0 ? 0 : std::pow (pos, curve); vca += declick * (target - vca);
            const float g = gi.next() * vca, w = gd.next(); dry[k] = 1 + w * (vca - 1);
            t[0][k] = x[0][k] * g; t[1][k] = x[1][k] * g;
        }
        dif[0].run (t[0], n, kd); dif[1].run (t[1], n, kd);
        inject<8> (t[0], t[1], inj, n, 1); A.process (inj, fr, n); collect<8> (fr, o[0], o[1], n, 1);
        inject<8> (t[1], t[0], inj, n, 1); B.process (inj, fr, n); collect<8> (fr, l, r, n, 1);
        for (int k = 0; k < n; ++k)
        {   // tank A leans one way while tank B leans the other
            const float a = pan[0].next(), b = pan[1].next(); const float L = o[0][k] * a + r[k] * b, R = o[1][k] * b + l[k] * a; o[0][k] = L; o[1][k] = R;
        }
    }
    const float* dryGain() const override { return dry; }
private:
    Diffuser<4> dif[2]; Fdn<8> A, B; Ramp pan[2], gi, gd; double rot = 0; int holdoff = 0; bool open = false;
    float fast = 0, slow = 0, pos = 0, vca = 0, rise = 0, fall = 0, curve = 1, thr = 0.01f, ratio = 2, kd = 0.6f, cf = 0, cr = 0, cs = 0, declick = 0, dry[kChunk] {};
};
}
