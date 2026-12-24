#pragma once
#include "Common.h"

namespace vx
{
/** Learns the long-term spectrum of the incoming DI and corrects it towards a reference. */
class DIMatch
{
public:
    static constexpr int kBands = 16;
    static double bandHz (int i) { return 60.0 * std::pow (2.0, i * 0.48); } // 60 Hz .. 8.8 kHz

    /** Reference spectra in dB per band. Drawn for this project; they are not measurements of a product. */
    static double reference (int profile, int band)
    {
        struct P { double lowHz, lowDb, scoopHz, scoopDb, peakHz, peakDb, peakQ, rollHz; };
        static const P p[] = { { 90, -3, 420, -3, 2600, 6, 1.1, 4200 }, { 110, -5, 500, -2, 2300, 8, 0.9, 5200 }, { 80, 0, 600, -1, 1900, 4, 1.2, 3600 },
                               { 120, -4, 350, -2, 3400, 7, 1.3, 5600 }, { 100, -6, 300, -5, 1500, 7, 0.8, 4800 } };
        const auto& q = p[clampv (profile, 0, 4)]; const double f = bandHz (band);
        const auto bell = [&] (double hz, double w) { const double o = std::log2 (f / hz) / w; return std::exp (-0.5 * o * o); };
        const double strings = -4.5 * std::max (0.0, std::log2 (f / 150)); // natural fall of a plucked string's partials
        return strings + q.lowDb / (1 + std::pow (f / q.lowHz, 3)) + q.scoopDb * bell (q.scoopHz, 0.7) + q.peakDb * bell (q.peakHz, q.peakQ)
               - 3 * std::log2 (1 + std::pow (f / q.rollHz, 3));
    }
    void prepare (double sr)
    {
        fs = sr;
        for (int i = 0; i < kBands; ++i) { an[(size_t) i].bandpass (bandHz (i), 2.9, fs); eq[(size_t) i].reset(); g[(size_t) i] = 1e9; }
        for (int k = 0; k < kBands; ++k) { Biquad b; b.peak (bandHz (k), kQ, 6, fs); for (int i = 0; i < kBands; ++i) overlap[(size_t) i][(size_t) k] = b.magDb (bandHz (i), fs) / 6; }
        cv = -1;
    }
    void startAnalysis() { request.store (true); }
    /** Progress 0..1 while analysing, 1 when a measurement is stored, -1 when nothing has been measured. */
    double progress() const { return prog.load(); }
    std::array<float, kBands> measured() const { std::array<float, kBands> r; for (int i = 0; i < kBands; ++i) r[(size_t) i] = meas[(size_t) i].load(); return r; }
    void setMeasured (const float* v, bool valid) { for (int i = 0; i < kBands; ++i) meas[(size_t) i].store (valid ? v[i] : 0.0f); prog.store (valid ? 1.0f : -1.0f); version.fetch_add (1); }

    /** Correction in dB for one band, before Amount. */
    static void curve (const float* m, int profile, double smooth, double* out)
    {
        double d[kBands], mean = 0, wsum = 0;
        for (int i = 0; i < kBands; ++i) { d[i] = reference (profile, i) - m[i]; const double w = i >= 2 && i <= 13 ? 1 : 0.2; mean += d[i] * w; wsum += w; }
        for (auto& v : d) v = clampv (v - mean / wsum, -14.0, 14.0);
        const double sigma = 0.35 + smooth * 3.0;
        for (int i = 0; i < kBands; ++i)
        {
            double s = 0, w = 0;
            for (int k = 0; k < kBands; ++k) { const double x = (k - i) / sigma, e = std::exp (-0.5 * x * x); s += d[k] * e; w += e; }
            out[i] = s / w;
        }
    }
    void setControls (int profile, double amount, double smooth)
    {
        const int ver = version.load();
        if (profile == cp && amount == ca && smooth == cs && ver == cv) return;
        cp = profile; ca = amount; cs = smooth; cv = ver;
        double t[kBands] {}; 
        if (prog.load() >= 1.0f) { float m[kBands]; for (int i = 0; i < kBands; ++i) m[i] = meas[(size_t) i].load(); curve (m, profile, smooth, t); }
        // neighbouring bells overlap: refine their gains until the sum hits the curve
        double x[kBands]; std::copy (t, t + kBands, x);
        for (int it = 0; it < 60; ++it)
        {
            double y[kBands];
            for (int i = 0; i < kBands; ++i) { y[i] = 0; for (int k = 0; k < kBands; ++k) y[i] += x[k] * overlap[(size_t) i][(size_t) k]; }
            for (int i = 0; i < kBands; ++i) x[i] = clampv (x[i] + 0.6 * (t[i] - y[i]), -16.0, 16.0);
        }
        for (int i = 0; i < kBands; ++i) target[(size_t) i] = x[i] * amount;
    }
    void updateFilters() // called at control rate; glides so the match never clicks
    {
        for (int i = 0; i < kBands; ++i)
        {
            auto& c = g[(size_t) i]; const double t = target[(size_t) i];
            if (c > 1e8) c = t; else if (std::abs (c - t) < 1e-4) { if (c == t) continue; c = t; } else c += 0.03 * (t - c);
            eq[(size_t) i].peak (bandHz (i), kQ, c, fs);
        }
    }
    double process (double x) { for (auto& b : eq) x = b.process (x); return x; }

