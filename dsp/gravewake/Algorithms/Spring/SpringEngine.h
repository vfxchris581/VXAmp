// SPRING: each spring is a dispersive waveguide. A long cascade of stretched allpass sections gives the chirped
// echoes of a helical spring, inside a feedback loop with a wobbling round-trip time. A second, faster cascade
// carries the bright wavefront (drip). The input transducer is driven and resonant. Four lanes run in parallel.
#pragma once
#include "../Algorithm.h"
namespace gw {
class SpringEngine : public Algorithm {
public:
    static constexpr int kLanes = 4, kSections = 84, kMaxK = 32, kHf = 40;
    void prepare (double f) override
    {
        fs = f; K = std::clamp ((int) std::lround (fs / (2 * 4300.0)), 2, kMaxK); fc = fs / (2.0 * K);
        for (int i = 0; i < kLanes; ++i) { loop[i].prepare (arena, 0.13 * fs); hloop[i].prepare (arena, 0.09 * fs); lfo[i].seed (500u + (uint32_t) i, i * 0.27); }
        coef = 1 - std::exp (-kChunk / (0.1 * fs));
    }
    void resetState() override
    {
        std::memset (ap, 0, sizeof ap); std::memset (hf, 0, sizeof hf); idx = 0; for (auto& g : gl) g.reset(); for (auto& g : gh) g.reset();
        for (auto& s : sat) s.reset(); for (auto& c : body) for (auto& b : c) b.reset(); for (auto& c : lpf) for (auto& b : c) b.reset(); for (auto& d : damp) d.z = 0; for (auto& d : hdamp) d.z = 0; for (auto& d : dc) d.z = 0; for (auto& d : pre) d.z = 0;
        for (auto& r : pan) r.reset(); gi.reset(); gHf.reset(); drive.reset(); go.reset(); std::memset (fb, 0, sizeof fb);
    }
    void tick (const Context& c) override
    {
        const float dwell = c.p[P::Param1], ten = c.p[P::Param2], t60 = macro (c, Spring, P::Decay), col = c.pct (P::SpringColor), reso = c.pct (P::SpringReso);
        static const float T[4] = { 38.3f, 44.9f, 33.7f, 51.1f };
        const float stretch = 1.35f - 0.7f * ten;
        for (int i = 0; i < kLanes; ++i)
        {
            const double m = lfo[i].tick (c.p[P::ModRate] * (1 + 0.13 * i), fs, 0.8f) * (0.04 + 0.9 * c.pct (P::Mod)) * 0.001 * fs;
            gl[i].tick (T[i] * stretch * 0.001 * fs, m, coef, 0.1); gh[i].tick (T[i] * stretch * 0.47 * 0.001 * fs, m * 0.4, coef, 0.1);
            // The cascade adds roughly K * sections * (1-a)/(1+a) of low-frequency delay to each round trip.
            const double rt = (gl[i].len + K * kSections * (1 - kA) / (1 + kA)) / fs;
            fbT[i] = (float) -std::exp (-6.907755 * rt / t60); fbH[i] = (float) -std::exp (-6.907755 * (gh[i].len / fs) / (t60 * 0.45));
            damp[i].set (std::min ((double) c.p[P::Damping], fc) * (0.55 + 0.45 * col), fs); hdamp[i].set (2500 + 9000 * col, fs);
            for (int b = 0; b < 3; ++b) { static const double q[3] = { 0.5176, 0.7071, 1.9319 }; lpf[i][b].lowpass (fc * 0.93, q[b], fs); }
        }
        for (int ch = 0; ch < 2; ++ch)
        {
            body[ch][0].highpass (70 + 60 * ten, 0.8, fs); body[ch][1].peak (190 + 160 * ten, 2.2, 9 * reso, fs); body[ch][2].peak (900 + 700 * ten, 1.8 + 2 * reso, 10 * reso, fs); body[ch][3].highshelf (2600, -9 + 14 * col, fs);
            dc[ch].set (18, fs); pre[ch].set (320, fs);
        }
        drive.set (0.5f * std::pow (24.0f, dwell)); gHf.set (0.85f * c.pct (P::SpringDrip)); gi.set (c.gate()); go.set (1.5f * std::pow (dwell + 0.12f, -0.55f) * dbToGain (-7 * reso * (0.4f + 0.6f * dwell)));
        static const float P3[3][8] = { { .80f,0,0,0, .80f,0,0,0 }, { .80f,.30f,0,0, .30f,.80f,0,0 }, { .72f,.18f,.50f,0, .18f,.72f,-.50f,0 } };
        const int s = c.choice (P::SpringCount); for (int i = 0; i < 8; ++i) pan[i].set (P3[s][i] * (s == 0 ? 1.1f : 1.0f));
    }
    void process (const float* const* x, float* const* o, int n) override
    {
        float d[kLanes][kChunk], h[kLanes][kChunk], w[kLanes][kChunk], hw[kLanes][kChunk];
        for (int i = 0; i < kLanes; ++i) { double inc = gl[i].inc; loop[i].read (gl[i].take (n), inc, d[i], n); inc = gh[i].inc; hloop[i].read (gh[i].take (n), inc, h[i], n); }
        for (int k = 0; k < n; ++k)
        {
            const float dr = drive.next(), g = gi.next(); float e[2];
            for (int ch = 0; ch < 2; ++ch)
            {
                float v = x[ch][k]; v = v - 0.55f * pre[ch].lp (v);                    // coil drive: less bass into the transducer
                v = sat[ch].tick (v * dr) / std::sqrt (dr) * 0.8f; v = dc[ch].hp (v) * g; for (auto& b : body[ch]) v = b.tick (v); e[ch] = v;
            }
            const float mono = 0.5f * (e[0] + e[1]), side = 0.5f * (e[0] - e[1]);
            float v[kLanes], u[kLanes]; const float feed[kLanes] = { mono + 0.6f * side, mono - 0.6f * side, mono, mono };
            for (int i = 0; i < kLanes; ++i)
            {
                float y = damp[i].lp (d[i][k]) * fbT[i]; v[i] = feed[i] + y;
                for (auto& b : lpf[i]) v[i] = b.tick (v[i]);
                u[i] = feed[i] + fbH[i] * hdamp[i].lp (h[i][k]);
            }
            for (auto& sec : ap) { float* z = sec[idx]; for (int i = 0; i < kLanes; ++i) { const float t = v[i] - kA * z[i]; v[i] = kA * t + z[i]; z[i] = t; } }
            for (auto& z : hf) for (int i = 0; i < kLanes; ++i) { const float t = u[i] + 0.55f * z[i]; u[i] = -0.55f * t + z[i]; z[i] = t; }
            if (++idx >= K) idx = 0;
            for (int i = 0; i < kLanes; ++i) { w[i][k] = v[i]; hw[i][k] = u[i]; }
        }
        for (int i = 0; i < kLanes; ++i) { loop[i].write (w[i], n); hloop[i].write (hw[i], n); }
        for (int k = 0; k < n; ++k)
        {
            const float q = gHf.next(), g = go.next(); float l = 0, r = 0;
            for (int i = 0; i < kLanes; ++i) { const float s = d[i][k] + q * h[i][k]; l += pan[i].next() * s; r += pan[4 + i].next() * s; }
            o[0][k] = l * g; o[1][k] = r * g;
        }
    }
private:
    static constexpr float kA = 0.62f;
    int K = 6, idx = 0; double fc = 4300, coef = 0;
    float ap[kSections][kMaxK][kLanes], hf[kHf][kLanes], fb[kLanes] {}, fbT[kLanes] {}, fbH[kLanes] {};
    DelayLine loop[kLanes], hloop[kLanes]; Glide gl[kLanes], gh[kLanes]; Lfo lfo[kLanes]; OnePole damp[kLanes], hdamp[kLanes], dc[2], pre[2]; Biquad lpf[kLanes][3], body[2][4]; Saturator sat[2]; Ramp pan[8], gi, gHf, drive, go;
};
}
