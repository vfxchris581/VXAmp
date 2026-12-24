#pragma once
#include "Common.h"

namespace vx
{
/** Pitch detector for the strobe tuner. The audio thread only writes to a ring; analysis runs elsewhere. */
class Tuner
{
    static constexpr int kRing = 1 << 14; // decimated samples
    std::vector<float> ring = std::vector<float> (kRing, 0.0f); std::atomic<int> w { 0 };
    double fs = 48000, rate = 8000; int dec = 6, phase = 0; Biquad a, b; double smooth = 0; int misses = 0;
public:
    struct Result { bool valid = false; double hz = 0, cents = 0, level = 0; int note = 0; }; // note: MIDI number
    void prepare (double sr) { fs = sr; dec = std::max (1, (int) (fs / 8000)); rate = fs / dec; a.lowpass (1500, 0.54, fs); b.lowpass (1500, 1.31, fs); phase = 0; }
    void push (double x)
    { const double y = b.process (a.process (x)); if (++phase >= dec) { phase = 0; const int i = w.load (std::memory_order_relaxed); ring[(size_t) (i & (kRing - 1))] = (float) y; w.store (i + 1, std::memory_order_release); } }

    Result analyse (double refA) // McLeod pitch method, 18 Hz .. 1.2 kHz
    {
        constexpr int W = 1100, maxLag = 460; static_assert (W + maxLag < kRing / 2, "ring too short");
        Result r; std::array<double, W + maxLag + 2> x; const int end = w.load (std::memory_order_acquire);
        double mean = 0; for (int i = 0; i < (int) x.size(); ++i) { x[(size_t) i] = ring[(size_t) ((end - (int) x.size() + i) & (kRing - 1))]; mean += x[(size_t) i]; }
        mean /= (double) x.size(); double e = 0; for (auto& v : x) { v -= mean; e += v * v; }
        r.level = std::sqrt (e / (double) x.size());
        if (r.level < 0.0006) { miss(); return r; }
        std::array<double, maxLag + 2> n {}; 
        for (int L = 0; L <= maxLag + 1; ++L) { double c = 0, m = 1e-12; for (int i = 0; i < W; ++i) { const double p = x[(size_t) i], q = x[(size_t) (i + L)]; c += p * q; m += p * p + q * q; } n[(size_t) L] = 2 * c / m; }
        int L = 1; while (L < maxLag && n[(size_t) L] > 0) ++L; // leave the zero-lag peak
        double top = 0; for (int i = L; i <= maxLag; ++i) top = std::max (top, n[(size_t) i]);
        if (top < 0.75) { miss(); return r; }
        int pk = 0; for (int i = std::max (L, 2); i <= maxLag; ++i) if (n[(size_t) i] > top * 0.93 && n[(size_t) i] >= n[(size_t) (i - 1)] && n[(size_t) i] >= n[(size_t) (i + 1)]) { pk = i; break; }
        if (! pk) { miss(); return r; }
        // refine on a multiple of the period: long lags give cent-accurate readings for low and high notes alike
        const int mult = std::max (1, (int) (maxLag / (pk + 1.0))); double period = peak (n, pk);
        for (int k = 2; k <= mult; ++k) { int c = (int) std::lround (period * k); if (c >= maxLag) break; while (c > 1 && n[(size_t) (c - 1)] > n[(size_t) c]) --c; while (c < maxLag && n[(size_t) (c + 1)] > n[(size_t) c]) ++c; const double p = peak (n, c) / k; if (std::abs (p - period) < 0.6 / k + 0.02 * period) period = p; }
        const double hz = rate / period;
        smooth = smooth > 0 && std::abs (std::log2 (hz / smooth)) < 0.02 ? smooth + 0.35 * (hz - smooth) : hz; misses = 0;
        const double m = 69 + 12 * std::log2 (smooth / refA);
        r.valid = true; r.hz = smooth; r.note = (int) std::lround (m); r.cents = 100 * (m - r.note);
        return r;
    }
private:
    void miss() { if (++misses > 4) smooth = 0; }
    template <class A> static double peak (const A& n, int i) { const double a = n[(size_t) (i - 1)], b = n[(size_t) i], c = n[(size_t) (i + 1)], d = a - 2 * b + c; return i + (std::abs (d) > 1e-12 ? clampv (0.5 * (a - c) / d, -0.5, 0.5) : 0.0); }
};
}
