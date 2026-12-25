#pragma once
#include "Amp.h"
#include "Capture.h"
#include "Effects.h"
#include "FactoryCabs.h"
#include "GravewakeModule.h"
#include "InputStage.h"
#include "Metronome.h"
#include "Organ.h"
#include "Params.h"
#include "Shutter.h"
#include "TestRiff.h"
#include "ToneModules.h"
#include "Tuner.h"

namespace vx
{
/** Modules that can be moved. Input, DI Match and Auto Input always come first, Output always last. */
enum Module { mGate, mChug, mDirt, mPitch, mNam, mNam2, mNam3, mAmp, mThick, mPar, mCab, mOrgan, mEq, mLofi, mFlutter, mChorus, mStutter, mDelay, mReverb, kNumModules };
inline const char* const kModuleNames[] { "Gate", "Chug", "Low Dirt", "Pitch", "NAM", "NAM 2", "NAM 3", "Amplifier", "Thicken", "Parallel Amp", "Cabinet", "Organ", "EQ", "Lo-Fi", "Flutter", "Chorus", "Stutter-Shutter", "Delay", "Reverb" };
using ChainOrder = std::array<unsigned char, kNumModules>;
inline ChainOrder defaultOrder() { ChainOrder o {}; for (int i = 0; i < kNumModules; ++i) o[(size_t) i] = (unsigned char) i; return o; }
inline bool isValidOrder (const ChainOrder& o) { unsigned seen = 0; for (auto m : o) if (m < kNumModules) seen |= 1u << m; return seen == (1u << kNumModules) - 1; }
/** An order as one number (its rank among all 19! orders), so it can be handed to the audio thread in a single atomic step. */
inline uint64_t packOrder (const ChainOrder& o) { uint64_t v = 0; for (int i = 0; i < kNumModules; ++i) { int less = 0; for (int k = i + 1; k < kNumModules; ++k) less += o[(size_t) k] < o[(size_t) i]; v = v * (uint64_t) (kNumModules - i) + (uint64_t) less; } return v; }
inline ChainOrder unpackOrder (uint64_t v)
{
    std::array<int, kNumModules> d {}; for (int i = kNumModules - 1; i >= 0; --i) { const auto base = (uint64_t) (kNumModules - i); d[(size_t) i] = (int) (v % base); v /= base; }
    ChainOrder o {}; unsigned used = 0; for (int i = 0; i < kNumModules; ++i) { int n = d[(size_t) i]; for (int m = 0; m < kNumModules; ++m) if (! (used >> m & 1) && n-- == 0) { o[(size_t) i] = (unsigned char) m; used |= 1u << m; break; } } return o;
}

/** The complete signal chain. process() never allocates, locks or touches the disk. */
class Engine
{
    static constexpr int kChunk = 16;         // control rate: parameters are smoothed and filters updated every 16 samples
    static constexpr double kVolts = 3.0;     // volts at the amp input for 0 dBFS
    double fs = 48000; int phase = 0, osLat = 0, dirtLat = 0, pitchLat = 0; bool snap = true;
    std::array<std::atomic<float>, kNumParams> target {}; std::array<double, kNumParams> cur {}; std::array<double, kNumParams> seen {};

    AutoInput autoIn; Gate gate; Chug chug; LowDirt dirt; PitchShifter pitch; AmpBank amp { 0 }, par { AmpBank::kClassic };
    Oversampler osA, osP; Thicken thick; LoFi lofiL, lofiR; Biquad cabF[4], parF[2]; Delay waitL, waitR, ampDryL, ampDryR, dirtDryL, dirtDryR, tapDelay, rigDelay, parDelay, mainDelay, mainDelayR;
    Gate::Set gs; Chug::Set cs; LowDirt::Set ds; Thicken::Set ts;
    vfxa::GraphicEq eq; vfxa::StudioDelay delay; vfxa::StudioReverb reverb; vfxa::StudioDelay::Params dp; vfxa::StudioReverb::Params rp; Flutter flutter; Chorus chorus; Organ organ; Shutter shutter; Shutter::Set shs; double orgL[kChunk] {}, orgR[kChunk] {}, orgDry[kChunk] {}; Flutter::Set fs_; Chorus::Set chs;
    // bypass cross-fades
    struct Fade { Ramp r; bool was = false; bool active() const { return r.v > 0 || r.left > 0; } };
    Fade fDi, fGate, fChug, fDirt, fPitch, fAmp, fThk, fPar, fCab, fLofi, fMute, fFlt, fCho, fOrg, fSht;
    Ramp gIn, gAmp, gCab, gOut, gBlend, gWidth, gAlign, gInv, gEq, gOrg, gOrgAmp, gOrder, gDirect; double limG = 1; int quality = 8, osNow = 0;
    std::vector<float> riff; std::atomic<bool> riffOn { false }; size_t riffPos = 0; Ramp riffFade; bool riffWas = false;
    std::vector<float> capA, capB; std::atomic<int> capState { 0 }; int capPos = 0;

    bool changed (Param p) { if (cur[p] == seen[p]) return false; seen[p] = cur[p]; return true; }
    template <class... P> bool anyChanged (P... p) { bool c = false; ((c = changed (p) || c), ...); return c; }
    void fade (Fade& f, bool on, bool instant = false)
    { if (instant) { f.r.reset (on); f.was = on; } else if (on != f.was) { f.r.to (on ? 1 : 0, (int) (0.012 * fs)); f.was = on; } }

