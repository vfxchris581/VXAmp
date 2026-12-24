#pragma once
#include "Oversampler.h"

namespace vx
{
/** Distortion for one band only, mixed under the clean path inside the oversampler so both stay in phase. */
class LowDirt
{
    double fs = 48000; Oversampler os; Biquad band, toneF; OnePole dc, post; Follower env, out;
public:
    struct Set { double drive = 1, sat = 0, blend = 0, level = 1; };
    void prepare (double sr) { fs = sr; os.prepare (4); dc.set (25, fs * 4); post.set (45, fs * 4); env.set (0.002, 0.06, fs * 4); out.set (0.002, 0.06, fs * 4); set (180, 2200); reset(); }
    void reset() { os.reset(); band.reset(); toneF.reset(); dc.reset(); post.reset(); env.reset(); out.reset(); }
    void set (double freq, double tone) { band.bandpass (freq, 0.55, fs * 4); toneF.lowpass (tone, 0.6, fs * 4); }
    double process (double x, const Set& s)
    {
        return os.process (x, [&] (double v)
        {
            const double b = band.process (v), e = env.process (b), d = b * s.drive;
            const double soft = (d + 0.35) / std::sqrt (1 + (d + 0.35) * (d + 0.35)) - 0.3304; // offset gives even harmonics
            const double t = d * 1.8, hard = clampv (t - 0.12 * std::copysign (std::min (std::abs (t), 1.0), t), -0.8, 0.8); // squared off, slightly gated
            double w = toneF.process (post.hp (dc.hp (soft + s.sat * (hard - soft))));
            w *= std::min (e / (out.process (w) + 1e-4), 1.0) * 2.2; // the dirt keeps the dynamics of the string
            return v * (1 - 0.5 * s.blend) + w * s.blend * s.level;
        });
    }
};

/** Time-domain polyphonic shifter: splices are placed where the waveform repeats, and re-synchronised on pick attacks. */
class PitchShifter
{
    static constexpr int kDec = 6;
    double fs = 48000, ratio = 1, d0 = 0, d1 = 0, fade = 1, fadeStep = 0, dMin = 0, range = 0; int sinceOnset = 0;
    Delay line, dry; std::vector<float> dec; int dw = 0, dmask = 0, phase = 0; Biquad aa1, aa2, up1, up2; Follower fast, slow; bool lpOn = false; double lastRatio = -1;

