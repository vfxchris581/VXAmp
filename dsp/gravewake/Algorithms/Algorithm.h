// Interface shared by all twelve engines. tick() runs once per 32-sample control period; process() never crosses one.
#pragma once
#include "../DSP/Network.h"
#include "../DSP/Pitch.h"
#include "../Parameters/ParameterTable.h"
namespace gw {

struct Context {
    double fs = 48000, bpm = 120;
    const float* p = nullptr;          // smoothed parameter values, indexed by P::Id
    float freeze = 0, infinite = 0;    // 0..1 ramps that land exactly on 0 and 1
    float hold() const { return std::max (freeze, infinite); }
    float gate() const { return 1 - freeze; }
    float pct (int id) const { return p[id] * 0.01f; }
    int choice (int id) const { return (int) std::lround (p[id]); }
};

class Algorithm {
public:
    virtual ~Algorithm() = default;
    virtual void prepare (double fs) = 0;
    virtual void resetState() = 0;     // small state only; delay memory is cleared through the arena
    virtual void tick (const Context&) = 0;
    virtual void process (const float* const* in, float* const* out, int n) = 0;
    virtual const float* dryGain() const { return nullptr; }    // per-sample gain for engines that also shape the dry signal
    Arena arena;
protected:
    double fs = 48000;
    static DecaySpec decaySpec (const Context& c, float t60) { return { t60, c.p[P::LowDecay], c.p[P::HighDecay], c.p[P::LowXover], c.p[P::Damping] }; }
    // Keeps perceived level even as decay gets longer.
    static float levelFor (float t60) { return std::pow (std::max (0.3f, t60) / 2.0f, -0.32f); }
    static float macro (const Context& c, EngineType e, int id) { return macroValue (*macroFor (e, id), c.p[id]); }
};
std::unique_ptr<Algorithm> createAlgorithm (EngineType);

} // namespace gw