    void measureLatency()
    {
        const auto delay = [] (int factor) // group delay of the oversampler at low frequencies
        { Oversampler o; o.prepare (factor); double s = 0, m = 0; for (int i = 0; i < 4096; ++i) { const double h = o.process (i == 0, [] (double x) { return x; }); s += h; m += i * h; } return (int) std::lround (m / s); };
        osLat = delay (quality); dirtLat = delay (4);
    }
    void control()
    {
        const double k = 1 - std::exp (-kChunk / (0.018 * fs));
        for (int i = 0; i < kNumParams; ++i)
        {
            const double t = target[(size_t) i].load (std::memory_order_relaxed); auto& c = cur[(size_t) i];
            if (snap || kParams[i].kind != Kind::Float || std::abs (c - t) < 1e-5 * (kParams[i].max - kParams[i].min)) c = t; else c += k * (t - c);
        }
        const auto on = [&] (Param p) { return cur[p] > 0.5; }; const auto pc = [&] (Param p) { return cur[p] * 0.01; };
        const auto start = [&] (Fade& f, bool want, auto&& resetFn) { if (want && ! f.active()) resetFn(); fade (f, want, snap); };
        const bool clean = on (cleanse);

        start (fDi, on (di_on), [] {}); match.setControls ((int) cur[di_profile], pc (di_amount), pc (di_smooth)); match.updateFilters();
        start (fGate, on (gate_on), [&] { gate.reset(); });
        start (fChug, on (chug_on), [&] { chug.reset(); });
        start (fDirt, on (ld_on) && ! clean, [&] { dirt.reset(); });
        start (fPitch, on (pitch_on), [&] { pitch.reset(); });
        start (fAmp, on (amp_on), [&] { amp.reset(); osA.reset(); }); amp.select ((int) cur[amp_model], snap, fs);
        start (fThk, on (thk_on) && ! clean, [&] { thick.reset(); });
        start (fPar, on (par_on), [&] { par.reset(); osP.reset(); }); par.select ((int) cur[par_model], snap, fs);
        fade (fCab, on (cab_on), snap); start (fLofi, on (lofi_on), [&] { lofiL.reset(); lofiR.reset(); });
        fade (fFlt, on (flt_on), snap); fade (fCho, on (cho_on), snap);
        start (fOrg, on (org_on), [&] { organ.reset(); });
        if (on (sht_on) && ! fSht.active()) shutter.reset();
        fade (fSht, on (sht_on), snap);
        if (fOrg.active() || fOrg.was) { Organ::Set o; for (int b = 0; b < Organ::kBars; ++b) o.bar[(size_t) b] = target[(size_t) (org_b1 + b)].load (std::memory_order_relaxed); o.click = pc (org_click); o.attack = cur[org_att] * 0.001; o.sustain = pc (org_sus); o.drive = pc (org_drive); o.rotary = (int) cur[org_rot]; organ.set (o); }
        { const double q = on (sht_sync) ? shutterRate ((int) cur[sht_div], bpm.load (std::memory_order_relaxed)) : cur[sht_rate]; shs.rate = q; shs.mode = (int) cur[sht_mode]; shs.pattern = (int) cur[sht_pat]; shs.repeats = (int) std::lround (target[sht_rep].load()); shs.steps = clampv ((int) std::lround (target[sht_steps].load()), 1, 8); shs.key = (int) cur[sht_key]; shs.scale = (int) cur[sht_scale]; shs.open = pc (sht_open); shs.edge = cur[sht_edge] * 0.001; shs.depth = pc (sht_depth); shs.mix = pc (sht_mix); for (int i = 0; i < 8; ++i) shs.interval[(size_t) i] = (int) std::lround (target[(size_t) (sht_i1 + i)].load (std::memory_order_relaxed)); }
        fade (fMute, on (tuner_on) && on (tuner_mute), snap);

        if (anyChanged (gate_thr, gate_att, gate_rel, gate_hold, gate_hyst, gate_range)) gs = Gate::make (cur[gate_thr], cur[gate_att], cur[gate_rel], cur[gate_hold], cur[gate_hyst], cur[gate_range], fs);
        cs = { pc (chug_amt), pc (chug_att), pc (chug_tight), dbToGain (cur[chug_low]), pc (chug_sens) }; if (changed (chug_freq)) chug.setFreq (cur[chug_freq]);
        ds = { std::pow (10, 0.3 + 2.4 * pc (ld_drive)), pc (ld_sat), pc (ld_blend), dbToGain (cur[ld_out]) }; if (anyChanged (ld_freq, ld_tone)) dirt.set (cur[ld_freq], cur[ld_tone]);
        const double base = target[pitch_tune].load() + 12 * (cur[pitch_oct] - 2);
        const double semis = std::round (base) + pc (pitch_wham) * cur[pitch_rng];
        if (semis != lastSemis) { lastSemis = semis; pitch.setRatio (std::pow (2, semis / 12)); }
        pitchLat = PitchShifter::latency (base + (cur[pitch_wham] > 0 || base != 0 ? 0 : -0.001), fs);
        amp.set ({ cur[amp_drive] / 10, cur[amp_low] / 10, cur[amp_mid] / 10, cur[amp_high] / 10, cur[amp_pres] / 10 });
        ts = { pc (thk_sub), pc (thk_low), pc (thk_sat), pc (thk_blend) }; if (changed (thk_freq)) thick.set (cur[thk_freq]);
        par.set ({ cur[par_gain] / 10, cur[par_low] / 10, cur[par_mid] / 10, cur[par_high] / 10, 0.5 });
        if (anyChanged (par_lc, par_hc)) { parF[0].highpass (cur[par_lc], 0.707, fs); parF[1].lowpass (cur[par_hc], 0.707, fs); }
        if (anyChanged (cab_lc, cab_hc)) for (int c = 0; c < 2; ++c) { cabF[c * 2].highpass (cur[cab_lc], 0.707, fs); cabF[c * 2 + 1].lowpass (cur[cab_hc], 0.707, fs); }
        if (anyChanged (lofi_mode, lofi_freq)) { lofiL.set ((int) cur[lofi_mode], cur[lofi_freq]); lofiR.set ((int) cur[lofi_mode], cur[lofi_freq]); }

        std::array<double, vfxa::GraphicEq::kBands> bands; for (int b = 0; b < vfxa::GraphicEq::kBands; ++b) bands[(size_t) b] = target[(size_t) (eq_b01 + b)].load (std::memory_order_relaxed);
        eq.setGains (bands, on (eq_on));
        fs_ = { pc (flt_depth), cur[flt_rate], pc (flt_wow), pc (flt_rand), pc (flt_vol), pc (flt_blend) };
        chs = { cur[cho_rate], pc (cho_depth), pc (cho_width), pc (cho_blend) }; if (anyChanged (cho_low, cho_tone)) chorus.setFilters (cur[cho_low], cur[cho_tone]);
        dp.on = on (dly_on); dp.pingPong = on (dly_ping); dp.mode = (int) cur[dly_mode]; dp.timeMs = on (dly_sync) ? syncedMs ((int) cur[dly_div], bpm.load (std::memory_order_relaxed)) : target[dly_time].load (std::memory_order_relaxed);
        dp.feedback = pc (dly_fb); dp.mix = pc (dly_mix); dp.lowCutHz = cur[dly_lc]; dp.highCutHz = cur[dly_hc]; dp.modDepth = pc (dly_mdep); dp.modRate = cur[dly_mrate]; dp.duck = pc (dly_duck); dp.diffusion = pc (dly_diff);
        const bool deep = cur[rvb_type] > 0.5; rp.on = on (rvb_on) && ! deep; gravewake.control (target, on (rvb_on) && deep, bpm.load (std::memory_order_relaxed));
        rp.program = (int) cur[rvb_prog]; rp.decayS = cur[rvb_decay]; rp.preDelayMs = cur[rvb_pre]; rp.size = pc (rvb_size); rp.diffusion = pc (rvb_diff); rp.mod = pc (rvb_mod); rp.lowRT = cur[rvb_lowrt]; rp.highRT = cur[rvb_hirt];
        rp.early = pc (rvb_early); rp.lowCutHz = cur[rvb_lc]; rp.highCutHz = cur[rvb_hc]; rp.width = pc (rvb_width); rp.mix = pc (rvb_mix);

        const auto ramp = [&] (Ramp& r, double v) { if (snap) r.reset (v); else r.to (v, kChunk); };
        ramp (gIn, dbToGain (cur[in_gain])); ramp (gAmp, dbToGain (cur[amp_out])); ramp (gCab, dbToGain (cur[cab_level])); ramp (gOut, dbToGain (cur[out_gain]) * 0.55);
        ramp (gBlend, pc (par_blend)); ramp (gWidth, pc (cab_width)); ramp (gAlign, cur[par_align] * 0.001 * fs);
        invG += (snap ? 1 : 0.15) * ((on (par_inv) ? -1.0 : 1.0) - invG); ramp (gInv, invG); { const double m = pc (org_mix); const bool own = cur[org_route] < 0.5 && where[mOrgan] > head(); orgOwn += (snap ? 1 : 0.1) * ((own ? 1 : 0) - orgOwn); ramp (gOrg, m); ramp (gOrgAmp, orgOwn); } ramp (gEq, on (eq_on) ? dbToGain (cur[eq_level]) : 1.0);
        static const Param n0[] { nam_on, nam2_on, nam3_on, pnam_on }; int wait = 0;
        for (int u = 0; u < 4; ++u)
        {
            const Param o = n0[u]; const auto at = [&] (int k) { return cur[(size_t) (o + k)]; }; // on, mode, match, in, out, blend
            if (u < 3) units[(size_t) u].control (namSlots[(size_t) u], at (0) > 0.5, (int) at (1), at (5) * 0.01, at (2) > 0.5, dbToGain (at (3)), dbToGain (at (4)), snap);
            else units[3].control (namSlots[3], at (0) > 0.5 && fPar.was, 1 + (int) at (1), 1, true, dbToGain (at (2)), dbToGain (at (3)), snap);
            auto& n = units[(size_t) u]; if (n.run && n.mode > 0) wait = std::max (wait, n.latency);
        }
        for (auto& n : units) n.align.len = osLat + std::max (0, wait - n.latency);
        if (wait > 0) waitL.len = waitR.len = wait; ampWait = wait;
        waitW = snap || std::abs ((wait > 0) - waitW) < 1e-4 ? (wait > 0) : waitW + 0.06 * ((wait > 0) - waitW); ramp (gWait, waitW);
        double keep = 1; for (size_t u = 0; u < 3; ++u) if (units[u].run && units[u].mode == 2) keep *= 1 - units[u].w;
        { const double t = keep < 1e-3 ? 1 : 0; direct = snap || std::abs (t - direct) < 1e-4 ? t : direct + 0.06 * (t - direct); ramp (gDirect, direct); }

        // a new order is applied while the output is faded out
        const auto req = orderReq.load (std::memory_order_relaxed);
        if (snap) { takeOrder (req); gOrder.reset (1); orderFading = false; }
        else if (req != orderNow) { if (orderFading && gOrder.left == 0) { takeOrder (req); gOrder.to (1, (int) (0.02 * fs)); orderFading = false; } else if (! orderFading) { gOrder.to (0, (int) (0.008 * fs)); orderFading = true; } }
        else if (orderFading) { orderFading = false; gOrder.to (1, (int) (0.02 * fs)); }
        const auto between = [&] (int to) { int l = 0; for (int i = where[mAmp] + 1; i < to; ++i) l += delayOf (order[(size_t) i]); return l; };
        rigAt = std::max (where[mAmp], where[mCab]); mixAt = std::max (rigAt, where[mPar]);
        tapDelay.len = osLat + between (where[mThick]); rigDelay.len = between (rigAt); parExtra = between (mixAt);
        ms_ = { on (met_on) && ! offline, on (met_accent), metTempo > 0 ? metTempo : cur[met_bpm], pc (met_vol), (int) cur[met_beats] + 1, (int) cur[met_sub] + 1, (int) cur[met_sound] };
        mainCab.control(); sideCab.control(); parCab.control(); gate.publish(); chug.publish(); snap = false;
    }
    double orgOwn = 1; Metronome::Set ms_; double metTempo = 0; double lastSemis = 1e9, invG = 1; double waitW = 0; Ramp gWait;
    ChainOrder order = defaultOrder(); std::array<int, kNumModules> where {}; uint64_t orderNow = 0; std::atomic<uint64_t> orderReq { 0 }; bool orderFading = false;
    int rigAt = 0, mixAt = 0, parExtra = 0, ampWait = 0, sideLeft = 0; double direct = 0;
    double bl[kChunk] {}, br[kChunk] {}, second[kChunk] {}, rigKeep[kChunk] {}, rigDir[kChunk] {};
    void takeOrder (uint64_t v) { orderNow = v; order = unpackOrder (v); for (int i = 0; i < kNumModules; ++i) where[order[(size_t) i]] = i; }
    /** Where the clean guitar ends: the first capture used as a pedal, or the amplifier. The organ and the note tracker listen here. */
    int head() const { int h = where[mAmp]; for (int u = 0; u < 3; ++u) if (units[(size_t) u].run && units[(size_t) u].mode == 0) h = std::min (h, where[(size_t) (mNam + u)]); return h; }
    int delayOf (int m) const // audio thread: samples a module adds to the main path right now
    {
        if (m >= mNam && m <= mNam3) { const auto& u = units[(size_t) (m - mNam)]; return u.run && u.mode == 0 && u.wOn > 0.5 ? u.latency : 0; }
        return m == mDirt ? dirtLat : m == mPitch ? (fPitch.was ? pitchLat : 0) : m == mAmp ? osLat + ampWait : m == mFlutter ? (fFlt.was ? Flutter::latency (fs) : 0) : 0;
    }

