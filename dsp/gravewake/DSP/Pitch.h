// Time-domain pitch shifter with correlation-aligned splices. Each time the read head has to jump, the best
// matching waveform position is searched, and the crossfade is power-corrected by the measured similarity.
// That avoids the tremolo and combing of fixed-window granular shifters.
#pragma once
#include "Filters.h"
namespace gw {

class PitchShifter {
public:
    void prepare (Arena& a, double fs_, float phase)
    {
        fs = fs_; dec = std::max (1, (int) std::floor (fs / 11000.0));
        dMin = 0.004 * fs + kChunk + 8; span = 0.062 * fs; fadeLen = 0.020 * fs; search = (int) (0.027 * fs / dec); win = (int) (0.018 * fs / dec);
        line.prepare (a, 0.13 * fs); dline.prepare (a, 0.13 * fs / dec + win + 64);
        startPhase = phase;
    }
    void reset()
    {
        ratio = 1; d0 = d1 = dMin + span * startPhase; fade = 1; corr = 1; decCount = 0; slice = 0; lastRatio = -1;
        for (auto& b : aa) b.reset();
    }
    void set (float r)
    {
        ratio = r;
        if (r != lastRatio) { lastRatio = r; const double fc = r > 1.01f ? 0.42 * fs / r : 0.42 * fs; aa[0].lowpass (fc, 0.541, fs); aa[1].lowpass (fc, 1.307, fs); }
    }
    void run (const float* in, float* out, int n)
    {
        float x[kChunk]; std::memcpy (x, in, (size_t) n * sizeof (float));
        if (ratio > 1.01f) { aa[0].run (x, n); aa[1].run (x, n); }
        const double inc = 1.0 - ratio;
        // Splice when the head would run out of buffer during the crossfade.
        if (fade >= 1 && slice == 0)     // only on control boundaries, so host block size cannot change the sound
        {
            const double need = fadeLen * std::abs (inc) + kChunk;
            if (inc < 0 && d0 < dMin + need) splice (+1);
            else if (inc > 0 && d0 > dMin + span + need) splice (-1);
        }
        slice = (slice + n) % kChunk;
        float a[kChunk], b[kChunk];
        line.read (d0, inc, a, n); d0 += inc * n;
        if (fade < 1)
        {
            line.read (d1, inc, b, n); d1 += inc * n;
            const float st = (float) (1.0 / fadeLen);
            for (int k = 0; k < n; ++k)
            {
                const float w = 0.5f - 0.5f * std::cos ((float) kPi * std::min (1.0f, fade)), v = 1 - w; fade += st;
                out[k] = (v * a[k] + w * b[k]) / std::sqrt (v * v + w * w + 2 * corr * v * w);
            }
            if (fade >= 1) d0 = d1;
        }
        else std::memcpy (out, a, (size_t) n * sizeof (float));
        line.write (x, n);
        for (int k = 0; k < n; ++k) { decAcc += x[k]; if (++decCount == dec) { const float m = decAcc / (float) dec; dline.write (&m, 1); decAcc = 0; decCount = 0; } }
    }
private:
    void splice (int dir)
    {
        // Candidate delays sit one full span away, plus or minus the search range.
        const int cur = (int) (d0 / dec), base = cur + dir * (int) (span / dec);
        const int lo = std::max ((int) (dMin / dec) + 1, base - search / 2), hi = lo + search;
        float ref[1024]; const int W = std::min (win, 1023);
        const float* r = dline.ptr (cur + W); if (cur + W > dline.capacity() - 2) { r = dline.ptr (dline.capacity() - 2); }
        float er = 1e-9f; for (int i = 0; i < W; ++i) { ref[i] = at (r, i); er += ref[i] * ref[i]; }
        float best = -2; int bi = std::clamp (base, lo, hi); float seg[2048];
        const int L = std::min (W + hi - lo + 1, 2047); { const float* s = dline.ptr (hi + W); for (int i = 0; i < L; ++i) seg[i] = at (s, i); }
        float e = 1e-9f; for (int i = 0; i < W; ++i) e += seg[i] * seg[i];
        for (int c = hi; c >= lo && hi - c + W < L; --c)     // offset hi-c into seg
        {
            const float* s = seg + (hi - c); float acc = 0;
            for (int i = 0; i < W; ++i) acc += ref[i] * s[i];
            const float q = acc / std::sqrt (er * std::max (e, 1e-9f));
            if (q > best) { best = q; bi = c; }
            e += s[W] * s[W] - s[0] * s[0];
        }
        d1 = d0 + (double) (bi - cur) * dec; corr = std::clamp (best, 0.0f, 1.0f); fade = 0;
        if (er < 1e-8f) corr = 1;
    }
    float at (const float* p, int i) const { return dline.buf[((int) (p - dline.buf) + i) & dline.mask]; }
    DelayLine line, dline; Biquad aa[2];
    double fs = 48000, d0 = 0, d1 = 0, dMin = 0, span = 0, fadeLen = 1; float ratio = 1, lastRatio = -1, fade = 1, corr = 1, decAcc = 0, startPhase = 0;
    int slice = 0, dec = 4, decCount = 0, search = 0, win = 0;
};
inline float semis (float s) { return std::pow (2.0f, s / 12.0f); }

} // namespace gw
