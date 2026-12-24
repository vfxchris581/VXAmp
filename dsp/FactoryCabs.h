#pragma once
#include "Convolver.h"

namespace vx
{
/** Factory cabinets. Each is computed from a speaker response, cone modes, and a four-speaker/one-mic geometry.
    Nothing is sampled from a commercial cabinet or impulse response. */
struct CabSpec
{
    const char* name; const char* info;
    double resHz, resDb, bodyHz, bodyDb, scoopHz, scoopDb, biteHz, biteDb, topHz, slope; // slope: dB per octave above topHz
    double angle, distance; unsigned seed; double ripple; bool stereo;
};

inline const std::vector<CabSpec>& factoryCabs()
{
    static const std::vector<CabSpec> c {
        { "Monolith 4x12",      "Oversized closed 4x12, dynamic mic just off the cap. Tight and forward.",       82, 4.5, 140, 2.0, 430, -4.5, 2700, 6.0, 5200, 34, 0.20, 0.03, 11, 2.6, false },
        { "Monolith 4x12 Dark", "Same cabinet, mic towards the cone edge. Heavier low mids, less fizz.",          82, 5.0, 170, 3.0, 520, -3.0, 2100, 3.5, 4200, 30, 0.55, 0.03, 11, 2.4, false },
        { "Obsidian 4x12",      "Stiff high-power speakers. Dry lows and a hard, clanking upper midrange.",       95, 3.0, 160, 1.0, 380, -5.5, 3300, 7.0, 5800, 38, 0.15, 0.025, 23, 3.0, false },
        { "Ironclad 4x12",      "Large birch cabinet with a big low resonance for low tunings.",                  68, 6.0, 120, 3.0, 460, -5.0, 2500, 5.0, 4800, 32, 0.25, 0.04, 37, 2.6, false },
        { "Vulture 2x12",       "Compact closed 2x12. Focused mids that cut through a dense mix.",               105, 3.5, 210, 2.5, 640, -2.0, 2200, 5.5, 5000, 30, 0.30, 0.03, 41, 2.8, false },
        { "Cathedral 4x12",     "Same style of cabinet from further back, with more air and floor reflection.",   80, 4.0, 150, 2.0, 450, -3.5, 2900, 4.5, 5600, 26, 0.35, 0.35, 53, 3.2, false },
        { "Grinder 1x15",       "Fifteen-inch speaker for bass weight. Good under a brighter amp.",              58, 6.0, 110, 4.0, 700, -2.5, 1700, 4.0, 3400, 28, 0.35, 0.04, 61, 2.2, false },
        { "Scalpel 4x12",       "Bright ribbon-and-dynamic style blend for leads and fast riffing.",               90, 2.5, 180, 1.0, 400, -3.0, 3600, 5.0, 6800, 30, 0.10, 0.05, 71, 2.4, false },
        { "Monolith Stereo",    "Two different mic positions, left and right. Wide from a single guitar.",        82, 4.5, 145, 2.2, 440, -4.0, 2600, 5.5, 5100, 32, 0.25, 0.03, 11, 2.6, true },
        { "Cathedral Stereo",   "Spaced distant pair with natural width.",                                         80, 4.0, 150, 2.0, 450, -3.5, 2800, 4.5, 5600, 26, 0.35, 0.40, 83, 3.0, true } };
    return c;
}

/** Turns a magnitude response (dB at each FFT bin) into a minimum-phase impulse. */
inline std::vector<double> minimumPhase (const std::vector<double>& db, int n)
{
    FFT<double> f (n); std::vector<std::complex<double>> x ((size_t) n);
    for (int i = 0; i <= n / 2; ++i) { x[(size_t) i] = db[(size_t) i] * std::log (10.0) / 20; if (i && i < n / 2) x[(size_t) (n - i)] = x[(size_t) i]; }
    f.run (x.data(), true);
    for (int i = 1; i < n; ++i) x[(size_t) i] = i < n / 2 ? 2.0 * x[(size_t) i].real() : i == n / 2 ? x[(size_t) i].real() : 0.0;
    x[0] = x[0].real(); f.run (x.data(), false); for (auto& v : x) v = std::exp (v); f.run (x.data(), true);
    std::vector<double> h ((size_t) n); for (int i = 0; i < n; ++i) h[(size_t) i] = x[(size_t) i].real();
    return h;
}

inline Impulse makeFactoryCab (const CabSpec& c)
{
    constexpr double fs = 48000; constexpr int N = 8192, len = 3072;
    const auto channel = [&] (double angle, unsigned variant)
    {
        unsigned r = c.seed * 2654435761u + 77; const auto rnd = [&] { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return r / 4294967296.0; };
        struct Mode { double f, q, g; }; std::vector<Mode> modes; // break-up modes of the cone and panel modes of the box
        for (int i = 0; i < 46; ++i) { const double f = 260 * std::pow (30.0, rnd()), q = 3 + 9 * rnd(); modes.push_back ({ f, q, (rnd() * 2 - 1) * c.ripple * smoothstep ((std::log2 (f) - 7.8) / 2.5) }); }
        const auto response = [&] (double ang, double extraLoss)
        {
            std::vector<double> db (N / 2 + 1);
            for (int i = 0; i <= N / 2; ++i)
            {
                const double f = std::max (4.0, i * fs / N), res = c.resHz;
                const auto bell = [&] (double hz, double g, double w) { const double o = std::log2 (f / hz) / w; return g * std::exp (-0.5 * o * o); };
                double d = -10 * std::log10 (1 + std::pow (res * 0.82 / f, 4)); // sealed box: 12 dB per octave
                d += bell (res, c.resDb, 0.33) + bell (c.bodyHz, c.bodyDb, 0.6) + bell (c.scoopHz, c.scoopDb * 0.5, 0.75) + bell (c.biteHz * (1 - 0.18 * ang), c.biteDb * (1 - 0.5 * ang), 0.62) + bell (c.biteHz * 1.75, c.biteDb * 0.6, 0.32);
                const double top = c.topHz * 1.12 * (1 - 0.3 * ang); d -= c.slope / 6 * std::log2 (1 + std::pow (f / top, 6));
                d -= (4 * ang + extraLoss) * smoothstep (std::log2 (f / 900) / 3);
                for (auto& m : modes) { const double x = m.q * (f / m.f - m.f / f); d += m.g * (1 + 0.6 * ang) / (1 + x * x); }
                db[(size_t) i] = d;
            }
            return minimumPhase (db, N);
        };
        const auto direct = response (angle, 0), others = response (1.0, 8), room = response (0.8, 14);
        std::vector<double> h ((size_t) len);
        const auto add = [&] (const std::vector<double>& s, double metres, double gain)
        {
            const double d = metres / 343 * fs; const int i0 = (int) d; const double f = d - i0;
            for (int i = 0; i + i0 + 1 < len; ++i) { h[(size_t) (i + i0)] += s[(size_t) i] * gain * (1 - f); h[(size_t) (i + i0 + 1)] += s[(size_t) i] * gain * f; }
        };
        add (direct, 0, 1); const double y = c.distance, dv = 0.02 * variant;
        for (double cx : { 0.30 + dv, 0.31 - dv, 0.43 }) { const double p = std::sqrt (cx * cx + y * y); add (others, p - y, 0.8 * (y + 0.05) / (p + 0.05)); }
        const double fl = std::sqrt (y * y + 0.7 * 0.7); add (room, fl - y, 0.55 * (y + 0.05) / (fl + 0.05)); // floor
        add (room, 0.62 + dv, 0.035); add (room, 1.05 - dv, 0.02);                                      // inside the box
        for (int i = 0; i < len; ++i) h[(size_t) i] *= 1 - smoothstep ((i - len * 0.6) / (len * 0.4));
        return std::vector<float> (h.begin(), h.end());
    };
    Impulse ir; ir.fs = fs; ir.l = channel (c.angle, 0); if (c.stereo) ir.r = channel (std::min (1.0, c.angle + 0.35), 2);
    return ir;
}
}
