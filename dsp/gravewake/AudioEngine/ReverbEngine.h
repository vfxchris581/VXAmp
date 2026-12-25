// The complete product engine: input conditioning, two preset slots with spillover, freeze / infinite sustain,
// output shaping and dry path. Contains no GUI or JUCE code. process() never allocates, locks or blocks.
#pragma once
#include <array>
#include <atomic>
#include "../Algorithms/Algorithm.h"

namespace gw {

// Speaker-cabinet voicing built from resonances and steep roll-offs, for direct recording.
class CabFilter {
public:
    void reset() { for (auto& c : f) for (auto& b : c) b.reset(); type = 0; mix = 0; }
    void tick (int want, double fs);
    void run (float* l, float* r, int n);
private:
    Biquad f[2][7]; int type = 0; float mix = 0, step = 0;
};

// Lossless capture tank for engines whose own structure cannot hold a sound (Spring, Magneto, Nonlinear, Reflections).
class HoldTank {
public:
    void prepare (double fs);
    void reset();
    void tick (const Context&);
    void run (float* l, float* r, int n);
    Arena arena;
private:
    Diffuser<4> dif[2]; Fdn<8> net; Ramp gi, gw, gt;
};

class Slot {
public:
    void prepare (double fs);
    void start (EngineType, const float* target);
    void retire (float seconds);                // stop listening, let the tail ring for at most this long
    void hurry (float seconds);
    bool idle() const { return state == Idle; }
    bool cleanFor (EngineType e) const { return algo[(int) e].clean && auxClean; }
    void clean();                               // incremental background wipe of finished engines
    void tick (const float* target, double bpm, float freeze, float infinite, bool listening);
    void process (const float* l, const float* r, float* outL, float* outR, float* dryGain, int n);
    int type() const { return current; }
    const float* params() const { return p.data(); }
    size_t bytes() const;
private:
    enum State { Idle, Active, Tail };
    struct Entry { std::unique_ptr<Algorithm> a; bool clean = true; };
    void finish();
    std::array<Entry, kNumEngines> algo; HoldTank hold; Arena aux;
    DelayLine pre[2]; double fs = 48000, base0 = 0, base1 = 0, preMod = 0, preInc = 0, preEnd = 0; float preFade = 1, preStep = 0; Lfo preLfo;
    Biquad inLo[2], inHi[2], gHp[2], gSh[2], tl[2], th[2], low[2], high[2], oLo[2], oHi[2]; OnePole gBand[2]; Saturator sat[2];
    Ramp inGain, tailGain, wet, drive, driveMix, mm, ms, bl, br, duckAmt;
    std::array<float, kNumParams> p {}, coefP {}; State state = Idle; int current = 0; bool auxClean = true, listening = false, fresh = true;
    float gEnv = 0, dEnv = 0, dAtk = 0, dRel = 0, gAtk = 0, gRel = 0, tail = 1, tailStep = 0, quiet = 0, smooth = 0; int guitar = 0;
    float peak = 0;
};

class ReverbEngine {
public:
    ReverbEngine();
    void prepare (double sampleRate);
    // target: kNumParams values in natural units. generation: bump it to force a spillover transition (preset load).
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const float* target, uint32_t generation, double bpm);
    void reset();                               // real-time safe: fades out every tail within a few milliseconds
    size_t memoryBytes() const;
    std::atomic<float> inPeak[2], outPeak[2], wetLevel { 0 };
    std::atomic<int> activeType { 0 };
private:
    std::atomic<bool> kill { false };
    void tick (const float* target, uint32_t generation, double bpm);
    Slot slots[2]; CabFilter cabWet, cabDry; int active = 0, phase = 0; bool started = false; uint32_t gen = 0;
    double fs = 48000; float freeze = 0, infinite = 0, limiter = 1, limRel = 0, monoSrc[3] {}; Ramp dry, bypass, wetByp, inLL, inLR, inRL, inRR, outG; bool protect = true;
};

} // namespace gw