    /** One capture. Mode 0: pedal, in series. 1 and 2: amp and full rig, beside the built-in amplifier. */
    struct Unit
    {
        CaptureSlot* slot = nullptr; double w = 0, wOn = 0; Ramp gain, path, in, out; Delay dryL, dryR, align; bool run = false, match = true; int mode = 0, latency = 0; float buf[kChunk] {};
        void prepare (double fs, CaptureSlot& s) { slot = &s; s.prepare (fs); dryL.prepare (2048); dryR.prepare (2048); align.prepare (4096); w = wOn = 0; run = false; }
        void control (CaptureSlot& s, bool on, int want, double blend, bool m, double gi, double go, bool snap)
        {
            slot = &s; s.control(); on = on && s.current() != nullptr; match = m; if (snap || w < 1e-4) mode = want; // a change of use fades out first
            const auto glide = [&] (double& v, double t) { v = snap || std::abs (t - v) < 1e-4 ? t : v + 0.06 * (t - v); }; glide (w, on && mode == want ? blend : 0); glide (wOn, on ? 1 : 0);
            const auto ramp = [&] (Ramp& r, double v) { if (snap) r.reset (v); else r.to (v, kChunk); }; ramp (gain, w); ramp (path, wOn); ramp (in, gi); ramp (out, go);
            run = s.current() != nullptr && (on || w > 0 || wOn > 0); if (s.current()) latency = s.current()->latency; dryL.len = dryR.len = latency;
        }
        void process (const double* x, int n) // result in buf
        { if (! run) { std::fill (buf, buf + kChunk, 0.0f); return; } float t[kChunk]; for (int i = 0; i < n; ++i) t[i] = (float) x[i] * (float) in.next(); slot->process (t, buf, n, match, mode == 0); for (int i = 0; i < n; ++i) buf[i] *= (float) out.next(); }
        void pedal (double* l, double* r, int n)
        {
            if (! run || mode != 0) { for (int i = 0; i < n; ++i) { dryL.push (l[i]); dryR.push (r[i]); } return; }
            double x[kChunk]; for (int i = 0; i < n; ++i) x[i] = 0.5 * (l[i] + r[i]);
            process (x, n); for (int i = 0; i < n; ++i) { const double g = gain.next(), p = path.next(); l[i] += p * (dryL.process (l[i]) - l[i]); r[i] += p * (dryR.process (r[i]) - r[i]); l[i] += g * (buf[i] - l[i]); r[i] += g * (buf[i] - r[i]); }
        }
        bool beside() const { return run && mode != 0; }
    };
    std::array<Unit, 4> units; // NAM, NAM 2, NAM 3, and the parallel amp's own

