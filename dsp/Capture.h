#pragma once
#include "Common.h"

namespace vx
{
/** A loaded amplifier capture, ready to run at one sample rate. Built away from the audio thread. */
struct Capture
{
    virtual ~Capture() = default;
    virtual void process (const float* in, float* out, int n) = 0; // up to 16 samples, no allocation
    int latency = 0;          // samples, from sample-rate conversion
    double calibration = 1;   // input gain that puts the guitar at the level the capture was made with
    double rmsIn = 1, rmsOut = 1; // measured with a riff at that level
};

/** Lock-free hand-over with a cross-fade, like ConvolverSlot. */
class CaptureSlot
{
    std::atomic<Capture*> pending { nullptr }, retired { nullptr }; std::atomic<int> lat { 0 }; std::atomic<bool> loaded { false }; Capture* cur = nullptr; Capture* old = nullptr; double fade = 1, step = 0.001;
public:
    ~CaptureSlot() { delete pending.load(); delete retired.load(); delete cur; delete old; }
    void prepare (double fs) { step = 1 / (0.03 * fs); }
    void give (std::unique_ptr<Capture> c) { collect(); lat = c->latency; loaded = true; delete pending.exchange (c.release()); }
    void collect() { delete retired.exchange (nullptr); } // non-audio threads only
    bool isLoaded() const { return loaded.load(); }
    int latency() const { return lat.load(); }
    const Capture* current() const { return cur; }        // audio thread
    void control()
    {
        if (old != nullptr && fade >= 1) { Capture* expected = nullptr; if (retired.compare_exchange_strong (expected, old)) old = nullptr; }
        if (old == nullptr) if (auto* n = pending.exchange (nullptr)) { old = cur; cur = n; fade = old ? 0 : 1; }
    }
    static double gain (const Capture& c, bool match, bool pedal) { return ! match ? 1.0 : pedal ? 1.3 * c.rmsIn / c.rmsOut : 0.24 / c.rmsOut; }
    /** Runs the capture including level matching. */
    void process (const float* in, float* out, int n, bool match, bool pedal)
    {
        float a[16], b[16]; const auto run = [&] (Capture& c, float* o) { const float g = (float) (match ? c.calibration : 1.0), v = (float) gain (c, match, pedal); for (int i = 0; i < n; ++i) a[i] = in[i] * g; c.process (a, o, n); for (int i = 0; i < n; ++i) o[i] = std::isfinite (o[i]) ? o[i] * v : 0.0f; };
        run (*cur, out); if (fade >= 1 || old == nullptr) return;
        run (*old, b); for (int i = 0; i < n; ++i) { const float w = (float) smoothstep (fade); out[i] = b[i] + w * (out[i] - b[i]); fade += step; }
    }
};
}
