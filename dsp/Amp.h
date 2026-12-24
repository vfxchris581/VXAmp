#pragma once
#include "Oversampler.h"
#include <mutex>

namespace vx
{
/** Plate current of a 12AX7 (Koren's equations), amperes. */
inline double triodeCurrent (double vgk, double vpk)
{
    if (vpk <= 0) return 0;
    constexpr double mu = 100, ex = 1.4, kg1 = 1060, kp = 600, kvb = 300;
    const double t = kp * (1 / mu + vgk / std::sqrt (kvb + vpk * vpk));
    const double e1 = vpk / kp * (t > 40 ? t : std::log1p (std::exp (t)));
    return 2 * std::pow (e1, ex) / kg1;
}
/** Grid current once the grid approaches the cathode voltage. */
inline double gridCurrent (double vgk)
{
    const double s = (vgk + 0.1) / 0.12, v = 0.12 * (s > 40 ? s : std::log1p (std::exp (s)));
    return std::pow (v, 1.5) / 2000;
}

struct StageSpec
{
    double rPlate, rCathode, cCathode; // cCathode = 0: unbypassed
    double rSource, rGrid, cCoupling;  // network that feeds the grid
    double cMiller, bPlus;
};

/** Solved operating curves of one stage: open-circuit grid voltage -> actual grid voltage and plate current. */
class StageTable
{
    static constexpr int N = 4096; static constexpr double lo = -24, hi = 72;
    struct Node { double g, dg, i, di; };
    std::vector<Node> t;
public:
    double iq = 0, vkq = 0; // idle current and cathode voltage
    explicit StageTable (const StageSpec& s)
    {
        const double rth = s.rSource * s.rGrid / (s.rSource + s.rGrid);
        // idle point: Vgk = -Ip Rk
        double a = 0, b = 0.02;
        for (int k = 0; k < 80; ++k) { const double m = (a + b) / 2; (plate (-m * s.rCathode, m * s.rCathode, s) > m ? a : b) = m; }
        iq = a; vkq = a * s.rCathode;
        t.resize (N + 1); double g = lo - 1;
        for (int n = 0; n <= N; ++n)
        {
            const double e = lo + (hi - lo) * n / N;
            if (s.cCathode > 0) { g = grid (e, rth); t[(size_t) n].g = g; t[(size_t) n].i = plate (g, vkq, s); continue; }
            // Unbypassed cathode: it follows the current instantly. e(g) rises at least as fast as g, so the
            // next root lies within one step of the previous one; regula falsi (Illinois) closes in at once.
            double ip = 0; const auto f = [&] (double v) { ip = plateFollowing (v, s); return v + rth * gridCurrent (v) + (ip + gridCurrent (v)) * s.rCathode - e; };
            double x0 = g - 1e-6, x1 = g + (n ? (hi - lo) / N : 2) + 1e-6, f0 = f (x0), f1 = f (x1);
            for (int k = 0; k < 40 && x1 - x0 > 1e-9; ++k)
            {
                const double m = clampv ((x0 * f1 - x1 * f0) / (f1 - f0), x0, x1), fm = f (m); g = m;
                if (std::abs (fm) < 1e-8) break;
                if (fm < 0) { x0 = m; f0 = fm; f1 *= 0.5; } else { x1 = m; f1 = fm; f0 *= 0.5; }
            }
            f (g); t[(size_t) n].g = g + (ip + gridCurrent (g)) * s.rCathode; t[(size_t) n].i = ip;
        }
        for (int n = 0; n <= N; ++n) // slopes for Hermite interpolation
        {
            const auto& p = t[(size_t) std::max (0, n - 1)]; const auto& q = t[(size_t) std::min (N, n + 1)];
            const double h = n == 0 || n == N ? 1 : 0.5;
            t[(size_t) n].dg = (q.g - p.g) * h; t[(size_t) n].di = (q.i - p.i) * h;
        }
    }
    void lookup (double e, double& g, double& i) const
    {
        const double x = clampv ((e - lo) * (N / (hi - lo)), 0.0, N - 1e-6);
        const int n = (int) x; const double f = x - n, f2 = f * f, f3 = f2 * f;
        const auto& a = t[(size_t) n]; const auto& b = t[(size_t) n + 1];
        const double h01 = 3 * f2 - 2 * f3, h00 = 1 - h01, h10 = f3 - 2 * f2 + f, h11 = f3 - f2;
        g = h00 * a.g + h10 * a.dg + h01 * b.g + h11 * b.dg;
        i = h00 * a.i + h10 * a.di + h01 * b.i + h11 * b.di;
    }
    /** Tables depend only on the component values, so all amplifiers share them. */
    static std::shared_ptr<const StageTable> get (const StageSpec& s)
    {
        static std::mutex m; static std::vector<std::pair<StageSpec, std::shared_ptr<const StageTable>>> cache; const std::lock_guard<std::mutex> lock (m);
        for (auto& c : cache) if (std::memcmp (&c.first, &s, sizeof (s)) == 0) return c.second;
        cache.emplace_back (s, std::make_shared<const StageTable> (s)); return cache.back().second;
    }
private:
    static double plate (double vgk, double vk, const StageSpec& s) // load line
    {
        double a = 0, b = s.bPlus / s.rPlate;
        for (int k = 0; k < 50; ++k) { const double m = (a + b) / 2; (triodeCurrent (vgk, s.bPlus - m * s.rPlate - vk) > m ? a : b) = m; }
        return a;
    }
    static double plateFollowing (double vgk, const StageSpec& s) // same, with the cathode voltage moving along
    {
        const double vg = gridCurrent (vgk) * s.rCathode; double a = 0, b = s.bPlus / (s.rPlate + s.rCathode);
        for (int k = 0; k < 40; ++k) { const double m = (a + b) / 2; (triodeCurrent (vgk, s.bPlus - m * (s.rPlate + s.rCathode) - vg) > m ? a : b) = m; }
        return a;
    }
    static double grid (double e, double rth)
    {
        if (e < -3) return e;
        double a = -4, b = std::max (e, 0.0) + 0.5;
        for (int k = 0; k < 50; ++k) { const double m = (a + b) / 2; (m + rth * gridCurrent (m) < e ? a : b) = m; }
        return a;
    }
};

/** One triode gain stage with coupling capacitor, grid conduction (bias shift, blocking) and cathode dynamics. */
class TriodeStage
{
    StageSpec sp; std::shared_ptr<const StageTable> tab;
    double vc = 0, vk = 0, dtCc = 0, dtCk = 0, div = 1, gl = 1, rth = 1; OnePole miller;
public:
    explicit TriodeStage (const StageSpec& s) : sp (s), tab (StageTable::get (s)) {}
    void prepare (double fs)
    {
        dtCc = 1 / (fs * sp.cCoupling); dtCk = sp.cCathode > 0 ? 1 / (fs * sp.cCathode) : 0;
        div = sp.rGrid / (sp.rSource + sp.rGrid); gl = 1 / (sp.rSource + sp.rGrid); rth = sp.rSource * div;
        miller.set (1 / (2 * kPi * rth * sp.cMiller), fs); reset();
    }
    void reset() { vc = 0; vk = tab->vkq; miller.reset(); }
    /** Volts in (from the previous plate), volts out at this plate (AC, inverted). */
    double process (double vin)
    {
        const double x = vin - vc, og = miller.lp (x * div);
        double g, i;
        if (sp.cCathode > 0)
        {
            tab->lookup (og - vk, g, i);
            const double ig = (og - vk - g) / rth;
            vk += dtCk * (i + ig - vk / sp.rCathode);
            vc += dtCc * (x * gl + ig * div);
        }
        else { tab->lookup (og, g, i); vc += dtCc * (x * gl + (og - g) / rth * div); }
        return sp.rPlate * (tab->iq - i);
    }
};

/** Passive treble/mid/bass network between cathode follower and master, discretised from its component values. */
class ToneStack
{
    double b[4] {}, a[4] { 1, 0, 0, 0 }, z[3] {};
public:
    struct Parts { double r1, r2, r3, r4, c1, c2, c3; };
    /** Analogue transfer function coefficients (D. Yeh's closed form of the classic network). */
    static void analogue (const Parts& p, double t, double m, double l, double* B, double* A)
    {
        const double R1 = p.r1, R2 = p.r2, R3 = p.r3, R4 = p.r4, C1 = p.c1, C2 = p.c2, C3 = p.c3;
        B[0] = 0;
        B[1] = t * C1 * R1 + m * C3 * R3 + l * (C1 * R2 + C2 * R2) + (C1 * R3 + C2 * R3);
        B[2] = t * (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4) - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3)
             + m * (C1 * C3 * R1 * R3 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) + l * (C1 * C2 * R1 * R2 + C1 * C2 * R2 * R4 + C1 * C3 * R2 * R4)
             + l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3) + (C1 * C2 * R1 * R3 + C1 * C2 * R3 * R4 + C1 * C3 * R3 * R4);
        const double k = C1 * C2 * C3;
        B[3] = l * m * k * (R1 * R2 * R3 + R2 * R3 * R4) - m * m * k * (R1 * R3 * R3 + R3 * R3 * R4) + m * k * (R1 * R3 * R3 + R3 * R3 * R4)
             + t * k * R1 * R3 * R4 - t * m * k * R1 * R3 * R4 + t * l * k * R1 * R2 * R4;
        A[0] = 1;
        A[1] = (C1 * R1 + C1 * R3 + C2 * R3 + C2 * R4 + C3 * R4) + m * C3 * R3 + l * (C1 * R2 + C2 * R2);
        A[2] = m * (C1 * C3 * R1 * R3 - C2 * C3 * R3 * R4 + C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) + l * m * (C1 * C3 * R2 * R3 + C2 * C3 * R2 * R3)
             - m * m * (C1 * C3 * R3 * R3 + C2 * C3 * R3 * R3) + l * (C1 * C2 * R2 * R4 + C1 * C2 * R1 * R2 + C1 * C3 * R2 * R4 + C2 * C3 * R2 * R4)
             + (C1 * C2 * R1 * R4 + C1 * C3 * R1 * R4 + C1 * C2 * R3 * R4 + C1 * C2 * R1 * R3 + C1 * C3 * R3 * R4 + C2 * C3 * R3 * R4);
        A[3] = l * m * k * (R1 * R2 * R3 + R2 * R3 * R4) - m * m * k * (R1 * R3 * R3 + R3 * R3 * R4)
             + m * k * (R3 * R3 * R4 + R1 * R3 * R3 - R1 * R3 * R4) + l * k * R1 * R2 * R4 + k * R1 * R3 * R4;
    }
    void set (const Parts& p, double treble, double mid, double low, double fs)
    {
        double B[4], A[4]; analogue (p, treble, mid, low, B, A);
        const double c = 2 * fs, c2 = c * c, c3 = c2 * c; // bilinear transform
        const auto conv = [&] (const double* s, double* d)
        {
            d[0] = s[0] + s[1] * c + s[2] * c2 + s[3] * c3;
            d[1] = 3 * s[0] + s[1] * c - s[2] * c2 - 3 * s[3] * c3;
            d[2] = 3 * s[0] - s[1] * c - s[2] * c2 + 3 * s[3] * c3;
            d[3] = s[0] - s[1] * c + s[2] * c2 - s[3] * c3;
        };
        conv (B, b); conv (A, a);
        const double n = 1 / a[0]; for (auto& v : b) v *= n; for (auto& v : a) v *= n;
    }
    double process (double x)
    {
        const double y = b[0] * x + z[0];
        z[0] = b[1] * x - a[1] * y + z[1]; z[1] = b[2] * x - a[2] * y + z[2]; z[2] = b[3] * x - a[3] * y;
        return y;
    }
    void reset() { z[0] = z[1] = z[2] = 0; }
};