    void analyse (double x)
    {
        if (request.exchange (false)) { active = true; seconds = 0; wall = 0; for (auto& a : acc) a = 0; for (auto& a : an) a.reset(); level.set (0.002, 0.15, fs); level.reset(); prog.store (0); }
        if (! active) return;
        const bool playing = level.process (x) > 0.003;
        wall += 1 / fs;
        for (int i = 0; i < kBands; ++i) { const double y = an[(size_t) i].process (x); if (playing) acc[(size_t) i] += y * y; }
        if (playing) seconds += 1 / fs;
        if (++tick >= 1024) { tick = 0; prog.store ((float) std::min (0.99, seconds / kNeed)); }
        if (seconds >= kNeed)
        {
            for (int i = 0; i < kBands; ++i) meas[(size_t) i].store ((float) (10 * std::log10 (acc[(size_t) i] / (seconds * fs) + 1e-12)));
            active = false; prog.store (1); version.fetch_add (1);
        }
        else if (wall > 40) { active = false; prog.store (-1); version.fetch_add (1); } // nothing was played
    }
    static constexpr double kNeed = 6.0;
private:
    static constexpr double kQ = 2.05; std::array<std::array<double, kBands>, kBands> overlap {};
    double fs = 48000, seconds = 0, wall = 0; bool active = false; int tick = 0;
    std::array<Biquad, kBands> an, eq; std::array<double, kBands> acc {}, target {}, g {};
    std::array<std::atomic<float>, kBands> meas {}; std::atomic<float> prog { -1.0f }; std::atomic<bool> request { false }; std::atomic<int> version { 0 };
    int cp = -1, cv = -1; double ca = -1, cs = -1; Follower level;
};

/** Measures the loudest playing and moves the input gain until it sits on the target. */
class AutoInput
{
    double fs = 48000, gainDb = 0, peak = 0, ms = 0, rmsMax = 0, decay = 1, rmsC = 0, lin = 1; int n = 0, heard = 0; bool wasOn = false;
public:
    std::atomic<float> current { 0 }, recall { 1000 };
    void prepare (double sr) { fs = sr; decay = std::exp (-1 / (25.0 * fs)); rmsC = tauCoef (0.05, fs); peak = ms = rmsMax = 0; heard = 0; lin = dbToGain (gainDb); }
    void clear() { gainDb = 0; lin = 1; peak = ms = rmsMax = 0; heard = 0; current.store (0); }
    double process (double x, bool on, double targetDb, int detect)
    {
        const double r = recall.load (std::memory_order_relaxed);
        if (r < 999) { gainDb = r; recall.store (1000); peak = rmsMax = 0; heard = 0; }
        const double a = std::abs (x);
        peak = std::max (a, peak * decay); ms += rmsC * (a * a - ms); rmsMax = std::max (ms, rmsMax * decay * decay);
        if (a > 0.004) heard = std::min (heard + 1, 1 << 28);
        if (++n >= 64)
        {
            n = 0;
            if (on && peak > 0.006 && heard > fs * 0.01)
            {
                const double p = gainToDb (peak), q = gainToDb (std::sqrt (rmsMax)) + 11; // a hard strum's crest factor
                const double level = detect == 0 ? p : detect == 1 ? q : 0.5 * (p + q);
                double err = clampv (targetDb - level, -30.0, 30.0) - gainDb;
                if (std::abs (err) > 1.0) // dead band keeps the gain still once it has settled
                {
                    const double playing = std::sqrt (ms) > std::sqrt (rmsMax) * 0.25 ? 1 : 0;
                    const double rate = err < 0 ? 0.03 : 0.006 * playing; // down fast, up only while playing
                    gainDb += clampv (err * rate, -0.5, 0.05);
                }
            }
            current.store ((float) (on ? gainDb : 0));
        }
        lin += 0.002 * ((on ? dbToGain (gainDb) : 1.0) - lin);
        return x * lin;
    }
    /** Smooth ceiling: linear to -4 dB, never above 0 dBFS. */
    static double guard (double x)
    { constexpr double k = 0.63; const double a = std::abs (x); if (a <= k) return x; return std::copysign (k + (1 - k) * std::tanh ((a - k) / (1 - k)), x); }
};

class Gate
{
    double fs = 48000, env = 0, g = 0, relC = 0, slow = 0; int holdLeft = 0; bool open = false; OnePole hp; Follower quick, body;
public:
    std::atomic<float> gain { 1 };
    void prepare (double sr) { fs = sr; hp.set (70, fs); quick.set (0.0001, 0.005, fs); body.set (0.004, 0.09, fs); reset(); }
    void reset() { g = 0; open = false; holdLeft = 0; hp.reset(); quick.reset(); body.reset(); }
    /** `floor`, `attC`, `relC` are precomputed at control rate. */
    struct Set { double openAt = 0, closeAt = 0, attack = 1, release = 1, floor = 0; int hold = 0; };
    static Set make (double thr, double att, double rel, double hold, double hyst, double range, double fs)
    { return { dbToGain (thr), dbToGain (thr - hyst), tauCoef (att * 0.0004, fs), std::exp (-1 / (rel * 0.001 / 4.6 * fs)), dbToGain (-range), (int) (std::max (8.0, hold) * 0.001 * fs) }; }
    double process (double x, const Set& s)
    {
        const double e = quick.process (hp.hp (x)), b = body.process (x);
        if (e > s.openAt) { open = true; holdLeft = s.hold; }
        else if (e > s.closeAt && open) holdLeft = s.hold;
        else if (holdLeft > 0) holdLeft -= e < b * 0.05 ? 4 : 1; // a hand-stopped string collapses: use up the hold faster
        else open = false;
        if (open) g += s.attack * (1 - g);
        else { double r = s.release; if (e < b * 0.05) r = r * r; g = s.floor + (g - s.floor) * r; }
        return x * g;
    }
    double level() const { return g; }
    void publish() { gain.store ((float) g); }
};

/** Palm-mute aware tightening and pick enhancement ahead of the amp. */
class Chug
{
    double fs = 48000, tr = 0, pm = 0, tight = 0, upC = 0, dnC = 0, pmUp = 0, pmDn = 0;
    Follower fast, slow, lowE, highE; Biquad lowSplit, bite, edge, hf; OnePole lf, tightHp;
public:
    struct Set { double amount = 0, attack = 0, tight = 0, low = 1, sens = 0.5; };
    std::atomic<float> palm { 0 };
    void prepare (double sr)
    {
        fs = sr; fast.set (0.0002, 0.012, fs); slow.set (0.012, 0.07, fs); lowE.set (0.002, 0.05, fs); highE.set (0.0005, 0.035, fs);
        lowSplit.lowpass (190, 0.5, fs); hf.highpass (1300, 0.707, fs); lf.set (260, fs); tightHp.set (55, fs);
        upC = tauCoef (0.0006, fs); dnC = tauCoef (0.022, fs); pmUp = tauCoef (0.006, fs); pmDn = tauCoef (0.05, fs); reset(); setFreq (1100);
    }
    void reset() { tr = pm = 0; for (auto* f : { &fast, &slow, &lowE, &highE }) f->reset(); lowSplit.reset(); bite.reset(); edge.reset(); hf.reset(); lf.reset(); tightHp.reset(); }
    void setFreq (double hz) { bite.bandpass (hz, 0.75, fs); edge.bandpass (std::min (hz * 2.6, 7500.0), 0.9, fs); }
    double process (double x, const Set& s)
    {
        const double f = fast.process (x), sl = slow.process (x);
        const double jump = gainToDb (f + 1e-5) - gainToDb (sl + 1e-5), need = 11 - 9 * s.sens;
        const double t = f > 0.004 ? smoothstep ((jump - need) / 6) : 0;
        tr += (t > tr ? upC : dnC) * (t - tr);
        // palm mute: lots of low string, highs already gone
        const double le = lowE.process (lf.lp (x)), he = highE.process (hf.process (x));
        const double ratio = gainToDb ((le + 1e-5) / (he + 1e-5)), limit = 18 - 16 * s.sens;
        const double p = le > 0.0012 ? smoothstep ((ratio - limit) / 6) : 0;
        pm += (p > pm ? pmUp : pmDn) * (p - pm);

        const double low = lowSplit.process (x), rest = x - low;
        const double squeeze = 1 / (1 + s.tight * (1.2 + 1.6 * pm) * le * 9);
        const double thump = 1 + 0.5 * pm * tr * s.attack;     // keeps the hit of a mute while its tail is held back
        double l = low * squeeze * thump;
        l = l * (1 - 0.55 * s.tight) + tightHp.hp (l) * (0.55 * s.tight);
        const double b = bite.process (x), e = edge.process (x);
        const double y = l * s.low + rest + b * (0.9 + s.attack * tr * 2.6) + e * s.attack * tr * (2.2 + pm);
        return x + s.amount * (y - x);
    }
    void publish() { palm.store ((float) pm); }
};
}
