#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace vx
{
constexpr double kPi = 3.14159265358979323846;
inline double dbToGain (double db) { return std::pow (10.0, db * 0.05); }
inline double gainToDb (double g)  { return 20.0 * std::log10 (std::max (g, 1e-9)); }
template <class T> T clampv (T x, T lo, T hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline double smoothstep (double x) { x = clampv (x, 0.0, 1.0); return x * x * (3.0 - 2.0 * x); }

/** One-pole smoothing coefficient that reaches 63 % in `seconds`. */
inline double tauCoef (double seconds, double fs) { return 1.0 - std::exp (-1.0 / (std::max (seconds, 1e-6) * fs)); }

/** Gain that ramps linearly to its target, so level changes never click. */
struct Ramp
{
    double v = 0, step = 0; int left = 0;
    void reset (double x) { v = x; step = 0; left = 0; }
    void to (double target, int samples) { left = std::max (1, samples); step = (target - v) / left; }
    double next() { if (left > 0) { v += step; --left; } return v; }
};

/** Follows a level: separate attack and release. */
struct Follower
{
    double a = 1, r = 1, e = 0;
    void set (double attackSec, double releaseSec, double fs) { a = tauCoef (attackSec, fs); r = tauCoef (releaseSec, fs); }
    double process (double x) { x = std::abs (x); e += (x > e ? a : r) * (x - e); return e; }
    void reset() { e = 0; }
};

struct OnePole // topology-preserving low-pass; hp() gives the complement
{
    double g = 0, s = 0;
    void set (double hz, double fs) { const double w = std::tan (kPi * clampv (hz, 0.01, fs * 0.49) / fs); g = w / (1 + w); }
    double lp (double x) { const double v = (x - s) * g, y = v + s; s = y + v; return y; }
    double hp (double x) { return x - lp (x); }
    void reset() { s = 0; }
};

/** Transposed direct form II biquad (RBJ designs). */
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double process (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void reset() { z1 = z2 = 0; }
    void norm (double B0, double B1, double B2, double A0, double A1, double A2)
    { b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; }
    static double lim (double f, double fs) { return clampv (f, 5.0, fs * 0.47); }
    void lowpass (double f, double q, double fs)
    { const double w = 2 * kPi * lim (f, fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q); norm ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al); }
    void highpass (double f, double q, double fs)
    { const double w = 2 * kPi * lim (f, fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q); norm ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al); }
    void bandpass (double f, double q, double fs) // 0 dB peak
    { const double w = 2 * kPi * lim (f, fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q); norm (al, 0, -al, 1 + al, -2 * c, 1 - al); }
    void peak (double f, double q, double db, double fs)
    { const double A = std::pow (10, db / 40), w = 2 * kPi * lim (f, fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
      norm (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A); }
    void shelf (double f, double db, bool high, double fs)
    { const double A = std::pow (10, db / 40), w = 2 * kPi * lim (f, fs) / fs, c = std::cos (w), al = std::sin (w) / 2 * std::sqrt (2.0), s = 2 * std::sqrt (A) * al, k = high ? -1 : 1;
      norm (A * ((A + 1) - k * (A - 1) * c + s), k * 2 * A * ((A - 1) - k * (A + 1) * c), A * ((A + 1) - k * (A - 1) * c - s),
            (A + 1) + k * (A - 1) * c + s, -k * 2 * ((A - 1) + k * (A + 1) * c), (A + 1) + k * (A - 1) * c - s); }
    double magDb (double f, double fs) const
    { const std::complex<double> z = std::polar (1.0, -2 * kPi * f / fs); return gainToDb (std::abs ((b0 + b1 * z + b2 * z * z) / (1.0 + a1 * z + a2 * z * z))); }
};

/** Integer delay with a power-of-two ring. */
struct Delay
{
    std::vector<double> buf; int mask = 0, w = 0, len = 0;
    void prepare (int maxLen) { int n = 1; while (n < maxLen + 4) n <<= 1; buf.assign ((size_t) n, 0.0); mask = n - 1; w = 0; }
    void reset() { std::fill (buf.begin(), buf.end(), 0.0); }
    void push (double x) { w = (w + 1) & mask; buf[(size_t) w] = x; }
    double at (int d) const { return buf[(size_t) ((w - d) & mask)]; }
    double process (double x) { push (x); return at (len); }
    /** Cubic read, d >= 1. */
    double read (double d) const
    {
        const int i = (int) d; const double f = d - i, a = at (i - 1), b = at (i), c = at (i + 1), e = at (i + 2);
        const double c1 = 0.5 * (c - a), c2 = a - 2.5 * b + 2 * c - 0.5 * e, c3 = 0.5 * (e - a) + 1.5 * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }
};

/** In-place radix-2 FFT with a precomputed plan (no allocation when running). */
template <class T> struct FFT
{
    int n = 0; std::vector<std::complex<T>> tw; std::vector<int> rev;
    explicit FFT (int size = 0) { if (size) init (size); }
    void init (int size)
    {
        n = size; tw.resize ((size_t) n / 2); rev.assign ((size_t) n, 0);
        for (int i = 0; i < n / 2; ++i) tw[(size_t) i] = std::complex<T> ((T) std::cos (2 * kPi * i / n), (T) -std::sin (2 * kPi * i / n));
        for (int i = 1, j = 0; i < n; ++i) { int b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; rev[(size_t) i] = j; }
    }
    void run (std::complex<T>* x, bool inverse) const
    {
        for (int i = 0; i < n; ++i) if (i < rev[(size_t) i]) std::swap (x[i], x[rev[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
            for (int h = len / 2, st = n / len, i = 0; i < n; i += len)
                for (int k = 0; k < h; ++k)
                {
                    const T wr = tw[(size_t) (k * st)].real(), wi = inverse ? -tw[(size_t) (k * st)].imag() : tw[(size_t) (k * st)].imag();
                    auto& a = x[i + k]; auto& b = x[i + k + h];
                    const T br = b.real() * wr - b.imag() * wi, bi = b.real() * wi + b.imag() * wr;
                    b = { a.real() - br, a.imag() - bi }; a = { a.real() + br, a.imag() + bi };
                }
        if (inverse) for (int i = 0; i < n; ++i) x[i] /= (T) n;
    }
};
}