/** Push-pull power stage: phase-inverter clipping, class AB pairs, supply sag, feedback loop and reactive load. */
class PowerAmp
{
    static constexpr int N = 2048; static constexpr double R = 80; // drive volts either side
    std::vector<double> pair; // push-pull transfer, normalised to supply = 1
    double sag = 1, sagUp = 0, sagDn = 0, fb = 0, presGain = 0, y1 = 0;
    OnePole inHp, presLp, resLp, otLp; Biquad resonance, topLift; Follower load;
    static double tube (double v) { const double s = v / 3.2; return std::pow (3.2 * (s > 30 ? s : std::log1p (std::exp (s))), 1.35); }
public:
    PowerAmp()
    {
        pair.resize (N + 2);
        for (int n = 0; n < N + 2; ++n)
        {
            const double v = -R + 2 * R * n / N, bias = -5.0; // class AB: both tubes conduct at idle, no dead zone
            const double i = (tube (v + bias) - tube (-v + bias)) / 52.0;
            pair[(size_t) n] = i / std::pow (1 + std::pow (std::abs (i), 3.2), 1 / 3.2);
        }
    }
    void prepare (double fs)
    {
        sagDn = tauCoef (0.012, fs); sagUp = tauCoef (0.09, fs);
        inHp.set (18, fs); presLp.set (1500, fs); resLp.set (95, fs); otLp.set (13500, fs);
        resonance.peak (88, 0.9, 5.5, fs); topLift.shelf (2600, 3.0, true, fs); load.set (0.004, 0.06, fs); reset();
    }
    void setPresence (double p) { presGain = p; }
    void reset() { sag = 1; y1 = 0; for (auto* o : { &inHp, &presLp, &resLp, &otLp }) o->reset(); resonance.reset(); topLift.reset(); load.reset(); }
    double process (double x)
    {
        // Feedback: presence removes highs from the loop, a fixed depth network removes lows.
        const double low = resLp.lp (y1), high = presLp.hp (y1);
        const double back = y1 - 0.68 * low - presGain * high;
        double v = inHp.hp (x) - 26.0 * back;
        v = 62 * std::tanh (v * 1.25 / 62); // phase inverter runs out of swing
        const double p = clampv ((v / sag + R) * (N / (2 * R)), 0.0, (double) N); const int n = (int) p;
        const double f = p - n, a = pair[(size_t) std::max (0, n - 1)], b = pair[(size_t) n], c = pair[(size_t) n + 1], d = pair[(size_t) std::min (N + 1, n + 2)];
        double y = (((0.5 * (d - a) + 1.5 * (b - c)) * f + a - 2.5 * b + 2 * c - 0.5 * d) * f + 0.5 * (c - a)) * f + b; y *= sag;
        const double target = 1 - 0.20 * std::min (1.0, load.process (y) * 1.3);
        sag += (target < sag ? sagDn : sagUp) * (target - sag);
        y1 = otLp.lp (y);
        return topLift.process (resonance.process (y1));
    }
};