    /** Runs a mono module on the sum of both channels. */
    template <class F> void mono (Fade& fd, int n, F&& f) { for (int i = 0; i < n; ++i) { const double w = fd.r.next(); if (w > 0) { const double y = f (0.5 * (bl[i] + br[i])); bl[i] += w * (y - bl[i]); br[i] += w * (y - br[i]); } } }
    template <class F> void stereo (Fade& fd, int n, F&& f) { for (int i = 0; i < n; ++i) { const double w = fd.r.next(); double a = bl[i], b = br[i]; f (a, b, w > 0); if (w > 0) { bl[i] += w * (a - bl[i]); br[i] += w * (b - br[i]); } } }
    /** Block effects in single precision. Nothing broken may enter their feedback loops. */
    template <class F> void floats (int n, F&& f) { float a[kChunk], b[kChunk]; for (int i = 0; i < n; ++i) { if (! (std::isfinite (bl[i]) && std::isfinite (br[i]))) bl[i] = br[i] = 0; a[i] = (float) bl[i]; b[i] = (float) br[i]; } f (a, b); for (int i = 0; i < n; ++i) { bl[i] = a[i]; br[i] = b[i]; } }
    void listen (int n, bool tracker, bool organs)
    {
        for (int i = 0; i < n; ++i)
        {
            const double x = 0.5 * (bl[i] + br[i]); if (tracker) shutter.track (x); if (! organs) continue;
            const double w = fOrg.r.next(), m = gOrg.next(), own = gOrgAmp.next(), into = w * (1 - own); double a = 0, b = 0;
            if (w > 0) { organ.process (x, a, b); const double d = 1 - into * std::max (0.0, 2 * m - 1), y = into * std::min (1.0, 2 * m) * (a + b) * 1.1; bl[i] = bl[i] * d + y; br[i] = br[i] * d + y; }
            orgL[i] = a * 6.5 * w * own * std::min (1.0, 2 * m); orgR[i] = b * 6.5 * w * own * std::min (1.0, 2 * m); orgDry[i] = 1 - w * own * std::max (0.0, 2 * m - 1);
        }
    }
    void amplifier (int n)
    {
        double x[kChunk]; for (int i = 0; i < n; ++i) x[i] = 0.5 * (bl[i] + br[i]);
        for (auto& u : units) if (u.beside()) u.process (x, n);
        for (int i = 0; i < n; ++i)
        {
            double nd[4], wA[4], wR[4], heard = 1;
            for (size_t u = 0; u < 4; ++u) { auto& q = units[u]; const bool on = q.beside(); const double g = on ? q.gain.next() : 0; nd[u] = q.align.process (on ? q.buf[i] : 0.0); wA[u] = q.mode == 1 ? g : 0; wR[u] = q.mode == 2 ? g : 0; if (u < 3) heard *= 1 - g; }
            { const double w = gWait.next(); bl[i] += w * (waitL.process (bl[i]) - bl[i]); br[i] += w * (waitR.process (br[i]) - br[i]); }
            const double pre = 0.5 * (bl[i] + br[i]); double l = ampDryL.process (bl[i]) * 0.8, r = ampDryR.process (br[i]) * 0.8; tapDelay.push (pre);
            { const double w = fAmp.r.next(); if (w > 0 && heard > 1e-4) { const double y = osA.process (pre * kVolts, [this] (double v) { return amp.process (v); }) * gAmp.next() * amp.level(); l += w * (y - l); r += w * (y - r); } else { gAmp.next(); amp.level(); } }
            for (size_t u = 0; u < 3; ++u) { l += wA[u] * (nd[u] - l); r += wA[u] * (nd[u] - r); }

            // A full rig brings its own cabinet. On its own it runs through the rest of the chain and skips ours; blended with the amp it joins after our cabinet.
            double keep = 1, add = 0; for (size_t u = 0; u < 3; ++u) { keep *= 1 - wR[u]; add = add * (1 - wR[u]) + wR[u] * nd[u] * 1.15; }
            const double d = gDirect.next(); if (d > 0) { l += d * (add - l); r += d * (add - r); }
            bl[i] = l; br[i] = r; rigDir[i] = 1 - d; rigKeep[i] = 1 - (1 - keep) * (1 - d); rigDelay.push (add * (1 - d));

            if (! fPar.active()) { second[i] = 0; par.level(); continue; }
            const double pl = par.level(); double y = wA[3] + wR[3] > 0.9999 ? 0.0 : osP.process (pre * kVolts, [this] (double v) { return par.process (v); }) * pl; y += wA[3] * (nd[3] - y);
            float ql, qr; parCab.process ((float) y, ql, qr); double q = 0.5 * (ql + qr); q += wR[3] * (nd[3] * 1.15 - q); second[i] = parF[1].process (parF[0].process (q));
        }
    }
    void cabinet (int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double m = 0.5 * (bl[i] + br[i]), s = 0.5 * (bl[i] - br[i]), w = fCab.r.next() * (where[mCab] > where[mAmp] ? rigDir[i] : 1.0), cg = gCab.next(); float cl, cr; mainCab.process ((float) m, cl, cr); double yl = cl, yr = cr;
            if (s != 0) sideLeft = (int) (0.7 * fs); // stereo effects in front of the cabinet: a second pass keeps the sides apart
            if (sideLeft > 0) { --sideLeft; float a, b; sideCab.process ((float) s, a, b); yl += a; yr -= b; }
            const double l = bl[i] + w * (cabF[1].process (cabF[0].process (yl)) * cg - bl[i]), r = br[i] + w * (cabF[3].process (cabF[2].process (yr)) * cg - br[i]);
            const double mid = 0.5 * (l + r), side = 0.5 * (l - r) * gWidth.next(); bl[i] = mid + side; br[i] = mid - side;
        }
    }
    void rigJoin (int n) { const int len = rigDelay.len; for (int i = 0; i < n; ++i) if (rigKeep[i] < 1) { const double y = rigDelay.at (len + n - 1 - i); bl[i] = bl[i] * rigKeep[i] + y; br[i] = br[i] * rigKeep[i] + y; } }
    void parallelJoin (int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double al = gAlign.next(), b = gBlend.next(), iv = gInv.next(), pw = fPar.r.next(); if (pw <= 0) { parDelay.push (0); continue; }
            parDelay.push (second[i] * iv); mainDelay.push (bl[i]); mainDelayR.push (br[i]); capture (0.5 * (bl[i] + br[i]), iv * parDelay.at (parExtra));
            const double pd = parDelay.read (1 + parExtra + std::max (0.0, al)), back = 1 + std::max (0.0, -al), ps = std::sqrt (b), ms = std::sqrt (1 - b), l = mainDelay.read (back) * ms + pd * ps, r = mainDelayR.read (back) * ms + pd * ps;
            bl[i] += pw * (l - bl[i]); br[i] += pw * (r - br[i]);
        }
    }
    void run (int m, int n)
    {
        switch (m)
        {
            case mGate:  for (int i = 0; i < n; ++i) { const double w = fGate.r.next(); if (w > 0) { gate.process (0.5 * (bl[i] + br[i]), gs); const double g = 1 + w * (gate.level() - 1); bl[i] *= g; br[i] *= g; } } break;
            case mChug:  mono (fChug, n, [&] (double x) { return chug.process (x, cs); }); break;
            case mDirt:
                for (int i = 0; i < n; ++i)
                {
                    const double x = 0.5 * (bl[i] + br[i]), w = fDirt.r.next(); bl[i] = dirtDryL.process (bl[i]); br[i] = dirtDryR.process (br[i]); if (w <= 0) continue;
                    const double y = dirt.process (x, ds); bl[i] += w * (y - bl[i]); br[i] += w * (y - br[i]);
                }
                break;
            case mPitch: mono (fPitch, n, [&] (double x) { return pitch.process (x, cur[pitch_mix] * 0.01, pitchLat); }); break;
            case mNam: case mNam2: case mNam3: units[(size_t) (m - mNam)].pedal (bl, br, n); break;
            case mAmp:   amplifier (n); break;
            case mThick:
            {
                const bool after = where[mThick] > where[mAmp];
                for (int i = 0; i < n; ++i) { const double w = fThk.r.next(); if (w > 0) { const double x = 0.5 * (bl[i] + br[i]), y = w * (thick.process (after ? tapDelay.at (tapDelay.len + n - 1 - i) : x, x, ts) - x); bl[i] += y; br[i] += y; } }
                break;
            }
            case mCab:   cabinet (n); break;
            case mOrgan: if (where[mOrgan] > head()) for (int i = 0; i < n; ++i) { bl[i] = bl[i] * orgDry[i] + orgL[i]; br[i] = br[i] * orgDry[i] + orgR[i]; } break;
            case mEq:    floats (n, [&] (float* a, float* b) { eq.process (a, b, n); }); for (int i = 0; i < n; ++i) { const double g = gEq.next(); bl[i] *= g; br[i] *= g; } break;
            case mLofi:  for (int i = 0; i < n; ++i) { const double w = fLofi.r.next(); if (w > 0) { const double d = cur[lofi_dist] * 0.01, b = cur[lofi_blend] * 0.01 * w; bl[i] = lofiL.process (bl[i], d, b); br[i] = lofiR.process (br[i], d, b); } } break;
            case mFlutter: stereo (fFlt, n, [&] (double& a, double& b, bool on) { if (on) flutter.process (a, b, fs_); else flutter.feed (a, b); }); break;
            case mChorus:  stereo (fCho, n, [&] (double& a, double& b, bool on) { if (on) chorus.process (a, b, chs); else chorus.feed (a, b); }); break;
            case mStutter: stereo (fSht, n, [&] (double& a, double& b, bool on) { if (on) shutter.process (a, b, shs); else shutter.feed (a, b); }); break;
            case mDelay:   floats (n, [&] (float* a, float* b) { delay.process (a, b, n, dp); }); break;
            case mReverb:  floats (n, [&] (float* a, float* b) { reverb.process (a, b, n, rp); gravewake.process (a, b, n); }); break;
            default: break; // Parallel Amp: see parallelJoin()
        }
    }
