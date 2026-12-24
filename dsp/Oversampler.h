#pragma once
#include "Common.h"

namespace vx
{
/** Elliptic half-band design (Regalia/Mitra/Vaidyanathan allpass decomposition): returns the allpass coefficients. */
inline std::vector<double> designHalfband (int nCoef, double transition)
{
    double k = std::tan ((1 - transition * 2) * kPi / 4); k *= k;
    const double kk = std::pow (1 - k * k, 0.25), e = 0.5 * (1 - kk) / (1 + kk), e4 = e * e * e * e;
    const double q = e * (1 + e4 * (2 + e4 * (15 + 150 * e4)));
    const int order = nCoef * 2 + 1;
    std::vector<double> out;
    for (int c = 1; c <= nCoef; ++c)
    {
        double num = 0, den = 0.5;
        for (int i = 0; i < 12; ++i) num += (i & 1 ? -1 : 1) * std::pow (q, i * (i + 1)) * std::sin ((2 * i + 1) * c * kPi / order);
        for (int i = 1; i < 12; ++i) den += (i & 1 ? -1 : 1) * std::pow (q, i * i) * std::cos (2 * i * c * kPi / order);
        const double ww = num * std::pow (q, 0.25) / den, w2 = ww * ww;
        const double x = std::sqrt ((1 - w2 * k) * (1 - w2 / k)) / (1 + w2);
        out.push_back ((1 - x) / (1 + x));
    }
    return out;
}

/** Chain of polyphase IIR half-band stages. Very low delay with ~100 dB stop-band. */
class Oversampler
{
public:
    struct Path { std::array<double, 6> a {}, x {}, y {}; int n = 0;
        double run (double in) { for (int i = 0; i < n; ++i) { const double o = (in - y[(size_t) i]) * a[(size_t) i] + x[(size_t) i]; x[(size_t) i] = in; y[(size_t) i] = o; in = o; } return in; } };
    struct Half
    {
        Path p0, p1;
        void set (const std::vector<double>& c)
        { p0 = {}; p1 = {}; for (size_t i = 0; i < c.size(); ++i) { auto& p = i & 1 ? p1 : p0; p.a[(size_t) p.n++] = c[i]; } }
        void up (double in, double& a, double& b) { a = p0.run (in); b = p1.run (in); }
        double down (double a, double b) { return 0.5 * (p0.run (b) + p1.run (a)); }
        void reset() { p0.x = {}; p0.y = {}; p1.x = {}; p1.y = {}; }
    };
private:
    std::array<Half, 4> ups, downs;
    int stages = 3;
public:
    void prepare (int factor)
    {
        stages = 0; while ((1 << stages) < factor) ++stages;
        for (int s = 0; s < 4; ++s)
        {
            const auto c = s == 0 ? designHalfband (12, 0.018) : s == 1 ? designHalfband (6, 0.13) : designHalfband (4, 0.19);
            ups[(size_t) s].set (c); downs[(size_t) s].set (c);
        }
    }
    int factor() const { return 1 << stages; }
    void reset() { for (auto& h : ups) h.reset(); for (auto& h : downs) h.reset(); }

    /** Runs `f` on every oversampled sample. */
    template <class F> double process (double in, F&& f)
    {
        double b[16], t[16]; b[0] = in; int n = 1;
        for (int s = 0; s < stages; ++s, n *= 2)
        {
            for (int i = 0; i < n; ++i) ups[(size_t) s].up (b[i], t[2 * i], t[2 * i + 1]);
            std::copy (t, t + 2 * n, b);
        }
        for (int i = 0; i < n; ++i) b[i] = f (b[i]);
        for (int s = stages - 1; s >= 0; --s) { n /= 2; for (int i = 0; i < n; ++i) b[i] = downs[(size_t) s].down (b[2 * i], b[2 * i + 1]); }
        return b[0];
    }
};
}
