#pragma once
#include "Effects.h"
#include "Oversampler.h"

namespace vx
{
/** Rotating speaker: horn and drum with doppler, level and tone change, picked up by two microphones. */
class Rotary
{
    double fs = 48000, a = 0, b = 1, va = 0, vb = 0; vfxa::fxdetail::DelayLine horn, drum; vfxa::Svf lo1, lo2, hi1, hi2; OnePole shadeL, shadeR;
public:
    void prepare (double sr) { fs = sr; horn.prepare ((int) (0.01 * fs)); drum.prepare ((int) (0.01 * fs)); for (auto* f : { &lo1, &lo2 }) { f->setSampleRate (fs); f->set (vfxa::Svf::Type::LowPass, 800, 0.7071); } for (auto* f : { &hi1, &hi2 }) { f->setSampleRate (fs); f->set (vfxa::Svf::Type::HighPass, 800, 0.7071); } shadeL.set (3200, fs); shadeR.set (3200, fs); reset(); }
    void reset() { horn.clear(); drum.clear(); va = vb = 0; for (auto* f : { &lo1, &lo2, &hi1, &hi2 }) f->reset(); shadeL.reset(); shadeR.reset(); }
    /** speed 0: chorale, 1: tremolo. The rotors take time to speed up and slow down, the drum longer than the horn. */
    void process (double x, bool fast, double& l, double& r)
    {
        va += ((fast ? 6.8 : 0.8) - va) * (1 / (0.55 * fs)); vb += ((fast ? 5.8 : 0.67) - vb) * (1 / (1.9 * fs));
        a += 2 * kPi * va / fs; if (a > 2 * kPi) a -= 2 * kPi; b -= 2 * kPi * vb / fs; if (b < 0) b += 2 * kPi;
        horn.push (hi2.process (hi1.process (x))); drum.push (lo2.process (lo1.process (x)));
        const auto mic = [&] (double off, OnePole& shade) { const double ca = std::cos (a - off), cb = std::cos (b - off), h = horn.read ((0.0012 - 0.00052 * ca) * fs), dark = shade.lp (h), f = 0.5 + 0.5 * ca; return (dark + (h - dark) * (0.25 + 0.95 * f)) * (0.55 + 0.6 * f) + drum.read ((0.0012 - 0.00016 * cb) * fs) * (0.82 + 0.22 * cb); };
        l = mic (-0.8, shadeL); r = mic (0.8, shadeR);
    }
};

/** Polyphonic organ made from the guitar. A bank of complex filters follows every partial; its phase is multiplied to
    generate the drawbar pitches directly, so there is no tracking delay, no glitching and chords stay clean. */
class Organ
{
public:
    static constexpr int kBands = 56, kBars = 9;
    static double ratio (int bar) { static const double r[] { 0.5, 1.5, 1, 2, 3, 4, 5, 6, 8 }; return r[bar]; } // 16' 5 1/3' 8' 4' 2 2/3' 2' 1 3/5' 1 1/3' 1'
    struct Set { std::array<double, kBars> bar {}; double click = 0, attack = 0.01, sustain = 0.5, drive = 0; int rotary = 1; };
    void prepare (double sr)
    {
        fs = sr; dec = 1; stages = 0; while (fs / dec > 34000) { dec *= 2; ++stages; } rate = fs / dec;
        for (auto& h : up) h.set (designHalfband (12, 0.018));
        in1.lowpass (3500, 0.54, fs); in2.lowpass (3500, 1.31, fs); dc.set (28, fs);
        for (int b = 0; b < kBands; ++b)
        {
            const double f = 34 * std::pow (2.0, b / 10.2), bw = (f / 7.5 + 3) / 0.51, r = std::exp (-kPi * bw / rate); hz[(size_t) b] = f; // three cascaded poles per band
            pr[(size_t) b] = (float) (r * std::cos (2 * kPi * f / rate)); pi[(size_t) b] = (float) (r * std::sin (2 * kPi * f / rate)); g[(size_t) b] = (float) ((1 - r) * 1.25992105); tilt[(size_t) b] = (float) (1 / (1 + std::pow (f / 330, 2.2)));
            for (int d = 0; d < kBars; ++d) { double q = ratio (d); int to = d; if (f * q > 6200) { static const int fold[] { -1, -1, -1, 2, -1, 3, -1, 4, 5 }; to = fold[d]; if (to >= 0 && f * ratio (to) > 6200) to = -1; } route[(size_t) b][(size_t) d] = to; } // top octaves fold back, as on the real thing
        }
        gate.set (0.002, 0.08, rate); level.set (0.0015, 0.25, rate); fast.set (0.0004, 0.02, fs); slow.set (0.012, 0.08, fs); clickHp.highpass (1800, 0.7, fs); clickLp.lowpass (5200, 0.7, fs); rot.prepare (fs); reset();
    }
    void reset()
    {
        for (auto* a : { &z1r, &z1i, &z2r, &z2i, &z3r, &z3i, &amp }) a->fill (0);
        hr.fill (1); hi.fill (0);
        for (auto& h : up) h.reset();
        in1.reset(); in2.reset(); dc.reset(); gate.reset(); level.reset(); fast.reset(); slow.reset(); clickHp.reset(); clickLp.reset(); rot.reset(); n = 0; out.fill (0); clickEnv = 0; px = 0; lcp = 0.6931471805599453; mute = (int) (0.06 * fs); }
    void set (const Set& s)
    {
        if (s.bar != cur.bar || ! ready)
        {
            double sum = 0; std::array<double, kBars> v {}; for (int d = 0; d < kBars; ++d) { const double x = s.bar[(size_t) d]; v[(size_t) d] = x <= 0 ? 0 : std::pow (10, (std::max (x, 1.0) - 8) * 0.15) * std::min (x, 1.0); sum += v[(size_t) d] * v[(size_t) d]; } // 3 dB per step
            const double norm = 1 / std::max (0.8, std::sqrt (sum)); for (auto& t : want) t.fill (0); for (int b = 0; b < kBands; ++b) for (int d = 0; d < kBars; ++d) if (const int to = route[(size_t) b][(size_t) d]; to >= 0) want[(size_t) to][(size_t) b] += (float) (v[(size_t) d] * norm);
        }
        cur = s; atk = (float) tauCoef (s.attack, rate); if (! ready) { mixr = want; ready = true; }
    }
    void process (double x, double& l, double& r)
    {
        const double y = in2.process (in1.process (dc.hp (x)));
        if (n == 0) { double t[8], u[8]; t[0] = bank ((float) y); int k = 1; for (int s = 0; s < stages; ++s, k *= 2) { for (int i = 0; i < k; ++i) up[(size_t) s].up (t[i], u[2 * i], u[2 * i + 1]); std::copy (u, u + 2 * k, t); } std::copy (t, t + dec, out.begin()); }
        double o = out[(size_t) n]; if (++n >= dec) n = 0;
        // key click: the pick's own transient, narrowed to the contact-click range
        const double f = fast.process (x), sl = slow.process (x), c = clickLp.process (clickHp.process (x)); const double t = f > 0.004 && f > 2.2 * sl && mute <= 0 ? 1 : 0; if (mute > 0) --mute; // no click just because it was switched on in the middle of a note
         clickEnv += (t > clickEnv ? 0.05 : 1 / (0.007 * fs)) * (t - clickEnv); o += c * clickEnv * cur.click * 1.4;
        // tube preamp of the rotary cabinet; the antiderivative form keeps it free of aliasing
        const double k = 1 + 9 * cur.drive * cur.drive, q = o * k + 0.12 * cur.drive, d = q - px, lc = [] (double v) { v = std::abs (v); return v + std::log1p (std::exp (-2 * v)); } (q), shaped = std::abs (d) > 1e-5 ? (lc - lcp) / d : std::tanh (0.5 * (q + px)); px = q; lcp = lc;
        o = cur.drive > 0 ? shaped / std::pow (k, 0.62) : o;
        if (cur.rotary > 0) rot.process (o, cur.rotary > 1, l, r); else l = r = o;
    }
private:
    using V = std::array<float, kBands>; double fs = 48000, rate = 24000, clickEnv = 0, px = 0, lcp = 0.6931471805599453; int mute = 0, dec = 2, stages = 1, n = 0; bool ready = false; float atk = 0.01f;
    std::array<Oversampler::Half, 3> up; Biquad in1, in2, clickHp, clickLp; OnePole dc; Follower gate, level, fast, slow; Rotary rot; Set cur; std::array<double, 8> out {};
    std::array<double, kBands> hz {}; V pr {}, pi {}, g {}, tilt {}, z1r {}, z1i {}, z2r {}, z2i {}, z3r {}, z3i {}, amp {}, hr {}, hi {}; std::array<std::array<int, kBars>, kBands> route {}; std::array<V, kBars> want {}, mixr {};