struct AmpVoice
{
    std::vector<StageSpec> pre; std::vector<double> scale; // scale[i]: divider in front of stage i
    ToneStack::Parts stack; double brightHz, brightAmount, tightHz, followerClip, powerDrive, makeup, driveLo, driveHi;
};

/** Complete amplifier: gain stages, follower, tone stack and power amp. Runs inside an oversampler. */
class Amp
{
public:
    struct Controls { double drive = 0.6, low = 0.5, mid = 0.5, high = 0.5, presence = 0.5; };
    explicit Amp (const AmpVoice& v) : voice (v) { for (auto& s : v.pre) stages.emplace_back (s); }

    /** Five-stage modern high-gain circuit with a cold-biased clipper. Values are original to this project. */
    static AmpVoice modern()
    {
        return { { { 100e3, 1.8e3, 0.68e-6, 34e3, 1e6, 22e-9, 110e-12, 300 },
                   { 100e3, 1.8e3, 0.68e-6, 180e3, 820e3, 2.2e-9, 110e-12, 300 },
                   { 100e3, 33e3, 0, 220e3, 560e3, 3.3e-9, 170e-12, 300 },
                   { 220e3, 1.5e3, 1e-6, 270e3, 470e3, 4.7e-9, 150e-12, 330 },
                   { 100e3, 2.7e3, 0, 330e3, 330e3, 10e-9, 120e-12, 330 } },
                 { 1.0, 1.0, 0.85, 0.75, 0.60 },
                 { 250e3, 1e6, 50e3, 47e3, 470e-12, 22e-9, 22e-9 }, 1500, 0.8, 95, 120, 0.30, 0.85, 0.006, 0.9 }; // bright Hz, bright amount, tight Hz, follower clip, power drive, makeup, drive range
    }
    /** Three-stage voice: less gain, more midrange. Used for the parallel amp. */
    static AmpVoice classic()
    {
        return { { { 100e3, 1.5e3, 1e-6, 34e3, 1e6, 22e-9, 110e-12, 280 },
                   { 100e3, 10e3, 0, 220e3, 470e3, 6.8e-9, 100e-12, 280 },
                   { 100e3, 820.0, 1e-6, 270e3, 470e3, 10e-9, 90e-12, 300 } },
                 { 1.0, 1.0, 0.9 },
                 { 250e3, 1e6, 25e3, 33e3, 470e-12, 22e-9, 22e-9 }, 1200, 0.5, 70, 140, 0.40, 0.75, 0.020, 2.0 };
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate; for (auto& s : stages) s.prepare (fs);
        bright.set (voice.brightHz, fs); tight.set (voice.tightHz, fs); plateNode.set (22000, fs); power.prepare (fs); set (ctl, true);
    }
    void reset() { for (auto& s : stages) s.reset(); stack.reset(); power.reset(); bright.reset(); tight.reset(); plateNode.reset(); }
    void set (const Controls& c, bool force = false)
    {
        if (force || c.low != ctl.low || c.mid != ctl.mid || c.high != ctl.high)
            stack.set (voice.stack, clampv (c.high, 0.0, 1.0), clampv (c.mid, 0.0, 1.0), std::exp (5.6 * (clampv (c.low, 0.0, 1.0) - 1)), fs);
        ctl = c;
        gain = voice.driveLo * std::pow (voice.driveHi / voice.driveLo, c.drive);
        power.setPresence (0.15 + 0.8 * c.presence);
    }
    /** `x` in volts at the guitar jack; returns the speaker signal, about +-1 when fully driven. */
    double process (double x)
    {
        double v = stages[0].process (x);
        const double hi = bright.hp (v);
        v = tight.hp ((v + voice.brightAmount * (1 - ctl.drive) * hi * 1.5) * gain);
        for (size_t i = 1; i < stages.size(); ++i) v = stages[i].process (v * voice.scale[i]);
        v = plateNode.lp (v);
        const double c = voice.followerClip; // the follower runs into grid conduction on one side first
        v = v > 0 ? v / std::sqrt (1 + (v / c) * (v / c)) : v / std::sqrt (1 + (v / (1.6 * c)) * (v / (1.6 * c)));
        return power.process (stack.process (v) * voice.powerDrive) * voice.makeup;
    }
private:
    AmpVoice voice; std::vector<TriodeStage> stages; ToneStack stack; PowerAmp power; OnePole bright, tight, plateNode; // plateNode: stray capacitance at the follower's grid
    Controls ctl; double fs = 0, gain = 0.1;
};
}
