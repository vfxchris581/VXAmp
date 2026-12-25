// Reverb structures: block allpass, diffuser chains, feedback delay network, sparse FIR.
#pragma once
#include "Filters.h"
namespace gw {

class Allpass {
public:
    void prepare (Arena& a, double maxSamples) { line.prepare (a, maxSamples + 64); }
    void reset() { g.reset(); }
    void tick (double samples, double mod, double coef) { g.tick (std::max (samples, (double) kChunk + 8 + std::abs (mod)), mod, coef); }
    void run (float* x, int n, float k)
    {
        float d[kChunk], v[kChunk];
        const double inc = g.inc; line.read (g.take (n), inc, d, n);
        for (int i = 0; i < n; ++i) { const float y = d[i] - k * x[i]; v[i] = x[i] + k * y; x[i] = y; }
        line.write (v, n);
    }
    DelayLine line; Glide g;
};

template <int S> class Diffuser {
public:
    void prepare (Arena& a, double fs_, const float* ms_, float maxScale)
    {
        fs = fs_; for (int i = 0; i < S; ++i) { ms[i] = ms_[i]; ap[i].prepare (a, ms[i] * maxScale * 0.001 * fs + 0.004 * fs); lfo[i].seed ((uint32_t) (i * 7 + ms_[0] * 100), i / (double) S); }
        coef = 1 - std::exp (-kChunk / (0.12 * fs));
    }
    void reset() { for (auto& a : ap) a.reset(); }
    void tick (float scale, float modMs = 0, float rate = 0.5f)
    {
        for (int i = 0; i < S; ++i) ap[i].tick (ms[i] * scale * 0.001 * fs, modMs > 0 ? lfo[i].tick (rate * (0.7 + 0.1 * i), fs, 0.5f) * modMs * 0.001 * fs : 0.0, coef);
    }
    void run (float* x, int n, float k) { for (auto& a : ap) a.run (x, n, k); }
    Allpass ap[S]; Lfo lfo[S]; float ms[S]; double fs = 48000, coef = 0;
};

template <int N> inline void hadamard (float* x)
{
    for (int h = N / 2; h > 0; h >>= 1)
        for (int i = 0; i < N; i += 2 * h)
            for (int j = i; j < i + h; ++j) { const float a = x[j], b = x[j + h]; x[j] = a + b; x[j + h] = a - b; }
    const float s = N == 16 ? 0.25f : 0.35355339059327f;
    for (int i = 0; i < N; ++i) x[i] *= s;
}

struct DecaySpec { float t60 = 2, low = 1, high = 0.4f, fLow = 220, fHigh = 5000; };

// Feedback delay network with an orthogonal matrix. Each line's loss is a mid gain times two first-order
// shelves whose magnitude can never exceed the larger band gain, so the loop is stable for any setting.
template <int N> class Fdn {
public:
    using Frame = float[N];
    void prepare (Arena& a, double fs_, double maxMs, uint32_t seed)
    {
        fs = fs_; coef = 1 - std::exp (-kChunk / (0.15 * fs));
        for (int i = 0; i < N; ++i) { line[i].prepare (a, maxMs * 0.001 * fs + 0.012 * fs); lfo[i].seed (seed + (uint32_t) i, std::fmod (i * 0.618034, 1.0)); }
    }
    void reset()
    {
        for (int i = 0; i < N; ++i) { gl[i].reset(); lp1[i] = lp2[i] = 0; }
        energy = 0; first = true;
    }
    void tick (const float* ms, float scale, const DecaySpec& d, float hold, float modMs, float modRate, const float* extraMs = nullptr)
    {
        const float free = 1 - hold;
        const float limit = energy > kLimit ? std::max (0.6f, std::sqrt (kLimit / energy)) : 1.0f;
        for (int i = 0; i < N; ++i)
        {
            const double len = std::clamp (ms[i] * scale * 0.001 * fs, (double) kChunk + 8 + modMs * 0.001 * fs, (double) line[i].capacity() - 0.011 * fs);
            const float m = lfo[i].tick (modRate * (0.75 + 0.5 * i / N), fs, 0.45f) * modMs * 0.001f * free;
            gl[i].tick (len, m * fs, coef);
            const double loop = (gl[i].len + (extraMs ? extraMs[i] * 0.001 * fs : 0.0)) / fs;
            const double k = -6.907755278982137 * loop;             // ln(10^-3) * seconds
            const double gm = std::exp (k / d.t60), glo = std::exp (k / (d.t60 * d.low)), ghi = std::exp (k / (d.t60 * d.high));
            tg[i] = (float) lerp (gm, 1.0, (double) hold) * limit;
            trl[i] = (float) ((glo / gm - 1) * free);
            trh[i] = (float) ((ghi / gm - 1) * free);
            if (first) { g[i] = tg[i]; rl[i] = trl[i]; rh[i] = trh[i]; }
            dg[i] = (tg[i] - g[i]) / kChunk; drl[i] = (trl[i] - rl[i]) / kChunk; drh[i] = (trh[i] - rh[i]) / kChunk;
        }
        first = false; settle = kChunk;
        a1 = (float) (1 - std::exp (-2 * kPi * d.fLow / fs)); a2 = (float) (1 - std::exp (-2 * kPi * std::min ((double) d.fHigh, 0.45 * fs) / fs));
    }
    struct Nop { void operator() (int, float*, int) const {} void operator() (Frame*, int) const {} };
    // inj: what enters each line; out: the line outputs (before loss). perLine and inLoop may process inside the loop.
    template <class A = Nop, class B = Nop> void process (const Frame* inj, Frame* out, int n, A&& perLine = A(), B&& inLoop = B())
    {
        Frame fr[kChunk]; float t[kChunk];
        for (int i = 0; i < N; ++i)
        {
            const double inc = gl[i].inc; line[i].read (gl[i].take (n), inc, t, n);
            perLine (i, t, n);
            for (int k = 0; k < n; ++k) fr[k][i] = t[k];
        }
        float e = 0;
        for (int k = 0; k < n; ++k)
        {
            float* x = fr[k]; float* o = out[k];
            for (int i = 0; i < N; ++i)
            {
                float v = x[i]; o[i] = v; e += v * v;
                lp1[i] += a1 * (v - lp1[i]); v += rl[i] * lp1[i];
                lp2[i] += a2 * (v - lp2[i]); v += rh[i] * (v - lp2[i]);
                x[i] = v * g[i];
                g[i] += dg[i]; rl[i] += drl[i]; rh[i] += drh[i];
            }
        }
        if ((settle -= n) <= 0) for (int i = 0; i < N; ++i) { g[i] = tg[i]; rl[i] = trl[i]; rh[i] = trh[i]; }
        acc += e; accN += n;
        if (settle <= 0) { energy = lerp (energy, acc / (float) (accN * N), 0.05f); acc = 0; accN = 0; }
        inLoop (fr, n);
        for (int k = 0; k < n; ++k) { hadamard<N> (fr[k]); for (int i = 0; i < N; ++i) fr[k][i] += inj[k][i]; }
        for (int i = 0; i < N; ++i) { for (int k = 0; k < n; ++k) t[k] = fr[k][i]; line[i].write (t, n); }
    }
    float energy = 0;
private:
    static constexpr float kLimit = 0.09f;        // mean square per line above which the loop is gently pulled below unity
    DelayLine line[N]; Glide gl[N]; Lfo lfo[N];
    float lp1[N] {}, lp2[N] {}, g[N] {}, rl[N] {}, rh[N] {}, tg[N] {}, trl[N] {}, trh[N] {}, dg[N] {}, drl[N] {}, drh[N] {};
    float a1 = 0, a2 = 1, acc = 0; int accN = 0, settle = 0; double fs = 48000, coef = 0; bool first = true;
};

// Sign patterns (rows of a Hadamard matrix) used to inject and collect decorrelated stereo.
inline float walsh (int row, int col) { int v = row & col, p = 0; while (v) { p ^= v & 1; v >>= 1; } return p ? -1.0f : 1.0f; }

template <int N> inline void inject (const float* l, const float* r, float (*inj)[N], int n, float g)
{
    for (int k = 0; k < n; ++k)
        for (int i = 0; i < N; ++i) inj[k][i] = g * walsh (3, i >> 1) * ((i & 1) ? r[k] : l[k]);
}
template <int N> inline void collect (const float (*fr)[N], float* l, float* r, int n, float g)
{
    static const auto s = [] { struct T { float l[N], r[N]; } t {}; for (int i = 0; i < N; ++i) { t.l[i] = walsh (5, i) * ((i & 1) ? 0.55f : 1.0f); t.r[i] = walsh (6, i) * ((i & 1) ? 1.0f : 0.55f); } return t; }();
    for (int k = 0; k < n; ++k)
    {
        float a = 0, b = 0; for (int i = 0; i < N; ++i) { a += s.l[i] * fr[k][i]; b += s.r[i] * fr[k][i]; }
        l[k] = a * g; r[k] = b * g;
    }
}

// Sparse FIR: up to MaxTaps integer taps routed to G output groups. A new tap layout is built off-line
// into the spare set and crossfaded in, so geometry and envelopes can be automated without clicks.
template <int MaxTaps, int G> class SparseFir {
public:
    struct Set { int start[G + 1] {}; int d[MaxTaps] {}; float g[MaxTaps] {}; };
    void reset() { fade = 1; hasSet = false; }
    bool ready() const { return fade >= 1; }
    Set& spare() { return sets[1 - active]; }
    void commit (double fs, float ms = 35) { active = 1 - active; if (! hasSet) { hasSet = true; fade = 1; } else { fade = 0; step = (float) (1.0 / (ms * 0.001 * fs)); } }
    // The input block must already have been written to its line. src picks the input line per group.
    template <class Src> void process (Src&& src, float (*out)[kChunk], int n)
    {
        for (int b = 0; b < G; ++b) std::memset (out[b], 0, (size_t) n * sizeof (float));
        if (fade >= 1) { run (sets[active], src, out, n); return; }
        float o[G][kChunk]; std::memset (o, 0, sizeof o);
        float t[G][kChunk]; std::memset (t, 0, sizeof t);
        run (sets[1 - active], src, o, n); run (sets[active], src, t, n);
        for (int k = 0; k < n; ++k)
        {
            const float f = std::min (1.0f, fade), w = f * f * (3 - 2 * f); fade += step;
            for (int b = 0; b < G; ++b) out[b][k] = lerp (o[b][k], t[b][k], w);
        }
    }
private:
    template <class Src> static void run (const Set& s, Src&& src, float (*out)[kChunk], int n)
    {
        for (int b = 0; b < G; ++b)
        {
            const DelayLine& l = src (b); float* o = out[b];
            for (int t = s.start[b]; t < s.start[b + 1]; ++t)
            {
                const float* x = l.ptr (s.d[t] + n); const float g = s.g[t];
                for (int k = 0; k < n; ++k) o[k] += g * x[k];
            }
        }
    }
    Set sets[2]; int active = 0; float fade = 1, step = 0; bool hasSet = false;
};

} // namespace gw
