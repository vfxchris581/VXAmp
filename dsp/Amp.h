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
    /** Root of a falling function: secant steps from a nearby guess, kept inside the bracket. */
    template <class F> static double root (const F& f, double a, double b, double guess)
    {
        double x0 = clampv (guess, a, b), f0 = f (x0); if (f0 == 0) return x0; (f0 > 0 ? a : b) = x0; double x1 = clampv (x0 + 0.3 * f0, a, b);
        for (int k = 0; k < 60; ++k)
        {
            const double f1 = f (x1); if (std::abs (f1) < 1e-15) return x1; (f1 > 0 ? a : b) = x1; if (b - a < 1e-16) return x1;
            double x = f1 != f0 ? x1 - f1 * (x1 - x0) / (f1 - f0) : a; if (! (x > a && x < b)) x = 0.5 * (a + b); x0 = x1; f0 = f1; x1 = x;
        }
        return x1;
    }
    double neighbour = 0; // plate current of the neighbouring point
    double plate (double vgk, double vk, const StageSpec& s) // load line
    { return neighbour = root ([&] (double m) { return triodeCurrent (vgk, s.bPlus - m * s.rPlate - vk) - m; }, 0, s.bPlus / s.rPlate, neighbour); }
    double plateFollowing (double vgk, const StageSpec& s) // same, with the cathode voltage moving along
    {
        const double vg = gridCurrent (vgk) * s.rCathode;
        return neighbour = root ([&] (double m) { return triodeCurrent (vgk, s.bPlus - m * (s.rPlate + s.rCathode) - vg) - m; }, 0, s.bPlus / (s.rPlate + s.rCathode), neighbour);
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

/** Character of a power amp and its output transformer. */
struct PowerVoice { double lowCut = 0.68, feedback = 26, sag = 0.20, recover = 0.09, resHz = 88, resDb = 5.5, topHz = 2600, topDb = 3.0, edgeHz = 13500, presHz = 1500; };

/** Push-pull power stage: phase-inverter clipping, class AB pairs, supply sag, feedback loop and reactive load. */
class PowerAmp
{
    static constexpr int N = 2048; static constexpr double R = 80; // drive volts either side
    std::vector<double> pair; // push-pull transfer, normalised to supply = 1
    double sag = 1, sagUp = 0, sagDn = 0, fb = 0, presGain = 0, y1 = 0;
    OnePole inHp, presLp, resLp, otLp; Biquad resonance, topLift; Follower load; PowerVoice pv;
    static double tube (double v) { const double s = v / 3.2; return std::pow (3.2 * (s > 30 ? s : std::log1p (std::exp (s))), 1.35); }
public:
    explicit PowerAmp (const PowerVoice& v = {}) : pv (v)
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
        sagDn = tauCoef (0.012, fs); sagUp = tauCoef (pv.recover, fs);
        inHp.set (18, fs); presLp.set (pv.presHz, fs); resLp.set (95, fs); otLp.set (pv.edgeHz, fs);
        resonance.peak (pv.resHz, 0.9, pv.resDb, fs); topLift.shelf (pv.topHz, pv.topDb, true, fs); load.set (0.004, 0.06, fs); reset();
    }
    void setPresence (double p) { presGain = p; }
    void reset() { sag = 1; y1 = 0; for (auto* o : { &inHp, &presLp, &resLp, &otLp }) o->reset(); resonance.reset(); topLift.reset(); load.reset(); }
    double process (double x)
    {
        // Feedback: presence removes highs from the loop, a fixed depth network removes lows.
        const double low = resLp.lp (y1), high = presLp.hp (y1);
        const double back = y1 - pv.lowCut * low - presGain * high;
        double v = inHp.hp (x) - pv.feedback * back;
        v = 62 * std::tanh (v * 1.25 / 62); // phase inverter runs out of swing
        const double p = clampv ((v / sag + R) * (N / (2 * R)), 0.0, (double) N); const int n = (int) p;
        const double f = p - n, a = pair[(size_t) std::max (0, n - 1)], b = pair[(size_t) n], c = pair[(size_t) n + 1], d = pair[(size_t) std::min (N + 1, n + 2)];
        double y = (((0.5 * (d - a) + 1.5 * (b - c)) * f + a - 2.5 * b + 2 * c - 0.5 * d) * f + 0.5 * (c - a)) * f + b; y *= sag;
        const double target = 1 - pv.sag * std::min (1.0, load.process (y) * 1.3);
        sag += (target < sag ? sagDn : sagUp) * (target - sag);
        y1 = otLp.lp (y);
        return topLift.process (resonance.process (y1));
    }
};

