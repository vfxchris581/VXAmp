#pragma once
#include "Common.h"

namespace vx
{
/** Plucked-string synthesis of a low-tuned riff, used by the tests and by the built-in IR audition. */
class TestRiff
{
public:
    static std::vector<float> note (double hz, double seconds, double muted, double velocity, double fs, unsigned seed)
    {
        const double period = fs / hz; const int n = (int) (seconds * fs), L = (int) period - 1;
        std::vector<float> out ((size_t) n); Delay line; line.prepare (L + 64);
        unsigned r = seed * 7919u + 17u; const auto rnd = [&] { r = r * 1664525u + 1013904223u; return (double) r / 2147483648.0 - 1.0; };
        // pick excitation: noise burst, comb-filtered by the pick position, softer top for low velocity
        std::vector<double> ex ((size_t) L); OnePole soft; soft.set (2500 + 5500 * velocity, fs);
        for (auto& e : ex) e = soft.lp (rnd());
        const int pos = std::max (2, (int) (L * 0.13)); std::vector<double> e2 (ex);
        for (int i = pos; i < L; ++i) e2[(size_t) i] = ex[(size_t) i] - 0.9 * ex[(size_t) (i - pos)];
        const double t60 = 5.0 * std::pow (0.07, muted), loss = std::pow (10, -3 * period / fs / t60);
        OnePole body; body.set (300, fs); Biquad pickup; pickup.lowpass (3600, 1.6, fs); // string spectrum tilt and pickup resonance
        OnePole damp; damp.set (9000 * std::pow (0.12, muted), fs);
        // compensate the loop filter's delay so the note stays in tune
        const double w = 2 * kPi * hz / fs, g = damp.g / (1 - damp.g), wc = 2 * std::atan (g);
        const double lpDelay = std::atan (std::tan (w / 2) / std::tan (wc / 2)) / w;
        for (int i = 0; i < n; ++i)
        {
            const double y = line.read (period - lpDelay - 1) * loss;
            const double s = damp.lp (y) + (i < L ? e2[(size_t) i] : 0.0);
            line.push (s);
            out[(size_t) i] = (float) (pickup.process (0.94 * body.lp (s) + 0.06 * s) * velocity * 2.0);
        }
        float pk = 1e-6f; for (auto v : out) pk = std::max (pk, std::abs (v));
        for (auto& v : out) v *= (float) (0.35 * velocity) / pk;
        return out;
    }
    static std::vector<float> render (double fs, double root = 51.91) // G#1
    {
        struct Hit { double t, len, mute, vel, semis; bool chord; };
        const double s = 60.0 / 110 / 4; // 16ths at 110 bpm
        const std::vector<Hit> hits { { 0, 1.6, .85, 1, 0, 0 }, { 2, 1, .9, .9, 0, 0 }, { 3, 1, .9, .85, 0, 0 }, { 4, 3.5, .15, 1, 0, 1 }, { 8, 1, .9, 1, 0, 0 }, { 9, 1, .9, .9, 0, 0 },
            { 11, 1, .9, 1, 0, 0 }, { 12, 1.5, .2, 1, 6, 0 }, { 14, 1.6, .2, 1, 1, 0 }, { 16, 1.6, .85, 1, 0, 0 }, { 18, 1, .9, .9, 0, 0 }, { 19, 1, .9, .9, 0, 0 },
            { 22, 1.5, .9, 1, 0, 0 }, { 24, 7.5, .05, 1, 0, 1 } };
        std::vector<float> out ((size_t) (32 * s * fs), 0.0f); unsigned seed = 1;
        for (auto& h : hits)
            for (int v = 0; v < (h.chord ? 3 : 1); ++v)
            {
                const double semi[] = { 0, 7, 12 };
                const auto x = note (root * std::pow (2, (h.semis + semi[v]) / 12), h.len * s, h.mute, h.vel, fs, ++seed);
                const size_t at = (size_t) (h.t * s * fs) + (size_t) (v * 0.0015 * fs), fade = (size_t) (0.004 * fs);
                for (size_t i = 0; i < x.size() && at + i < out.size(); ++i)
                    out[at + i] += x[i] * (h.chord ? 0.6f : 1.0f) * (float) std::min (1.0, (double) (x.size() - i) / fade);
            }
        float pk = 0; for (auto v : out) pk = std::max (pk, std::abs (v));
        for (auto& v : out) v *= 0.35f / pk;
        return out;
    }
};
}
