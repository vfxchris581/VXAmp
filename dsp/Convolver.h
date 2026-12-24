#pragma once
#include "Common.h"

namespace vx
{
/** Impulse response at a known sample rate; one or two channels. */
struct Impulse { double fs = 48000; std::vector<float> l, r; bool stereo() const { return ! r.empty(); } };

/** Band-limited resampling (windowed sinc), run away from the audio thread. */
inline std::vector<float> resample (const std::vector<float>& in, double from, double to)
{
    if (std::abs (from - to) < 0.01) return in;
    const double ratio = to / from, cut = std::min (1.0, ratio) * 0.98; const int half = (int) std::ceil (48 / cut), n = (int) std::ceil (in.size() * ratio);
    std::vector<float> out ((size_t) n);
    const auto bessel = [] (double x) { double s = 1, t = 1; for (int k = 1; k < 25; ++k) { t *= (x / 2 / k) * (x / 2 / k); s += t; } return s; };
    const double beta = 10, norm = bessel (beta);
    for (int i = 0; i < n; ++i)
    {
        const double p = i / ratio; const int c = (int) p; double s = 0;
        for (int k = std::max (0, c - half); k <= std::min ((int) in.size() - 1, c + half); ++k)
        {
            const double d = p - k, w = d / (half + 1); if (std::abs (w) >= 1) continue;
            const double a = kPi * d * cut, sinc = std::abs (a) < 1e-9 ? 1 : std::sin (a) / a;
            s += in[(size_t) k] * sinc * cut * bessel (beta * std::sqrt (1 - w * w)) / norm;
        }
        out[(size_t) i] = (float) (s / ratio); // keeps the filter's gain
    }
    return out;
}

/** Trims leading silence, limits the length, fades the tail and normalises the guitar band to 0 dB. */
inline Impulse conditionImpulse (Impulse ir, double fs, double maxSeconds = 0.5)
{
    if (ir.l.empty()) ir.l.push_back (1.0f);
    if (ir.stereo()) ir.r.resize (ir.l.size(), 0.0f);
    float pk = 0; for (auto* c : { &ir.l, &ir.r }) for (auto& v : *c) { if (! std::isfinite (v)) v = 0; pk = std::max (pk, std::abs (v)); }
    if (pk <= 0) { ir.l = { 1.0f }; ir.r.clear(); pk = 1; }
    size_t start = 0; const auto level = [&] (size_t i) { return std::max (std::abs (ir.l[i]), ir.stereo() ? std::abs (ir.r[i]) : 0.0f); };
    while (start + 1 < ir.l.size() && level (start) < pk * 0.01f) ++start;
    start = start > 4 ? start - 4 : 0;
    const size_t len = std::min (ir.l.size() - start, (size_t) (maxSeconds * ir.fs));
    Impulse o; o.fs = fs;
    for (auto [src, dst] : { std::pair { &ir.l, &o.l }, std::pair { &ir.r, &o.r } })
    {
        if (src->empty()) continue;
        std::vector<float> t (src->begin() + (long) start, src->begin() + (long) (start + len));
        const size_t fade = std::min (t.size() / 8, (size_t) (0.02 * ir.fs));
        for (size_t i = 0; i < fade; ++i) t[t.size() - 1 - i] *= (float) i / (float) fade;
        *dst = resample (t, ir.fs, fs);
    }
    double e = 0; int n = 0; // average level, evenly weighted per octave, 90 Hz .. 5 kHz
    for (double f = 90; f < std::min (5000.0, fs * 0.45); f *= 1.05, ++n)
        for (auto* c : { &o.l, &o.r }) if (! c->empty())
        {
            std::complex<double> s = 0, z = std::polar (1.0, -2 * kPi * f / fs), p = 1;
            for (auto v : *c) { s += (double) v * p; p *= z; }
            e += std::norm (s) / (o.stereo() ? 2 : 1);
        }
    const float g = (float) (1 / std::sqrt (e / n + 1e-20));
    for (auto* c : { &o.l, &o.r }) for (auto& v : *c) v *= g;
    return o;
}

/** Zero-latency partitioned convolution, mono in, stereo out. Everything is allocated when it is constructed. */
class Convolver
{
    static constexpr int P = 128, N = 2 * P;
    using C = std::complex<float>;
    FFT<float> fft { N }; int parts = 0, pos = 0, slot = 0; bool st = false;
    std::vector<float> headL, headR, in, hist, outL, outR; std::vector<C> HL, HR, X, work;
public:
    explicit Convolver (const Impulse& ir) : st (ir.stereo())
    {
        const auto load = [&] (const std::vector<float>& h, std::vector<float>& head, std::vector<C>& H)
        {
            head.assign (P, 0.0f); for (int i = 0; i < P && i < (int) h.size(); ++i) head[(size_t) (P - 1 - i)] = h[(size_t) i];
            H.assign ((size_t) (parts * N), C {});
            for (int p = 0; p < parts; ++p)
            {
                for (int i = 0; i < P; ++i) { const size_t k = (size_t) ((p + 1) * P + i); if (k < h.size()) H[(size_t) (p * N + i)] = h[k]; }
                fft.run (&H[(size_t) (p * N)], false);
            }
        };
        parts = std::max (0, ((int) ir.l.size() - 1) / P);
        load (ir.l, headL, HL); if (st) load (ir.r, headR, HR);
        X.assign ((size_t) (std::max (1, parts) * N), C {}); work.assign (N, C {}); in.assign (N, 0.0f); hist.assign (2 * P, 0.0f); outL.assign (P, 0.0f); outR.assign (P, 0.0f);
    }
    bool stereo() const { return st; }
    void process (float x, float& l, float& r)
    {
        hist[(size_t) pos] = hist[(size_t) (pos + P)] = x; in[(size_t) (P + pos)] = x;
        const float* h = &hist[(size_t) (pos + 1)]; float a = 0, b = 0; // oldest .. newest
        for (int i = 0; i < P; ++i) a += h[i] * headL[(size_t) i];
        a += outL[(size_t) pos];
        if (st) { for (int i = 0; i < P; ++i) b += h[i] * headR[(size_t) i]; b += outR[(size_t) pos]; } else b = a;
        l = a; r = b;
        if (++pos == P) { pos = 0; block(); }
    }
private:
    void block()
    {
        if (parts == 0) return;
        slot = (slot + parts - 1) % parts; C* x = &X[(size_t) (slot * N)];
        for (int i = 0; i < N; ++i) x[i] = in[(size_t) i];
        std::copy (in.begin() + P, in.end(), in.begin()); fft.run (x, false);
        std::fill (work.begin(), work.end(), C {});
        for (int p = 0; p < parts; ++p)
        {
            const float* a = reinterpret_cast<const float*> (&X[(size_t) (((slot + p) % parts) * N)]);
            const float* h = reinterpret_cast<const float*> (&HL[(size_t) (p * N)]); float* w = reinterpret_cast<float*> (work.data());
            if (! st) for (int i = 0; i < 2 * N; i += 2) { w[i] += a[i] * h[i] - a[i + 1] * h[i + 1]; w[i + 1] += a[i] * h[i + 1] + a[i + 1] * h[i]; }
            else
            {
                const float* q = reinterpret_cast<const float*> (&HR[(size_t) (p * N)]); // left + j right in one transform
                for (int i = 0; i < 2 * N; i += 2)
                { const float re = h[i] - q[i + 1], im = h[i + 1] + q[i]; w[i] += a[i] * re - a[i + 1] * im; w[i + 1] += a[i] * im + a[i + 1] * re; }
            }
        }
        fft.run (work.data(), true);
        for (int i = 0; i < P; ++i) { outL[(size_t) i] = work[(size_t) (P + i)].real(); outR[(size_t) i] = work[(size_t) (P + i)].imag(); }
    }
};

/** Holds the running convolver. New ones are built elsewhere, handed over without locks and cross-faded in. */
class ConvolverSlot
{
    std::atomic<Convolver*> pending { nullptr }, retired { nullptr }; Convolver* cur = nullptr; Convolver* old = nullptr; double fade = 1, step = 0.001;
public:
    ~ConvolverSlot() { delete pending.load(); delete retired.load(); delete cur; delete old; }
    void prepare (double fs) { step = 1 / (0.03 * fs); }
    void give (std::unique_ptr<Convolver> c) { collect(); delete pending.exchange (c.release()); }
    void collect() { delete retired.exchange (nullptr); } // non-audio threads only
    void control() // audio thread, control rate
    {
        if (old != nullptr && fade >= 1) { Convolver* expected = nullptr; if (retired.compare_exchange_strong (expected, old)) old = nullptr; }
        if (old == nullptr) if (auto* n = pending.exchange (nullptr)) { old = cur; cur = n; fade = old ? 0 : 1; }
    }
    void process (float x, float& l, float& r)
    {
        if (cur == nullptr) { l = r = x; return; }
        cur->process (x, l, r);
        if (fade < 1 && old != nullptr) { float a, b; old->process (x, a, b); const float w = (float) smoothstep (fade); l = a + w * (l - a); r = b + w * (r - b); fade += step; }
    }
};
}