struct AmpVoice
{
    std::vector<StageSpec> pre; std::vector<double> scale; // scale[i]: divider in front of stage i
    ToneStack::Parts stack; double brightHz, brightAmount, tightHz, followerClip, powerDrive, makeup, driveLo, driveHi;
    PowerVoice power {}; double midHz = 0, midQ = 0.7, midDb = 0; // voicing between preamp and power amp, 0 Hz: none
};

/** Complete amplifier: gain stages, follower, tone stack and power amp. Runs inside an oversampler. */
class Amp
{
public:
    struct Controls { double drive = 0.6, low = 0.5, mid = 0.5, high = 0.5, presence = 0.5; };
    explicit Amp (const AmpVoice& v) : voice (v), power (v.power) { for (auto& s : v.pre) stages.emplace_back (s); }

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

    // The models below are original circuits as well, each drawn for one job. They don't copy a particular product.
    /** Mid-forward grind with a big, tight low end. */
    static AmpVoice overlord()
    {
        return { { { 100e3, 1.5e3, 1e-6, 34e3, 1e6, 22e-9, 110e-12, 300 }, { 100e3, 1.5e3, 0.68e-6, 220e3, 680e3, 3.3e-9, 120e-12, 310 }, { 100e3, 39e3, 0, 270e3, 470e3, 4.7e-9, 150e-12, 310 },
                   { 150e3, 1.8e3, 1e-6, 220e3, 470e3, 6.8e-9, 140e-12, 320 }, { 100e3, 1.8e3, 0, 330e3, 470e3, 10e-9, 120e-12, 330 } }, { 1.0, 1.0, 1.0, 0.9, 0.55 },
                 { 250e3, 1e6, 25e3, 47e3, 390e-12, 22e-9, 22e-9 }, 1200, 0.5, 120, 110, 0.34, 0.70, 0.008, 1.2, { 0.75, 22, 0.14, 0.07, 102, 7.0, 3000, 1.0, 11000, 1300 }, 640, 0.75, 7.5 };
    }
    /** Fast and dry: hardly any sag, lows cut before the gain, bite around 2 kHz. */
    static AmpVoice guillotine()
    {
        return { { { 100e3, 2.7e3, 0.47e-6, 34e3, 1e6, 4.7e-9, 110e-12, 300 }, { 100e3, 2.2e3, 0.33e-6, 180e3, 680e3, 1e-9, 110e-12, 310 }, { 100e3, 27e3, 0, 220e3, 470e3, 1.5e-9, 160e-12, 310 },
                   { 150e3, 2.2e3, 0.47e-6, 270e3, 390e3, 2.2e-9, 150e-12, 330 }, { 100e3, 3.3e3, 0, 330e3, 330e3, 4.7e-9, 110e-12, 340 } }, { 1.0, 1.0, 0.9, 0.7, 0.55 },
                 { 250e3, 1e6, 50e3, 56e3, 330e-12, 22e-9, 15e-9 }, 1800, 0.7, 260, 130, 0.24, 0.91, 0.007, 1.0, { 0.55, 34, 0.05, 0.04, 118, 6.0, 3200, 2.0, 14500, 1800 }, 1900, 0.9, 5.0 };
    }
    /** Huge and loose: deep lows, scooped mids, a supply that gives way under chords. */
    static AmpVoice monarch()
    {
        return { { { 220e3, 1.8e3, 1e-6, 34e3, 1e6, 22e-9, 110e-12, 320 }, { 100e3, 1.8e3, 1e-6, 220e3, 680e3, 6.8e-9, 120e-12, 320 }, { 100e3, 39e3, 0, 330e3, 470e3, 6.8e-9, 130e-12, 320 },
                   { 220e3, 1.8e3, 1e-6, 470e3, 330e3, 4.7e-9, 120e-12, 320 } }, { 1.0, 1.0, 1.0, 0.8 },
                 { 250e3, 1e6, 25e3, 47e3, 500e-12, 20e-9, 20e-9 }, 1600, 0.9, 48, 120, 0.42, 0.85, 0.008, 1.0, { 0.80, 24, 0.32, 0.14, 76, 8.5, 2200, 4.5, 12500, 1100 }, 640, 0.5, -8.0 };
    }
    /** Doom and sludge: slow, dark, saturated down to the lowest string. */
    static AmpVoice tarPit()
    {
        return { { { 100e3, 1.5e3, 2.2e-6, 34e3, 1e6, 22e-9, 180e-12, 280 }, { 100e3, 1.5e3, 2.2e-6, 330e3, 470e3, 6.8e-9, 250e-12, 280 }, { 100e3, 1.8e3, 0, 330e3, 470e3, 10e-9, 220e-12, 270 },
                   { 100e3, 1.5e3, 2.2e-6, 470e3, 330e3, 6.8e-9, 200e-12, 270 } }, { 1.0, 1.0, 0.7, 0.45 },
                 { 250e3, 1e6, 25e3, 56e3, 250e-12, 47e-9, 22e-9 }, 900, 0.2, 28, 90, 0.55, 0.70, 0.004, 0.9, { 0.9, 26, 0.36, 0.20, 66, 8.0, 1700, -3.0, 6000, 900 }, 340, 0.6, 5.0 };
    }
    /** Hot-rodded British type: barking upper mids for thrash. */
    static AmpVoice warhead()
    {
        return { { { 100e3, 2.7e3, 0.68e-6, 34e3, 1e6, 22e-9, 110e-12, 290 }, { 100e3, 1.2e3, 0.68e-6, 270e3, 680e3, 3.3e-9, 100e-12, 290 }, { 100e3, 10e3, 0, 270e3, 470e3, 4.7e-9, 100e-12, 290 },
                   { 100e3, 1.5e3, 0.68e-6, 470e3, 470e3, 4.7e-9, 90e-12, 300 } }, { 1.0, 1.0, 0.85, 0.55 },
                 { 220e3, 1e6, 22e3, 33e3, 470e-12, 22e-9, 22e-9 }, 1000, 0.9, 85, 130, 0.38, 0.54, 0.010, 1.4, { 0.5, 24, 0.22, 0.08, 104, 3.5, 2800, 4.0, 13500, 1700 }, 1250, 0.8, 7.0 };
    }
    /** Cold and scooped: icy top, hollow middle, hard edges. */
    static AmpVoice blackIce()
    {
        return { { { 100e3, 3.3e3, 0.22e-6, 34e3, 1e6, 10e-9, 90e-12, 300 }, { 100e3, 4.7e3, 0.22e-6, 180e3, 820e3, 2.2e-9, 100e-12, 300 }, { 100e3, 47e3, 0, 220e3, 560e3, 3.3e-9, 160e-12, 300 },
                   { 220e3, 2.7e3, 0.47e-6, 270e3, 470e3, 3.3e-9, 140e-12, 320 }, { 100e3, 6.8e3, 0, 330e3, 330e3, 6.8e-9, 110e-12, 330 } }, { 1.0, 1.0, 1.0, 0.8, 0.7 },
                 { 250e3, 1e6, 10e3, 68e3, 390e-12, 33e-9, 22e-9 }, 2200, 1.0, 150, 120, 0.36, 1.62, 0.010, 1.1, { 0.4, 30, 0.10, 0.05, 92, 4.0, 3400, 6.0, 16000, 2200 }, 520, 0.45, -8.0 };
    }
    /** Dense low mids and a smooth top: a wall of rhythm guitar. */
    static AmpVoice colossus()
    {
        return { { { 100e3, 1.8e3, 1e-6, 34e3, 1e6, 22e-9, 120e-12, 310 }, { 150e3, 1.8e3, 0.68e-6, 180e3, 820e3, 4.7e-9, 160e-12, 320 }, { 100e3, 22e3, 0, 220e3, 560e3, 6.8e-9, 190e-12, 320 },
                   { 220e3, 1.5e3, 2.2e-6, 270e3, 390e3, 10e-9, 180e-12, 330 }, { 100e3, 2.2e3, 0, 330e3, 330e3, 22e-9, 170e-12, 330 } }, { 1.0, 1.0, 0.9, 0.75, 0.60 },
                 { 250e3, 1e6, 50e3, 82e3, 330e-12, 47e-9, 22e-9 }, 1400, 0.4, 78, 105, 0.32, 1.11, 0.006, 1.0, { 0.72, 28, 0.12, 0.10, 84, 5.0, 2400, -2.5, 8500, 1200 }, 260, 0.5, 6.0 };
    }