public:
    GravewakeModule gravewake; DIMatch match; Tuner tuner; ConvolverSlot mainCab, sideCab, parCab; std::array<CaptureSlot, 4> namSlots; Metronome metronome;
    std::atomic<float> inPeak { 0 }, outPeakL { 0 }, outPeakR { 0 }, limiting { 0 };
    std::atomic<bool> inClip { false }; std::atomic<double> bpm { 120 }; // host tempo, for the synced delay
    static double shutterRate (int div, double tempo) { static const double beats[] { 1, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125, 0.0625 }; return clampv (tempo, 20.0, 400.0) / 60 / beats[clampv (div, 0, 6)]; } // steps per second
    static double syncedMs (int div, double tempo)
    { static const double beats[] { 4, 2, 1.5, 1, 2.0 / 3, 0.75, 0.5, 1.0 / 3, 0.25 }; return clampv (beats[clampv (div, 0, 8)] * 60000 / clampv (tempo, 20.0, 400.0), 1.0, 2500.0); }

    Engine() { takeOrder (0); for (int i = 0; i < kNumParams; ++i) target[(size_t) i].store (kParams[i].def); }
    void set (int p, float v) { target[(size_t) p].store (v, std::memory_order_relaxed); }
    float get (int p) const { return target[(size_t) p].load (std::memory_order_relaxed); }
    float autoGainDb() const { return autoIn.current.load(); }
    void recallAutoGain (float db) { autoIn.recall.store (db); }
    float gateGain() const { return gate.gain.load(); }
    int shutterStep() const { return fSht.was ? shutter.step.load() : -1; }
    float palmMute() const { return chug.palm.load(); }

    bool offline = false; // set before prepare(): bounces always use the highest oversampling
    /** Not real-time: call while audio is stopped. */
    void prepare (double sampleRate)
    {
        fs = sampleRate; const int q = offline ? 2 : (int) target[quality_].load(); quality = q == 0 ? 4 : q == 2 ? 16 : 8;
        if (fs > 50000) quality = std::max (2, quality / (fs > 100000 ? 4 : 2)); // same internal rate at higher sample rates
        match.prepare (fs); autoIn.prepare (fs); gate.prepare (fs); chug.prepare (fs); dirt.prepare (fs); pitch.prepare (fs); thick.prepare (fs); tuner.prepare (fs); lofiL.prepare (fs); lofiR.prepare (fs);
        eq.prepare (fs); delay.prepare (fs); reverb.prepare (fs); gravewake.prepare (fs); flutter.prepare (fs); chorus.prepare (fs);
        osA.prepare (quality); osP.prepare (quality); amp.prepare (fs * quality); par.prepare (fs * quality); measureLatency();
        for (auto& b : cabF) b.reset();
        for (auto& b : parF) b.reset();
        for (auto* d : { &ampDryL, &ampDryR, &dirtDryL, &dirtDryR }) d->prepare (64);
        const int most = (int) (0.05 * fs) + 8300; for (auto* d : { &tapDelay, &rigDelay, &parDelay }) d->prepare (most); sideLeft = 0;
        waitL.prepare (2048); waitR.prepare (2048); waitW = 0; for (size_t u = 0; u < 4; ++u) units[u].prepare (fs, namSlots[u]);
        ampDryL.len = ampDryR.len = osLat; dirtDryL.len = dirtDryR.len = dirtLat;
        for (auto* d : { &mainDelay, &mainDelayR }) d->prepare ((int) (0.005 * fs) + 8);
        metronome.prepare (fs); organ.prepare (fs); shutter.prepare (fs); mainCab.prepare (fs); sideCab.prepare (fs); parCab.prepare (fs); seen.fill (1e30); lastSemis = 1e9; phase = 0; snap = true; limG = 1;
        riff = TestRiff::render (fs); riffPos = 0; riffFade.reset (0); riffWas = false; capA.assign (16384, 0.0f); capB.assign (16384, 0.0f); capState = 0;
        control(); snap = true;
    }
    /** Delay of the chain in samples for the current settings. */
    int latency() const
    {
        int l = osLat + dirtLat;
        if (get (pitch_on) > 0.5f) { const double b = std::round (get (pitch_tune)) + 12 * (get (pitch_oct) - 2); l += PitchShifter::latency (b, fs); }
        if (get (par_on) > 0.5f) l += 1 + (int) std::lround (std::max (0.0, -get (par_align) * 0.001 * fs));
        int beside = 0; static const Param n0[] { nam_on, nam2_on, nam3_on };
        for (size_t u = 0; u < 3; ++u) if (get (n0[u]) > 0.5f && namSlots[u].isLoaded()) { if (get (n0[u] + 1) < 0.5f) l += namSlots[u].latency(); else beside = std::max (beside, namSlots[u].latency()); }
        if (get (par_on) > 0.5f && get (pnam_on) > 0.5f && namSlots[3].isLoaded()) beside = std::max (beside, namSlots[3].latency());
        l += beside;
        if (get (flt_on) > 0.5f) l += Flutter::latency (fs);
        return l;
    }
    double tailSeconds() const
    {
        double t = 0.6;
        if (get (dly_on) > 0.5f) { const double ms = get (dly_sync) > 0.5f ? syncedMs ((int) get (dly_div), bpm) : get (dly_time), fb = get (dly_fb) * 0.01; t += std::min (60.0, 2 * ms * 0.001 * (1 + (fb > 0.01 ? 6.9 / -std::log (fb) : 0.0))); }
        if (get (rvb_on) > 0.5f && get (rvb_type) > 0.5f) t += GravewakeModule::tail (target);
        else if (get (rvb_on) > 0.5f) t += get (rvb_decay) * std::max (1.0f, get (rvb_lowrt)) + get (rvb_pre) * 0.001;
        return t;
    }
    /** Audio thread, before process(): host tempo (0 = none) and position in quarter notes when it is playing. */
    void setTransport (double tempo, bool playing, double quarter)
    {
        const bool follow = get (met_sync) > 0.5f; metTempo = follow ? tempo : 0; metronome.hosted = follow && playing; bpm = tempo > 0 ? tempo : get (met_bpm);
        if (metronome.hosted) metronome.locate (quarter - latency() * tempo / 60 / fs); // lines the click up with the delay-compensated guitar
        if (playing && tempo > 0 && get (sht_sync) > 0.5f) shutter.locate ((quarter - latency() * tempo / 60 / fs) * shutterRate ((int) get (sht_div), tempo) * 60 / tempo);
    }
    /** Gives the main cabinet its impulse response. */
    void giveCab (const Impulse& ir) { mainCab.give (std::make_unique<Convolver> (ir)); sideCab.give (std::make_unique<Convolver> (ir)); }
    /** Rearranges the movable modules. Safe from any thread; ignored unless every module appears exactly once. */
    void setOrder (const ChainOrder& o) { if (isValidOrder (o)) orderReq.store (packOrder (o)); }
    ChainOrder getOrder() const { return unpackOrder (orderReq.load()); }
    void playRiff (bool on) { riffOn = on; }
    bool riffPlaying() const { return riffOn; }

    // Auto Align: capture both paths, then compare them off the audio thread.
    void startAlign() { if (capState != 1) { capState = 1; } }
    bool alignReady() const { return capState == 2; }
    /** Best offset (ms) and polarity for the parallel amp; `ok` is false when nothing useful was captured. */
    struct Alignment { double ms; bool invert, ok; };
    Alignment finishAlign()
    {
        const int M = (int) (0.002 * fs), n = (int) capA.size(); double ea = 0, best = 0; int lag = 0; double eb = 0;
        for (int i = M; i < n - M; ++i) { ea += capA[(size_t) i] * capA[(size_t) i]; eb += capB[(size_t) i] * capB[(size_t) i]; }
        if (ea > 1e-3 && eb > 1e-3) for (int L = -M; L <= M; ++L) // main[i] against parallel delayed by L
        { double c = 0; for (int i = M; i < n - M; ++i) c += capA[(size_t) i] * capB[(size_t) (i - L)]; if (std::abs (c) > std::abs (best)) { best = c; lag = L; } }
        capState = 0; return { lag * 1000.0 / fs, best < 0, ea > 1e-3 && eb > 1e-3 };
    }

    void process (const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        double pIn = 0, pL = 0, pR = 0;
        for (int at = 0; at < n;)
        {
        if (phase == 0) control();
        const int len = std::min (kChunk - phase, n - at), end = at + len; phase = (phase + len) % kChunk;
        for (int i = at; i < end; ++i) // input stage
        {
            const int src = (int) cur[in_source];
            double x = src == 0 || inR == nullptr ? inL[i] : src == 1 ? inR[i] : 0.5 * (inL[i] + inR[i]);
            if (! std::isfinite (x)) x = 0;

            // built-in audition riff replaces the guitar while it plays
            const bool want = riffOn.load (std::memory_order_relaxed);
            if (want != riffWas) { riffWas = want; riffFade.to (want ? 1 : 0, (int) (0.01 * fs)); }
            const double rf = riffFade.next();
            if (rf > 0) { x += rf * (riff[riffPos] - x); if (++riffPos >= riff.size()) riffPos = 0; } else riffPos = 0;

            x *= gIn.next(); tuner.push (x); match.analyse (x);
            if (fDi.active()) { const double w = fDi.r.next(), y = match.process (x); x += w * (y - x); }
            x = autoIn.process (x, cur[ai_on] > 0.5, cur[ai_target], (int) cur[ai_detect]);
            if (std::abs (x) >= 1) inClip.store (true, std::memory_order_relaxed);
            if (cur[ai_protect] > 0.5) x = AutoInput::guard (x);
            pIn = std::max (pIn, std::abs (x));

            bl[i - at] = br[i - at] = x;
        }
        const int h = head(), mine = where[mOrgan], track = where[mStutter];
        for (int k = 0; k < kNumModules; ++k)
        {
            listen (len, k == std::min (h, track), k == std::min (h, mine)); run (order[(size_t) k], len);
            if (k == rigAt) rigJoin (len);
            if (k == mixAt) parallelJoin (len);
        }
        for (int i = at; i < end; ++i)
        {
            double l = (float) bl[i - at], r = (float) br[i - at];
            const double g = gOut.next() * (1 - fMute.r.next()) * gOrder.next(); l *= g; r *= g;
            if (cur[out_limit] > 0.5)
            {
                const double pk = std::max (std::abs (l), std::abs (r)), need = pk > 0.89 ? 0.89 / pk : 1;
                limG = std::min (need, limG + (1 - limG) * (8.0 / fs)); l *= limG; r *= limG;
            }
            else limG = 1;
            if (! (std::isfinite (l) && std::isfinite (r))) { l = r = 0; }
            { const double c = metronome.process (ms_); if (c != 0) { l += c; r += c; l = AutoInput::guard (l); r = AutoInput::guard (r); } }
            outL[i] = (float) l; outR[i] = (float) r; pL = std::max (pL, std::abs (l)); pR = std::max (pR, std::abs (r));
        }
        at = end;
        }
        const auto meter = [] (std::atomic<float>& m, double v) { if (v > m.load (std::memory_order_relaxed)) m.store ((float) v, std::memory_order_relaxed); };
        meter (inPeak, pIn); meter (outPeakL, pL); meter (outPeakR, pR); limiting.store ((float) limG);
    }
private:
    static constexpr Param quality_ = vx::quality;
    void capture (double a, double b)
    {
        if (capState.load (std::memory_order_relaxed) != 1) { capPos = 0; return; }
        if (capPos == 0 && std::abs (a) < 0.02) return; // wait for the guitar
        capA[(size_t) capPos] = (float) a; capB[(size_t) capPos] = (float) b;
        if (++capPos >= (int) capA.size()) { capPos = 0; capState.store (2); }
    }
};
}