    double decAt (int d) const { return dec[(size_t) ((dw - d) & dmask)]; }
    /** Distance (samples) at which the signal best repeats around delay d; dir +1 looks further back, -1 closer. */
    double findLag (double d, int dir) const
    {
        const int W = (int) (0.013 * fs / kDec), lo = (int) (range * 0.3 / kDec), hi = (int) (range / kDec), at = (int) (d / kDec);
        double best = -2; int lag = hi;
        double ea = 1e-9; for (int k = 0; k < W; ++k) { const double a = decAt (at + k); ea += a * a; }
        for (int L = lo; L <= hi; ++L)
        {
            double c = 0, eb = 1e-9; const int o = at + dir * L; if (o < 0) break;
            for (int k = 0; k < W; ++k) { const double a = decAt (at + k), b = decAt (o + k); c += a * b; eb += b * b; }
            const double r = c / std::sqrt (ea * eb) + 0.02 * L / hi;
            if (r > best) { best = r; lag = L; }
        }
        // refine at full rate
        const int c0 = lag * kDec, i0 = (int) d; best = -1e300; int fine = c0; const int W2 = (int) (0.006 * fs);
        for (int L = c0 - kDec; L <= c0 + kDec; ++L)
        {
            if (i0 + dir * L < 1) continue;
            double diff = 0; for (int k = 0; k < W2; k += 2) { const double e = line.at (i0 + k) - line.at (i0 + dir * L + k); diff -= e * e; }
            if (diff > best) { best = diff; fine = L; }
        }
        return fine;
    }
    void jump (double to, double seconds) { d0 = d1; d1 = to; fade = 0; fadeStep = 1 / (seconds * fs); }
public:
    void prepare (double sr)
    {
        fs = sr; line.prepare ((int) (0.16 * fs)); dry.prepare ((int) (0.03 * fs));
        int n = 1; while (n < (int) (0.16 * fs / kDec)) n <<= 1; dec.assign ((size_t) n, 0.0f); dmask = n - 1;
        aa1.lowpass (fs / kDec * 0.32, 0.54, fs); aa2.lowpass (fs / kDec * 0.32, 1.31, fs);
        fast.set (0.0003, 0.010, fs); slow.set (0.010, 0.05, fs); reset();
    }
    void reset() { line.reset(); dry.reset(); std::fill (dec.begin(), dec.end(), 0.0f); d0 = d1 = 0.002 * fs; fade = 1; sinceOnset = 0; for (auto* b : { &aa1, &aa2, &up1, &up2 }) b->reset(); fast.reset(); slow.reset(); }
    /** Nominal delay for a setting, which is what gets reported to the host. */
    static int latency (double semis, double fs) { return (int) std::lround ((semis > 0.01 ? 0.014 : 0.003) * fs); }
    void setRatio (double r) { ratio = r; if (r != lastRatio) { lastRatio = r; lpOn = r > 1.001; if (lpOn) { up1.lowpass (0.44 * fs / r, 0.54, fs); up2.lowpass (0.44 * fs / r, 1.31, fs); } } }
    double process (double x, double mix, int dryDelay)
    {
        const double in = lpOn ? up2.process (up1.process (x)) : x;
        line.push (in); dry.push (x);
        const double a = aa2.process (aa1.process (in));
        if (++phase >= kDec) { phase = 0; dw = (dw + 1) & dmask; dec[(size_t) dw] = (float) a; }
        const double f = fast.process (x), s = slow.process (x); ++sinceOnset;

        const double drift = 1 - ratio, xf = 0.006;
        dMin = 0.0015 * fs + std::max (0.0, -drift) * xf * fs; range = (ratio > 1.001 ? 0.031 : 0.045) * fs; // long enough for the common period of low power chords
        d1 += drift; if (fade < 1) { d0 = std::max (2.0, d0 + drift); fade += fadeStep; }
        else if (drift > 0)
        {
            if (f > 0.006 && f > s * 2.2 && sinceOnset > 0.035 * fs) { sinceOnset = 0; if (d1 > dMin + 0.003 * fs) jump (dMin, 0.0025); }
            else if (d1 > dMin + range) jump (std::max (dMin, d1 - findLag (d1, -1)), xf);
        }
        else if (d1 < dMin) jump (d1 + findLag (d1, 1), xf);
        d1 = std::max (d1, 2.0);
        double y = line.read (d1);
        if (fade < 1) { const double w = smoothstep (fade); y = w * y + (1 - w) * line.read (d0); }
        return y * mix + dry.at (dryDelay) * (1 - mix);
    }
};

/** Sub-octave (frequency divider) plus compressed, saturated lows, added under the amp signal. */
class Thicken
{
    double fs = 48000, pol = 1, last = 0, polS = 1; bool armed = false;
    Biquad track1, track2, sub1, sub2, low1, low2; OnePole dc, satLp; Follower tEnv, sEnv, aEnv, lEnv;
public:
    struct Set { double sub = 0, low = 0, sat = 0, blend = 0; };
    void prepare (double sr)
    {
        fs = sr; track1.lowpass (95, 0.54, fs); track2.lowpass (95, 1.31, fs); dc.set (18, fs);
        tEnv.set (0.002, 0.05, fs); sEnv.set (0.003, 0.05, fs); aEnv.set (0.003, 0.07, fs); lEnv.set (0.003, 0.08, fs); set (130); reset();
    }
    void reset() { pol = 1; last = 0; armed = false; for (auto* b : { &track1, &track2, &sub1, &sub2, &low1, &low2 }) b->reset(); dc.reset(); satLp.reset(); for (auto* e : { &tEnv, &sEnv, &aEnv, &lEnv }) e->reset(); }
    void set (double freq) { sub1.lowpass (freq, 0.54, fs); sub2.lowpass (freq, 1.31, fs); low1.lowpass (freq, 0.54, fs); low2.lowpass (freq, 1.31, fs); satLp.set (freq * 5, fs); }
    /** `clean` drives the tracking (ahead of the distortion), `amp` is what gets thickened. */
    double process (double clean, double amp, const Set& s)
    {
        const double t = track2.process (track1.process (clean)), e = tEnv.process (t);
        if (t < -0.35 * e) armed = true;
        if (armed && last < 0 && t >= 0) { pol = -pol; armed = false; } // switching at a zero crossing keeps it click-free
        last = t;
        const double sub = sub2.process (sub1.process (dc.hp (t * pol))), a = aEnv.process (amp);
        const double level = std::min (a / (sEnv.process (sub) + 2e-4), 60.0);
        const double low = low2.process (low1.process (amp)), comp = std::min (a * 0.8 / (lEnv.process (low) + 1e-3), 3.0);
        double y = sub * level * 1.1 * s.sub + low * comp * 1.4 * s.low;
        const double k = 1 + 9 * s.sat; const double w = satLp.lp ((y * k + 0.15 * a * k * s.sat) / std::sqrt (1 + y * y * k * k * 6));
        y += s.sat * (w * 0.8 - y * 0.6);
        return amp + y * s.blend;
    }
};

class LoFi
{
    double fs = 48000, px = 0; Biquad h1, h2, l1, l2, honk, p1, p2; 
    static double lncosh (double x) { x = std::abs (x); return x + std::log1p (std::exp (-2 * x)) - 0.6931471805599453; }
public:
    void prepare (double sr) { fs = sr; reset(); }
    void reset() { px = 0; for (auto* b : { &h1, &h2, &l1, &l2, &honk, &p1, &p2 }) b->reset(); }
    void set (int mode, double f)
    {
        const double lo = mode ? f * 0.36 : f * 0.45, hi = mode ? f * 2.7 : f * 2.1;
        h1.highpass (lo, 0.54, fs); h2.highpass (lo, 1.31, fs); l1.lowpass (hi, 0.54, fs); l2.lowpass (hi, mode ? 1.31 : 0.9, fs);
        honk.peak (mode ? f * 1.7 : f, mode ? 1.6 : 1.1, mode ? 7 : 5, fs); p1.lowpass (hi * 1.6, 0.7, fs); p2.highpass (lo * 0.8, 0.7, fs);
    }
    double process (double x, double dist, double blend)
    {
        const double f = honk.process (l2.process (l1.process (h2.process (h1.process (x)))));
        const double k = 1.2 + dist * dist * 40, u = f * k + 0.25 * dist;
        // antiderivative form of tanh keeps the clipping free of audible aliasing
        const double dx = u - px, c = std::abs (dx) > 1e-5 ? (lncosh (u) - lncosh (px)) / dx : std::tanh (0.5 * (u + px)); px = u;
        const double wet = p2.process (p1.process (c)) / (1.2 + dist * 2.2);
        return x + blend * (wet - x);
    }
};
}
