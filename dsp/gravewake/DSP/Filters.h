#pragma once
#include "Core.h"
namespace gw {

struct OnePole { // lowpass
    float a = 1, z = 0;
    void set (double hz, double fs) { a = (float) (1.0 - std::exp (-2 * kPi * std::min (hz, fs * 0.49) / fs)); }
    float lp (float x) { return z += a * (x - z); }
    float hp (float x) { return x - lp (x); }
};

// Double-precision transposed direct form II; coefficients may be refreshed every control period.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    float tick (float x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return (float) y; }
    void run (float* x, int n) { for (int k = 0; k < n; ++k) x[k] = tick (x[k]); }
    void norm (double B0, double B1, double B2, double A0, double A1, double A2) { b0 = B0/A0; b1 = B1/A0; b2 = B2/A0; a1 = A1/A0; a2 = A2/A0; }
    struct W { double c, al; };
    static W w (double f, double q, double fs) { const double o = 2 * kPi * std::min (f, fs * 0.47) / fs; return { std::cos (o), std::sin (o) / (2 * q) }; }
    void lowpass  (double f, double q, double fs) { auto v = w (f, q, fs); norm ((1-v.c)/2, 1-v.c, (1-v.c)/2, 1+v.al, -2*v.c, 1-v.al); }
    void highpass (double f, double q, double fs) { auto v = w (f, q, fs); norm ((1+v.c)/2, -(1+v.c), (1+v.c)/2, 1+v.al, -2*v.c, 1-v.al); }
    void bandpass (double f, double q, double fs) { auto v = w (f, q, fs); norm (v.al, 0, -v.al, 1+v.al, -2*v.c, 1-v.al); }
    void peak (double f, double q, double db, double fs) { auto v = w (f, q, fs); const double A = std::pow (10.0, db/40); norm (1+v.al*A, -2*v.c, 1-v.al*A, 1+v.al/A, -2*v.c, 1-v.al/A); }
    void lowshelf (double f, double db, double fs) { shelf (f, db, fs, 1); }
    void highshelf (double f, double db, double fs) { shelf (f, db, fs, -1); }
private:
    void shelf (double f, double db, double fs, int s)
    {
        auto v = w (f, 0.7071, fs); const double A = std::pow (10.0, db/40), r = 2 * std::sqrt (A) * v.al, c = s * v.c;
        norm (A*((A+1)-(A-1)*c+r), s*2*A*((A-1)-(A+1)*c), A*((A+1)-(A-1)*c-r), (A+1)+(A-1)*c+r, -s*2*((A-1)+(A+1)*c), (A+1)+(A-1)*c-r);
    }
};

// tanh with first-order antiderivative anti-aliasing, so drive does not fold harshness back into the band.
struct Saturator {
    double x1 = 0, f1 = 0;
    void reset() { x1 = f1 = 0; }
    static double F (double x) { const double a = std::abs (x); return a + std::log1p (std::exp (-2 * a)) - 0.6931471805599453; }
    float tick (float xf)
    {
        const double x = xf, f = F (x), d = x - x1;
        const double y = std::abs (d) < 1e-3 ? std::tanh (0.5 * (x + x1)) : (f - f1) / d;
        x1 = x; f1 = f; return (float) y;
    }
};

// Analytic-signal single-sideband shifter (paired allpass Hilbert network).
class FrequencyShifter {
public:
    void reset() { std::memset (s, 0, sizeof s); d1 = 0; ph = 0; }
    void run (float* x, int n, double hz, double fs, float amount)
    {
        static const double A[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
        static const double B[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        for (int k = 0; k < n; ++k)
        {
            double i = x[k], q = x[k];
            for (int j = 0; j < 4; ++j) { i = ap (s[0][j], A[j] * A[j], i); q = ap (s[1][j], B[j] * B[j], q); }
            const double id = d1; d1 = i;
            ph += hz / fs; if (ph >= 1) ph -= 1; if (ph < 0) ph += 1;
            const double y = id * std::cos (2 * kPi * ph) - q * std::sin (2 * kPi * ph);
            x[k] = lerp (x[k], (float) y, amount);
        }
    }
private:
    static double ap (double* z, double a, double x) { const double y = a * (x + z[3]) - z[1]; z[1] = z[0]; z[0] = x; z[3] = z[2]; z[2] = y; return y; }
    double s[2][4][4] {}, d1 = 0, ph = 0;
};

} // namespace gw
