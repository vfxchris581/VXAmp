#pragma once
#include "Common.h"
#include "ToneModules.h"
#include "fx/PostFx.h"

namespace vx
{
/** Finds the note being played (as a MIDI number) from the clean guitar. Works for single notes and power chords. */
class NoteTracker
{
    static constexpr int kRing = 1024, W = 480, kLag = 205; std::array<float, kRing> ring {}; double rate = 6000; int dec = 8, phase = 0, w = 0, wait = 0; Biquad a, b;
public:
    double note = -1; // -1: nothing found yet
    void prepare (double fs) { dec = std::max (1, (int) std::lround (fs / 6000)); rate = fs / dec; a.lowpass (1100, 0.54, fs); b.lowpass (1100, 1.31, fs); ring.fill (0); note = -1; phase = w = 0; wait = 0; }
    void push (double x)
    {
        const double y = b.process (a.process (x)); if (++phase < dec) return; phase = 0; ring[(size_t) (w++ & (kRing - 1))] = (float) y; if (++wait >= 100) { wait = 0; find(); }
    }
    double frequency() const { return 440 * std::pow (2, (note - 69) / 12); }
private:
    void find()
    {
        const auto at = [&] (int i) { return ring[(size_t) ((w - (W + kLag) + i) & (kRing - 1))]; }; std::array<float, W + kLag> x; float e = 0; for (int i = 0; i < W + kLag; ++i) { x[(size_t) i] = at (i); e += x[(size_t) i] * x[(size_t) i]; } if (e < 0.002f) return;
        std::array<float, kLag> n; for (int L = 0; L < kLag; ++L) { float c = 0, m = 1e-9f; for (int i = kLag - L; i < kLag - L + W; ++i) { const float p = x[(size_t) i], q = x[(size_t) (i + L)]; c += p * q; m += p * p + q * q; } n[(size_t) L] = 2 * c / m; }
        int L = 1; while (L < kLag - 1 && n[(size_t) L] > 0) ++L; float top = 0; for (int i = L; i < kLag - 1; ++i) top = std::max (top, n[(size_t) i]); if (top < 0.8f) return;
        for (int i = std::max (L, 2); i < kLag - 1; ++i) if (n[(size_t) i] > 0.92f * top && n[(size_t) i] >= n[(size_t) (i - 1)] && n[(size_t) i] >= n[(size_t) (i + 1)])
        { const double p = n[(size_t) (i - 1)], q = n[(size_t) i], r = n[(size_t) (i + 1)], d = p - 2 * q + r, lag = i + (std::abs (d) > 1e-9 ? 0.5 * (p - r) / d : 0); note = 69 + 12 * std::log2 (rate / lag / 440); return; }
    }
};

/** Rhythmic shutter: chops the sound, or grabs a slice and repeats it, with an interval sequence that stays in key. */
class Shutter
{
public:
    static constexpr int kSteps = 8;
    struct Set { int mode = 0, pattern = 0, repeats = 4, steps = 8, key = 0, scale = 0; double rate = 8, open = 0.5, edge = 0.002, depth = 1, mix = 1; std::array<int, kSteps> interval {}; };
    static const char* scaleNames() { return "Chromatic|Major|Minor|Harmonic Minor|Phrygian|Phrygian Dominant|Locrian|Dorian|Minor Pentatonic|Diminished"; }
    static unsigned scaleMask (int s) { static const unsigned m[] { 0xfff, 0xab5, 0x5ad, 0x9ad, 0x5ab, 0x5b3, 0x56b, 0x6ad, 0x4a9, 0x6db }; return m[clampv (s, 0, 9)]; } // bit n: n semitones above the key
    /** Shift in semitones for a wanted interval: the target lands on the nearest note of the scale. */
    static double shiftFor (double note, int interval, int key, int scale)
    {
        if (interval == 0 || scale == 0 || note < 0) return interval;
        const int target = (int) std::lround (note) + interval; const unsigned m = scaleMask (scale);
        static const bool widen[] { false, true, false, true, false, true, false, false, true, false, true, false }; // keeps the degree: 3 or 4 semitones stay a third, 8 or 9 a sixth
        const int first = (interval > 0) == widen[std::abs (interval) % 12] ? 1 : -1;
        for (int d = 0; d < 12; ++d) for (int s : { first, -first }) { const int t = target + d * s; if (m >> ((((t - key) % 12) + 12) % 12) & 1) return t - (int) std::lround (note); }
        return interval;
    }
    std::atomic<int> step { -1 }; // for the display
    void prepare (double sr) { fs = sr; tracker.prepare (fs); for (auto* d : { &l, &r }) d->prepare ((int) (8.2 * fs)); for (auto& p : shift) p.prepare (fs); edgeV = tauCoef (0.004, fs); reset(); }
    void reset() { pos = 0; last = -1; env = 1; d0 = d1 = 0; fade = 1; pitched = 0; for (auto& p : shift) p.reset(); held = -1; }
    void feed (double a, double b) { l.push (a); r.push (b); }
    void track (double clean) { tracker.push (clean); }
    /** Position in slices, from the host's timeline. */
    void locate (double p) { if (std::abs (p - pos) > 0.01) last = -1; pos = p; }
    void process (double& a, double& b, const Set& s)
    {
        feed (a, b); const double da = a, db = b; const long long k = (long long) std::floor (pos);
        if (k != last)
        {
            last = k; const int n = (int) (((k % s.steps) + s.steps) % s.steps), rep = s.mode ? (int) (((k % s.repeats) + s.repeats) % s.repeats) : 0; step = n; now = n; repeat = rep;
            const double slice = fs / s.rate; double want = rep * slice; while (want > 8 * fs) want -= slice; if (std::abs (want - d1) > 0.5) { d0 = d1; d1 = want; fade = 0; }
            if (rep == 0) held = -1; else if (held < 0) held = tracker.note;
        }
        bool any = false; for (int i = 0; i < s.steps; ++i) any |= s.interval[(size_t) i] != 0;
        double x = l.read (d1 + 1), y = r.read (d1 + 1);
        if (fade < 1) { fade += 1 / (0.003 * fs); const double w = smoothstep (fade); x = w * x + (1 - w) * l.read (d0 + 1); y = w * y + (1 - w) * r.read (d0 + 1); }
        pitched += edgeV * ((any ? 1 : 0) - pitched);
        if (any || pitched > 1e-3)
        {
            const double note = repeat > 0 && held >= 0 ? held : tracker.note, st = shiftFor (note, s.interval[(size_t) now], s.key, s.scale); if (st != lastSt) { lastSt = st; for (auto& p : shift) p.setRatio (std::pow (2, st / 12)); }
            const double px = shift[0].process (x, 1, 0), py = shift[1].process (y, 1, 0); x += pitched * (px - x); y += pitched * (py - y);
        }
        static const unsigned pat[] { 0xffff, 0xbbbb, 0xaaaa, 0x4949, 0x7373, 0x1f15 }; const bool on = (pat[clampv (s.pattern, 0, 5)] >> (((k % 16) + 16) % 16) & 1) && (s.open >= 0.995 || pos - std::floor (pos) < s.open);
        const double sl = 1 / (s.edge * fs); env += clampv ((on ? 1.0 : 0.0) - env, -sl, sl); const double g = 1 - s.depth * (1 - smoothstep (env));
        const double m = s.depth; a = da + m * (x - da); b = db + m * (y - db); a *= g; b *= g; a = da + s.mix * (a - da); b = db + s.mix * (b - db); pos += s.rate / fs;
    }
    double note() const { return tracker.note; }
private:
    double fs = 48000, pos = 0, env = 1, d0 = 0, d1 = 0, fade = 1, pitched = 0, edgeV = 0.01, held = -1, lastSt = 1e9; long long last = -1; int now = 0, repeat = 0; vfxa::fxdetail::DelayLine l, r; std::array<PitchShifter, 2> shift; NoteTracker tracker;
};
}