    void prepare (double sampleRate)
    {
        fs = sampleRate; for (auto& s : stages) s.prepare (fs);
        bright.set (voice.brightHz, fs); tight.set (voice.tightHz, fs); plateNode.set (22000, fs); if (voice.midHz > 0) mids.peak (voice.midHz, voice.midQ, voice.midDb, fs); power.prepare (fs); set (ctl, true);
    }
    void reset() { for (auto& s : stages) s.reset(); stack.reset(); power.reset(); bright.reset(); tight.reset(); plateNode.reset(); mids.reset(); }
    void set (const Controls& c, bool force = false)
    {
        if (! force && c.drive == ctl.drive && c.low == ctl.low && c.mid == ctl.mid && c.high == ctl.high && c.presence == ctl.presence) return;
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
        v = stack.process (v); if (voice.midHz > 0) v = mids.process (v);
        return power.process (v * voice.powerDrive) * voice.makeup;
    }
private:
    AmpVoice voice; std::vector<TriodeStage> stages; ToneStack stack; PowerAmp power; OnePole bright, tight, plateNode; Biquad mids; // plateNode: stray capacitance at the follower's grid
    Controls ctl; double fs = 0, gain = 0.1;
};

/** All amplifier models, built once. One runs at a time; a change fades out, switches and fades back in. */
class AmpBank
{
    std::vector<Amp> amps; int cur = 0; Ramp fade;
public:
    static constexpr int kModels = 9, kClassic = 8;
    static AmpVoice voice (int i) { static AmpVoice (* const v[]) () { Amp::modern, Amp::overlord, Amp::guillotine, Amp::monarch, Amp::tarPit, Amp::warhead, Amp::blackIce, Amp::colossus, Amp::classic }; return v[clampv (i, 0, kModels - 1)](); }
    static const char* about (int i) { static const char* t[] { "Five stages, tight and balanced", "Mid-forward grind, big low end", "Dry, fast and biting", "Huge lows, scooped, loose", "Slow, dark doom and sludge", "Barking thrash mids", "Cold, scooped, icy top", "Dense low mids, smooth top", "Three stages, less gain" }; return t[clampv (i, 0, kModels - 1)]; }
    explicit AmpBank (int first) : cur (first) { for (int i = 0; i < kModels; ++i) amps.emplace_back (voice (i)); fade.reset (1); }
    void prepare (double fs) { for (auto& a : amps) a.prepare (fs); }
    void reset() { amps[(size_t) cur].reset(); }
    void set (const Amp::Controls& c) { amps[(size_t) cur].set (c); }
    void select (int i, bool instant, double fs) // control rate
    {
        i = clampv (i, 0, kModels - 1); if (instant) { cur = i; fade.reset (1); return; }
        if (i == cur) { if (goal == 0) { goal = 1; fade.to (1, (int) (0.02 * fs)); } return; }
        if (goal != 0) { goal = 0; fade.to (0, (int) (0.006 * fs)); } else if (fade.left == 0) { cur = i; reset(); goal = 1; fade.to (1, (int) (0.02 * fs)); }
    }
    double level() { return fade.next(); }
    double process (double x) { return amps[(size_t) cur].process (x); }
private:
    int goal = 1;
};
}