    double bank (float x)
    {
        V e;
        for (size_t b = 0; b < kBands; ++b)
        {
            const float ar = z1r[b] * pr[b] - z1i[b] * pi[b] + x * g[b], ai = z1r[b] * pi[b] + z1i[b] * pr[b]; z1r[b] = ar; z1i[b] = ai;
            const float cr = z2r[b] * pr[b] - z2i[b] * pi[b] + ar * g[b], ci = z2r[b] * pi[b] + z2i[b] * pr[b] + ai * g[b]; z2r[b] = cr; z2i[b] = ci;
            const float dr = z3r[b] * pr[b] - z3i[b] * pi[b] + cr * g[b], di = z3r[b] * pi[b] + z3i[b] * pr[b] + ci * g[b]; z3r[b] = dr; z3i[b] = di; e[b] = dr * dr + di * di + 1e-14f;
        }
        const double lv = level.process (x), gt = gate.process (x); const float even = (float) (std::pow (0.12 / (lv + 0.006), cur.sustain * 0.85) * smoothstep ((gt - 0.0012) / 0.003)); // evens out the decay, closes with the string
        float sum = 0;
        for (size_t b = 0; b < kBands; ++b)
        {
            // only the band that sits on a partial speaks; its neighbours hear the same partial with another phase
            const float nb = std::max (b ? e[b - 1] : 0.0f, b + 1 < kBands ? e[b + 1] : 0.0f), q = e[b] / (e[b] + nb), tw = std::clamp ((q - 0.42f) * 6.25f, 0.0f, 1.0f), w = tw * tw * (3 - 2 * tw), m = std::sqrt (e[b]);
            const float target = m * w * tilt[b]; amp[b] += (target > amp[b] ? atk : atk * 0.35f + 0.0006f) * (target - amp[b]);
            const float ur = z3r[b] / m, ui = z3i[b] / m; float cr = std::sqrt (std::max (0.0f, 0.5f * (1 + ur))), ci = std::copysign (std::sqrt (std::max (0.0f, 0.5f * (1 - ur))), ui); // half the phase: the octave below
            if (cr * hr[b] + ci * hi[b] < 0) { cr = -cr; ci = -ci; } hr[b] = cr; hi[b] = ci;
            const float r2 = ur * ur - ui * ui, i2 = 2 * ur * ui, r3 = r2 * ur - i2 * ui, i3 = r2 * ui + i2 * ur, r4 = r2 * r2 - i2 * i2, i4 = 2 * r2 * i2;
            const float bars[kBars] { cr, cr * ur - ci * ui, ur, r2, r3, r4, r4 * ur - i4 * ui, r3 * r3 - i3 * i3, r4 * r4 - i4 * i4 };
            float s = 0; for (size_t d = 0; d < kBars; ++d) { auto& mx = mixr[d][b]; mx += 0.004f * (want[d][b] - mx); s += bars[d] * mx; } sum += s * amp[b];
        }
        return sum * even;
    }
};
}
