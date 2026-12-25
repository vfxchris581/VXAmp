// Core building blocks: real-time-safe memory, delay lines, glides, ramps, LFOs.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
 #include <immintrin.h>
 #define GW_X86 1
#endif

namespace gw {

constexpr double kPi = 3.14159265358979323846;
constexpr int kChunk = 32;              // control-rate period; engines never see more than this many samples

inline float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }
template <class T> inline T lerp (T a, T b, T t) { return a + (b - a) * t; }
inline float clamp01 (float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

// Flush-to-zero for the lifetime of a process call, restoring the host's mode afterwards.
class DenormalGuard {
public:
#if GW_X86
    DenormalGuard() : old (_mm_getcsr()) { _mm_setcsr (old | 0x8040); }
    ~DenormalGuard() { _mm_setcsr (old); }
    unsigned old;
#elif defined(__aarch64__)
    DenormalGuard() { asm volatile ("mrs %0, fpcr" : "=r" (old)); uint64_t v = old | (1ull << 24); asm volatile ("msr fpcr, %0" :: "r" (v)); }
    ~DenormalGuard() { asm volatile ("msr fpcr, %0" :: "r" (old)); }
    uint64_t old;
#else
    DenormalGuard() {}
#endif
};

// Owns all large audio memory for one engine and can wipe it a slice at a time from the audio thread.
class Arena {
public:
    float* alloc (size_t n) { blocks.push_back ({ std::unique_ptr<float[]> (new float[n]()), n }); total += n; return blocks.back().p.get(); }
    void release() { blocks.clear(); total = 0; startClear(); }
    void startClear() { bi = 0; off = 0; }
    bool clearSome (size_t budget)        // returns true when finished
    {
        while (bi < blocks.size())
        {
            auto& b = blocks[bi];
            size_t n = std::min (budget, b.n - off);
            std::memset (b.p.get() + off, 0, n * sizeof (float));
            off += n; budget -= n;
            if (off == b.n) { ++bi; off = 0; }
            if (budget == 0) return bi >= blocks.size();
        }
        return true;
    }
    size_t bytes() const { return total * sizeof (float); }
private:
    struct Block { std::unique_ptr<float[]> p; size_t n; };
    std::vector<Block> blocks; size_t total = 0, bi = 0, off = 0;
};

// Power-of-two ring with a mirrored head so any short read is contiguous.
class DelayLine {
public:
    static constexpr int kMirror = 64;
    void prepare (Arena& a, double maxSamples)
    {
        size = 256; while (size < (int) std::ceil (maxSamples) + 2 * kMirror + 8) size <<= 1;
        mask = size - 1; buf = a.alloc ((size_t) (size + kMirror)); w = 0;
    }
    int capacity() const { return size - 2 * kMirror; }
    void write (const float* x, int n)
    {
        for (int k = 0; k < n; ++k)
        {
            buf[w] = x[k];
            if (w < kMirror) buf[size + w] = x[k];
            w = (w + 1) & mask;
        }
    }
    // Contiguous pointer to x[t-d] for the next n samples (call before writing them). Needs d >= n.
    const float* ptr (int d) const { return buf + ((w - d) & mask); }
    // Reads with a delay that starts at d and changes by inc each sample. Needs d >= n + 3.
    void read (double d, double inc, float* out, int n) const
    {
        const double fl = std::floor (d);
        if (inc == 0.0 && fl == d) { std::memcpy (out, ptr ((int) d), (size_t) n * sizeof (float)); return; }
        double pos = (double) (w + 2 * size) - d; const double step = 1.0 - inc;
        for (int k = 0; k < n; ++k, pos += step)
        {
            const int i = (int) pos; const float f = (float) (pos - i);
            const float* p = buf + ((i - 1) & mask);
            const float c1 = 0.5f * (p[2] - p[0]);
            const float c2 = p[0] - 2.5f * p[1] + 2.0f * p[2] - 0.5f * p[3];
            const float c3 = 0.5f * (p[3] - p[0]) + 1.5f * (p[1] - p[2]);
            out[k] = ((c3 * f + c2) * f + c1) * f + p[1];
        }
    }
    float* buf = nullptr; int size = 0, mask = 0, w = 0;
};

// Per-sample linear ramp towards a value set once per control period.
struct Ramp {
    float cur = 0, inc = 0; bool primed = false; float end = 0;
    void reset() { primed = false; inc = 0; }
    void set (float t) { if (! primed) { cur = end = t; primed = true; } cur = end; end = t; inc = (t - cur) / kChunk; }
    float next() { float v = cur; cur += inc; return v; }
};

// Delay length that glides between whole-sample lengths; modulation rides on top.
// At rest with no modulation it lands on an exact integer, making the read bit-exact (lossless freeze).
struct Glide {
    double cur = 0, end = 0, len = 0, target = 0, inc = 0; bool primed = false;
    void reset() { primed = false; }
    void tick (double targetSamples, double mod, double coef, double maxSlope = 0.3)
    {
        target = std::round (targetSamples);
        if (! primed) { len = target; end = len + mod; primed = true; }
        const double diff = target - len;
        if (std::abs (diff) < 0.02) len = target;
        else { double s = diff * coef; const double lim = maxSlope * kChunk; len += s > lim ? lim : s < -lim ? -lim : s; }
        cur = end; end = len + mod; inc = (end - cur) / kChunk;
    }
    double take (int n) { double s = cur; cur += inc * n; return s; }
};

struct Rng {
    uint32_t s = 0x9E3779B9u;
    explicit Rng (uint32_t seed = 1) : s (seed * 2654435761u + 0x9E3779B9u) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
    float bi() { return uni() * 2 - 1; }
};

// Sine blended with band-limited random motion, evaluated once per control period.
struct Lfo {
    double phase = 0, rphase = 0; float a = 0, b = 0, c = 0, d = 0; Rng rng { 1 }; float value = 0;
    void seed (uint32_t s, double ph) { rng = Rng (s); phase = ph; rphase = rng.uni(); a = rng.bi(); b = rng.bi(); c = rng.bi(); d = rng.bi(); }
    float tick (double hz, double fs, float randomness)
    {
        const double inc = hz * kChunk / fs;
        phase += inc; if (phase >= 1) phase -= std::floor (phase);
        rphase += inc * 1.3; if (rphase >= 1) { rphase -= std::floor (rphase); a = b; b = c; c = d; d = rng.bi(); }
        const float f = (float) rphase;
        const float c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2 * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        const float r = ((c3 * f + c2) * f + c1) * f + b;
        return value = lerp ((float) std::sin (2 * kPi * phase), r, randomness);
    }
};

} // namespace gw
