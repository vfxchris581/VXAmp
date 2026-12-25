#include "ReverbEngine.h"

namespace gw {

// Loudness trims (dB) measured by Tests/dsp_tests --calibrate, so engines match at their default settings.
static const float kTrim[kNumEngines] = { -12.5f, -7.3f, 0.6f, -9.1f, 0.7f, -6.0f, -8.5f, -7.7f, -13.1f, 0.6f, 0.7f, -4.0f };

// ---------------------------------------------------------------- CabFilter
void CabFilter::tick (int want, double fs)
{
    const float d = 0.12f;                      // fade per control period (about 6 ms at 48 kHz)
    if (want == type) step = type ? d : -d;
    else if (mix <= 0)
    {
        type = want; step = type ? d : -d;
        static const double T[5][11] = { {}, // hp, res, resQ, resDb, dip, dipDb, pres, presDb, lp, lpQ1, lpQ2
            { 95,140,1.2,3.0, 480,-2.0, 2700,4.0, 5200,.60,1.1 }, { 85,120,1.3,3.5, 420,-3.0, 2900,4.5, 5000,.60,1.2 },
            { 72,105,1.6,5.0, 400,-4.0, 3100,5.0, 4700,.62,1.3 }, { 65, 98,1.8,5.5, 520,-5.5, 3500,5.5, 5600,.62,1.35 } };
        auto& t = T[type];
        if (type) for (auto& c : f) { for (auto& b : c) b.reset(); c[0].highpass (t[0], 0.75, fs); c[1].peak (t[1], t[2], t[3], fs); c[2].peak (t[4], 0.9, t[5], fs); c[3].peak (t[6], 1.1, t[7], fs); c[4].lowpass (t[8], t[9], fs); c[5].lowpass (t[8] * 1.08, t[10], fs); c[6].lowpass (t[8] * 1.5, 0.7, fs); }
    }
    else step = -d;
}
void CabFilter::run (float* l, float* r, int n)
{
    if (type == 0 && mix <= 0) return;
    float* x[2] = { l, r }; const float m0 = mix, s = step / kChunk;
    for (int c = 0; c < 2; ++c) { float m = m0; for (int k = 0; k < n; ++k) { float v = x[c][k]; for (auto& b : f[c]) v = b.tick (v); x[c][k] = lerp (x[c][k], v, clamp01 (m)); m += s; } }
    mix = clamp01 (m0 + s * n);
}

// ---------------------------------------------------------------- HoldTank
void HoldTank::prepare (double fs)
{
    const float a[4] = { 5.3f,9.1f,14.9f,22.7f }, b[4] = { 5.9f,8.3f,16.1f,21.1f }; dif[0].prepare (arena, fs, a, 1.1f); dif[1].prepare (arena, fs, b, 1.1f); net.prepare (arena, fs, 190, 401);
}
void HoldTank::reset() { for (auto& d : dif) d.reset(); net.reset(); gi.reset(); gw.reset(); gt.reset(); }
void HoldTank::tick (const Context& c)
{
    static const float ms[8] = { 89.3f,131.9f,103.7f,157.3f,97.1f,143.9f,113.3f,171.7f }; DecaySpec d { 1.6f, 1, 0.8f, 200, 9000 };
    net.tick (ms, 1, d, c.hold(), 0.25f, 0.4f); for (auto& q : dif) q.tick (1);
    gi.set (c.gate()); gw.set (1 - c.freeze); gt.set (0.62f * c.hold());
}
void HoldTank::run (float* l, float* r, int n)
{
    float t[2][kChunk], inj[kChunk][8], fr[kChunk][8];
    for (int k = 0; k < n; ++k) { const float g = gi.next(); t[0][k] = l[k] * g; t[1][k] = r[k] * g; }
    dif[0].run (t[0], n, 0.6f); dif[1].run (t[1], n, 0.6f); inject<8> (t[0], t[1], inj, n, 1); net.process (inj, fr, n); collect<8> (fr, t[0], t[1], n, 1);
    for (int k = 0; k < n; ++k) { const float w = gw.next(), h = gt.next(); l[k] = l[k] * w + t[0][k] * h; r[k] = r[k] * w + t[1][k] * h; }
}

// ---------------------------------------------------------------- Slot
void Slot::prepare (double f)
{
    fs = f; aux.release(); hold.arena.release(); for (auto& d : pre) d.prepare (aux, 1.05 * fs); hold.prepare (fs);
    for (int i = 0; i < kNumEngines; ++i) { algo[(size_t) i].a = createAlgorithm ((EngineType) i); algo[(size_t) i].a->prepare (fs); algo[(size_t) i].a->resetState(); algo[(size_t) i].clean = true; }
    auxClean = true; state = Idle; preLfo.seed (77, 0); smooth = (float) (1 - std::exp (-kChunk / (0.035 * fs)));
    gAtk = (float) (1 - std::exp (-1 / (0.004 * fs))); gRel = (float) (1 - std::exp (-1 / (0.12 * fs))); dAtk = (float) (1 - std::exp (-1 / (0.006 * fs)));
    hold.reset();
}
size_t Slot::bytes() const { size_t b = aux.bytes() + hold.arena.bytes(); for (auto& e : algo) b += e.a->arena.bytes(); return b; }
void Slot::start (EngineType t, const float* target)
{
    current = t; std::copy (target, target + kNumParams, p.begin()); state = Active; listening = true; fresh = true; tail = 1; tailStep = 0; quiet = 0; gEnv = dEnv = 0; preFade = 1; preEnd = 0;
    algo[(size_t) t].clean = false; auxClean = false; hold.reset();
    for (int c = 0; c < 2; ++c) { for (Biquad* b : { &inLo[c], &inHi[c], &gHp[c], &gSh[c], &tl[c], &th[c], &low[c], &high[c], &oLo[c], &oHi[c] }) b->reset(); gBand[c].z = 0; sat[c].reset(); }
    for (Ramp* r : { &inGain, &tailGain, &wet, &drive, &driveMix, &mm, &ms, &bl, &br, &duckAmt }) r->reset();
    inGain.set (0);                             // fade the input in
}
void Slot::retire (float s) { if (state == Active) { state = Tail; listening = false; quiet = 0; tailStep = (float) (kChunk / (std::max (0.01f, s) * fs)); } }
void Slot::hurry (float s) { if (state == Tail) tailStep = std::max (tailStep, (float) (kChunk / (s * fs))); }
void Slot::finish() { state = Idle; auto& e = algo[(size_t) current]; e.a->arena.startClear(); aux.startClear(); hold.arena.startClear(); }
void Slot::clean()
{
    if (state != Idle) return;
    size_t budget = 12000;
    if (! auxClean) { if (aux.clearSome (budget) && hold.arena.clearSome (budget)) auxClean = true; return; }
    for (auto& e : algo) if (! e.clean) { if (e.a->arena.clearSome (budget)) { e.a->resetState(); e.clean = true; } return; }
}
void Slot::tick (const float* t, double bpm, float freeze, float infinite, bool listen)
{
    if (state == Idle) return;
    if (state == Active)
        for (int i = 0; i < kNumParams; ++i)
        {
            const float d = t[i] - p[(size_t) i]; auto& def = paramDef (i);
            if (def.type != PType::Float || std::abs (d) < 1e-5f * (def.max - def.min)) p[(size_t) i] = t[i];
            else if (def.mid != 0 && def.min > 0) p[(size_t) i] *= std::pow (t[i] / p[(size_t) i], smooth);      // frequencies and times glide in ratio
            else p[(size_t) i] += smooth * d;
        }
    Context c; c.fs = fs; c.bpm = bpm; c.p = p.data(); c.freeze = freeze; c.infinite = infinite;
    if (state == Tail) { tail -= tailStep; if (tail <= 0 || (quiet > 0.6f + p[P::PreDelay] * 0.001f && c.hold() == 0)) { finish(); return; } }
    inGain.set (state == Active && listen ? 1.0f : 0.0f);
    // equal-power-shaped fade: stays full for most of the allowed time, then closes smoothly
    tailGain.set (state == Tail ? (float) std::pow (std::sin (0.5 * kPi * std::max (0.0f, tail)), 1.5) : 1.0f);

    // pre-delay
    static const double beats[9] = { 0, 1/16.0, .125, 1/6.0, .25, 1/3.0, .5, .75, 1 };
    const int sy = c.choice (P::PreSync); const double want = std::clamp ((sy ? beats[sy] * 60000.0 / std::max (20.0, bpm) : (double) p[P::PreDelay]) * 0.001 * fs, 2.0, 1.0 * fs);
    if (fresh) base0 = base1 = std::round (want);
    else if (preFade >= 1) { base0 = base1; if (std::abs (want - base0) >= 1) { base1 = std::round (want); preFade = 0; preStep = (float) (1 / (0.04 * fs)); } }
    const double md = c.pct (P::PreMod) * 0.003 * fs; preMod = preEnd; preEnd = md > 0 ? md * (1 + preLfo.tick (p[P::PreModRate], fs, 0.3f)) : 0; preInc = (preEnd - preMod) / kChunk;

    // filters: recompute only what moved
    auto moved = [&] (std::initializer_list<int> ids) { bool m = fresh; for (int i : ids) if (p[(size_t) i] != coefP[(size_t) i]) { m = true; coefP[(size_t) i] = p[(size_t) i]; } return m; };
    guitar = c.choice (P::Guitar);
    const bool mIn = moved ({ P::InLowCut, P::InHighCut, P::Guitar }), mTone = moved ({ P::Tone }), mLow = moved ({ P::LowFreq }), mHigh = moved ({ P::HighFreq }), mOut = moved ({ P::OutLowCut, P::OutHighCut });
    for (int ch = 0; ch < 2; ++ch)
    {
        if (mIn)
        {
            inLo[ch].highpass (p[P::InLowCut], 0.7071, fs); inHi[ch].lowpass (p[P::InHighCut], 0.7071, fs);
            static const double hp[4] = { 20, 80, 115, 68 }, sf[4] = { 5000, 4200, 4200, 5200 }, sg[4] = { 0, 1.5, -5, -4 }, bf[4] = { 200, 180, 240, 170 };
            gHp[ch].highpass (hp[guitar], 0.7071, fs); gSh[ch].highshelf (sf[guitar], sg[guitar], fs); gBand[ch].set (bf[guitar], fs);
        }
        if (mTone) { tl[ch].lowshelf (500, -p[P::Tone] * 0.09, fs); th[ch].highshelf (1800, p[P::Tone] * (p[P::Tone] < 0 ? 0.16 : 0.09), fs); }
        if (mLow) low[ch].lowshelf (220, p[P::LowFreq], fs);
        if (mHigh) high[ch].highshelf (4500, p[P::HighFreq], fs);
        if (mOut) { oLo[ch].highpass (p[P::OutLowCut], 0.7071, fs); oHi[ch].lowpass (p[P::OutHighCut], 0.7071, fs); }
    }
    dRel = (float) (1 - std::exp (-1 / (p[P::DuckRelease] * 0.001 * fs)));
    const float dr = c.pct (P::Drive); drive.set (0.7f + 7 * dr * dr); driveMix.set (std::min (1.0f, dr * 12));
    const float w = p[P::Width] * 0.01f; mm.set (w > 1 ? 1 / std::sqrt (0.5f + 0.5f * w * w) : 1); ms.set (w * (w > 1 ? 1 / std::sqrt (0.5f + 0.5f * w * w) : 1));
    const float b = p[P::Balance] * 0.01f; bl.set (b > 0 ? 1 - b : 1); br.set (b < 0 ? 1 + b : 1); duckAmt.set (c.pct (P::Duck));
    const float m = p[P::Mix] < 1e-3f ? 0.0f : c.pct (P::Mix); wet.set (dbToGain (kTrim[current]) * (c.choice (P::DryMode) == 1 ? m : (float) std::sin (0.5 * kPi * m)));
    auto& e = algo[(size_t) current]; e.a->tick (c); if (! engineInfo (current).nativeHold) hold.tick (c);
    fresh = false;
}
void Slot::process (const float* l, const float* r, float* outL, float* outR, float* dryGain, int n)
{
    if (state == Idle) return;
    float x[2][kChunk], y[2][kChunk], ig[kChunk], env[kChunk]; const float* in[2] = { l, r };
    for (int k = 0; k < n; ++k)
    {
        ig[k] = inGain.next(); const float a = std::max (std::abs (l[k]), std::abs (r[k])) * ig[k]; dEnv += (a > dEnv ? dAtk : dRel) * (a - dEnv); env[k] = dEnv;
        x[0][k] = in[0][k] * ig[k]; x[1][k] = in[1][k] * ig[k];
    }
    for (int c = 0; c < 2; ++c) { inLo[c].run (x[c], n); inHi[c].run (x[c], n); }
    if (guitar)
    {   // keep palm mutes and low strings from flooding the tank: compress only the low band feeding the reverb
        const float th = guitar == 1 ? 0.25f : guitar == 2 ? 0.07f : 0.05f;
        for (int k = 0; k < n; ++k)
        {
            float lo[2]; for (int c = 0; c < 2; ++c) { x[c][k] = gSh[c].tick (gHp[c].tick (x[c][k])); lo[c] = gBand[c].lp (x[c][k]); }
            const float a = std::max (std::abs (lo[0]), std::abs (lo[1])); gEnv += (a > gEnv ? gAtk : gRel) * (a - gEnv);
            const float g = gEnv > th ? std::pow (th / gEnv, 0.7f) - 1 : 0; for (int c = 0; c < 2; ++c) x[c][k] += g * lo[c];
        }
    }
    const float f0 = preFade; const double m0 = preMod;
    for (int c = 0; c < 2; ++c)
    {
        pre[c].write (x[c], n); pre[c].read (base0 + m0 + n, preInc, y[c], n);
        if (f0 < 1) { float t[kChunk]; pre[c].read (base1 + m0 + n, preInc, t, n); for (int k = 0; k < n; ++k) { const float f = std::min (1.0f, f0 + preStep * k); y[c][k] = lerp (y[c][k], t[k], f * f * (3 - 2 * f)); } }
    }
    preFade = std::min (1.0f, f0 + (f0 < 1 ? preStep * n : 0)); preMod += preInc * n;

    const float* yi[2] = { y[0], y[1] }; float* xo[2] = { x[0], x[1] };
    auto& a = *algo[(size_t) current].a; a.process (yi, xo, n);
    if (! engineInfo (current).nativeHold) hold.run (x[0], x[1], n);
    if (auto* d = a.dryGain()) for (int k = 0; k < n; ++k) dryGain[k] *= lerp (1.0f, d[k], ig[k]);

    for (int c = 0; c < 2; ++c)
    {
        if (coefP[P::Tone] != 0) { tl[c].run (x[c], n); th[c].run (x[c], n); }
        if (coefP[P::LowFreq] != 0) low[c].run (x[c], n);
        if (coefP[P::HighFreq] != 0) high[c].run (x[c], n);
        oLo[c].run (x[c], n); oHi[c].run (x[c], n);
    }
    float pk = 0;
    for (int k = 0; k < n; ++k)
    {
        const float d = drive.next(), dm = driveMix.next(), dk = duckAmt.next(), w = wet.next() * tailGain.next(), M = mm.next(), S = ms.next();
        float L = x[0][k], R = x[1][k];
        if (dm > 0) { const float q = 1 / std::sqrt (d); L = lerp (L, sat[0].tick (L * d) * q, dm); R = lerp (R, sat[1].tick (R * d) * q, dm); }
        const float g = w * lerp (1.0f, 1 / (1 + 14 * env[k]), dk), mid = 0.5f * (L + R) * M, side = 0.5f * (L - R) * S;
        L = (mid + side) * g * bl.next(); R = (mid - side) * g * br.next();
        pk = std::max (pk, std::max (std::abs (L), std::abs (R))); outL[k] += L; outR[k] += R;
    }
    peak = pk; if (pk < 3e-6f) quiet += (float) (n / fs); else quiet = 0;
}

// ---------------------------------------------------------------- ReverbEngine
ReverbEngine::ReverbEngine() { for (auto& a : inPeak) a = 0; for (auto& a : outPeak) a = 0; }
void ReverbEngine::prepare (double f) { fs = f; limRel = (float) (1 - std::exp (-1 / (0.12 * fs))); for (auto& s : slots) s.prepare (fs);
    active = 0; phase = 0; started = false; freeze = infinite = 0; limiter = 1; cabWet.reset(); cabDry.reset(); kill = false;
    for (Ramp* r : { &dry, &bypass, &wetByp, &inLL, &inLR, &inRL, &inRR, &outG }) r->reset();
}
void ReverbEngine::reset() { kill = true; }
size_t ReverbEngine::memoryBytes() const { return slots[0].bytes() + slots[1].bytes() + sizeof (*this); }

void ReverbEngine::tick (const float* t, uint32_t g, double bpm)
{
    const auto type = (EngineType) std::clamp ((int) std::lround (t[P::Engine]), 0, (int) kNumEngines - 1);
    if (! started) { started = true; gen = g; slots[active].start (type, t); }
    // A new engine, a loaded preset, or a structural switch inside an engine starts the spare slot and lets the old one ring.
    const bool wipe = kill.load(); bool change = wipe || g != gen || type != slots[active].type();
    if (! change) for (int i = 0; i < kNumParams; ++i) { auto& d = paramDef (i); if (d.type == PType::Choice && (d.section == Section::Engine || i == P::Guitar) && i != P::TapeSync && relevant (type, i) && t[i] != slots[active].params()[i]) { change = true; break; } }
    if (change)
    {
        auto& next = slots[1 - active];
        if (! next.idle()) next.hurry (0.02f);
        else if (next.cleanFor (type)) { slots[active].retire (wipe ? 0.015f : t[P::Spill] > 0.5f ? t[P::SpillTime] : 0.03f); if (wipe) kill = false; next.start (type, t); active = 1 - active; gen = g; change = false; }
    }
    for (auto& s : slots) s.clean();

    const float up = (float) (kChunk / (0.06 * fs)), dn = (float) (kChunk / (std::max (0.02f, t[P::HoldRelease]) * fs));
    auto go = [&] (float& v, bool on) { v = on ? std::min (1.0f, v + up) : std::max (0.0f, v - dn); }; go (freeze, t[P::Freeze] > 0.5f); go (infinite, t[P::Infinite] > 0.5f);

    const bool byp = t[P::Bypass] > 0.5f, persist = t[P::Persist] > 0.5f;
    for (int i = 0; i < 2; ++i) slots[i].tick (change && i == active ? slots[i].params() : t, bpm, freeze, infinite, ! byp);
    // engine-level gains are smoothed over several control periods
    auto glide = [&] (Ramp& r, float v) { r.set (! r.primed || std::abs (v - r.end) < 1e-5f ? v : r.end + 0.12f * (v - r.end)); };
    // Hosts store parameters as 0..1, so 0 dB or 0 % can come back a hair off. Treat that as exact.
    auto level = [] (float db) { return std::abs (db) < 1e-3f ? 1.0f : dbToGain (db); };
    const float m = t[P::Mix] < 1e-3f ? 0.0f : t[P::Mix] > 99.999f ? 1.0f : t[P::Mix] * 0.01f; const int mode = (int) std::lround (t[P::DryMode]);
    glide (dry, mode == 2 ? 0.0f : mode == 1 || m <= 0 ? 1.0f : m >= 1 ? 0.0f : (float) std::cos (0.5 * kPi * m));
    glide (bypass, byp ? 1.0f : 0.0f); glide (wetByp, byp && ! persist ? 0.0f : 1.0f); glide (outG, level (t[P::OutputLevel]));
    const int im = (int) std::lround (t[P::InputMode]); const float ig = level (t[P::InputLevel]); static const float M[4][4] = { {1,0,0,1}, {.5f,.5f,.5f,.5f}, {1,0,1,0}, {0,1,0,1} };
    glide (inLL, ig * M[im][0]); glide (inLR, ig * M[im][1]); glide (inRL, ig * M[im][2]); glide (inRR, ig * M[im][3]);
    const int cab = (int) std::lround (t[P::CabType]); cabWet.tick (cab, fs); cabDry.tick (t[P::CabRoute] > 0.5f ? cab : 0, fs); protect = t[P::Protect] > 0.5f; activeType = slots[active].type();
}

void ReverbEngine::process (const float* inL, const float* inR, float* outL, float* outR, int n, const float* t, uint32_t g, double bpm)
{
    DenormalGuard guard; float pi[2] = {}, po[2] = {}, wl = 0;
    for (int pos = 0; pos < n;)
    {
        if (phase == 0) tick (t, g, bpm);
        const int m = std::min (n - pos, kChunk - phase); const float* L = inL + pos; const float* R = inR + pos;
        float a[kChunk], b[kChunk], wL[kChunk] = {}, wR[kChunk] = {}, dg[kChunk], dL[kChunk], dR[kChunk];
        for (int k = 0; k < m; ++k)
        {
            float l = L[k], r = R[k]; if (! (std::abs (l) < 1e6f)) l = 0; if (! (std::abs (r) < 1e6f)) r = 0;   // reject NaN and runaway input
            dL[k] = l; dR[k] = r; dg[k] = 1; pi[0] = std::max (pi[0], std::abs (l)); pi[1] = std::max (pi[1], std::abs (r));
            a[k] = inLL.next() * l + inLR.next() * r; b[k] = inRL.next() * l + inRR.next() * r;
        }
        for (auto& s : slots) s.process (a, b, wL, wR, dg, m);
        cabWet.run (wL, wR, m); cabDry.run (dL, dR, m);
        for (int k = 0; k < m; ++k)
        {
            const float by = bypass.next(), wb = wetByp.next(), o = lerp (outG.next(), 1.0f, by), d = dry.next() * dg[k]; wl = std::max (wl, std::abs (wL[k]));
            const float rawL = std::abs (L[k]) < 1e6f ? L[k] : 0, rawR = std::abs (R[k]) < 1e6f ? R[k] : 0;
            float l = lerp (dL[k] * d, rawL, by) * o + wL[k] * wb * o, r = lerp (dR[k] * d, rawR, by) * o + wR[k] * wb * o;
            if (protect && by < 1)
            {   // linked gain rider: untouched below -0.5 dBFS, never exceeds it
                const float pk = std::max (std::abs (l), std::abs (r)); const float want = pk > 0.944f ? 0.944f / pk : 1.0f;
                limiter = want < limiter ? want : limiter + limRel * (want - limiter); if (limiter > 0.99999f) limiter = 1; l *= limiter; r *= limiter;
            }
            outL[pos + k] = l; outR[pos + k] = r; po[0] = std::max (po[0], std::abs (l)); po[1] = std::max (po[1], std::abs (r));
        }
        pos += m; phase = (phase + m) % kChunk;
    }
    auto up = [] (std::atomic<float>& a, float v) { if (v > a.load (std::memory_order_relaxed)) a.store (v, std::memory_order_relaxed); };
    for (int c = 0; c < 2; ++c) { up (inPeak[c], pi[c]); up (outPeak[c], po[c]); } up (wetLevel, wl);
}

} // namespace gw
