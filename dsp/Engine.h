#pragma once
#include "Amp.h"
#include "Capture.h"
#include "Effects.h"
#include "FactoryCabs.h"
#include "InputStage.h"
#include "Metronome.h"
#include "Params.h"
#include "TestRiff.h"
#include "ToneModules.h"
#include "Tuner.h"

namespace vx
{
/** Modules that can be moved. Input, DI Match and Auto Input always come first, Output always last. */
enum Module { mGate, mChug, mDirt, mPitch, mNam, mNam2, mAmp, mThick, mPar, mCab, mEq, mLofi, mFlutter, mChorus, mDelay, mReverb, kNumModules };
inline const char* const kModuleNames[] { "Gate", "Chug", "Low Dirt", "Pitch", "NAM", "NAM 2", "Amplifier", "Thicken", "Parallel Amp", "Cabinet", "EQ", "Lo-Fi", "Flutter", "Chorus", "Delay", "Reverb" };
using ChainOrder = std::array<unsigned char, kNumModules>;
inline ChainOrder defaultOrder() { ChainOrder o; for (int i = 0; i < kNumModules; ++i) o[(size_t) i] = (unsigned char) i; return o; }
inline bool isValidOrder (const ChainOrder& o) { unsigned seen = 0; for (auto m : o) if (m < kNumModules) seen |= 1u << m; return seen == (1u << kNumModules) - 1; }

/** The complete signal chain. process() never allocates, locks or touches the disk. */
class Engine
{
    static constexpr int kChunk = 16;         // control rate: parameters are smoothed and filters updated every 16 samples
    static constexpr double kVolts = 3.0;     // volts at the amp input for 0 dBFS
    double fs = 48000; int phase = 0, osLat = 0, dirtLat = 0, pitchLat = 0; bool snap = true;
    std::array<std::atomic<float>, kNumParams> target {}; std::array<double, kNumParams> cur {}; std::array<double, kNumParams> seen {};

    AutoInput autoIn; Gate gate; Chug chug; LowDirt dirt; PitchShifter pitch; Amp amp { Amp::modern() }, par { Amp::classic() }, parM { Amp::modern() };
    Oversampler osA, osP, osM; Thicken thick; LoFi lofiL, lofiR; Biquad cabF[4], parF[2]; Delay ampInL, ampInR, ampDryL, ampDryR, dirtDryL, dirtDryR, tapDelay, rigDelay, parDelay, mainDelay, mainDelayR;
    Gate::Set gs; Chug::Set cs; LowDirt::Set ds; Thicken::Set ts;
    vfxa::GraphicEq eq; vfxa::StudioDelay delay; vfxa::StudioReverb reverb; vfxa::StudioDelay::Params dp; vfxa::StudioReverb::Params rp; Flutter flutter; Chorus chorus; Flutter::Set fs_; Chorus::Set chs;
    // bypass cross-fades
    struct Fade { Ramp r; bool was = false; bool active() const { return r.v > 0 || r.left > 0; } };
    Fade fDi, fGate, fChug, fDirt, fPitch, fAmp, fThk, fPar, fCab, fLofi, fMute, fFlt, fCho, fVoice;
    Ramp gIn, gAmp, gCab, gOut, gWidth, gAL, gAR, gBL, gBR, gOrder, gAmpIn, gAlign, gInv, gEq; double limG = 1; int quality = 8, osNow = 0;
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
        start (fAmp, on (amp_on), [&] { amp.reset(); osA.reset(); });
        start (fThk, on (thk_on) && ! clean, [&] { thick.reset(); });
        start (fPar, on (par_on) || on (dual_on), [&] { par.reset(); osP.reset(); parM.reset(); osM.reset(); }); fade (fVoice, on (par_voice), snap);
        fade (fCab, on (cab_on), snap); start (fLofi, on (lofi_on), [&] { lofiL.reset(); lofiR.reset(); });
        fade (fFlt, on (flt_on), snap); fade (fCho, on (cho_on), snap);
        fade (fMute, on (tuner_on) && on (tuner_mute), snap);

        if (anyChanged (gate_thr, gate_att, gate_rel, gate_hold, gate_hyst, gate_range)) gs = Gate::make (cur[gate_thr], cur[gate_att], cur[gate_rel], cur[gate_hold], cur[gate_hyst], cur[gate_range], fs);
        cs = { pc (chug_amt), pc (chug_att), pc (chug_tight), dbToGain (cur[chug_low]), pc (chug_sens) }; if (changed (chug_freq)) chug.setFreq (cur[chug_freq]);
        ds = { std::pow (10, 0.3 + 2.4 * pc (ld_drive)), pc (ld_sat), pc (ld_blend), dbToGain (cur[ld_out]) }; if (anyChanged (ld_freq, ld_tone)) dirt.set (cur[ld_freq], cur[ld_tone]);
        const double base = target[pitch_tune].load() + 12 * (cur[pitch_oct] - 2);
        const double semis = std::round (base) + pc (pitch_wham) * cur[pitch_rng];
        if (semis != lastSemis) { lastSemis = semis; pitch.setRatio (std::pow (2, semis / 12)); }
        pitchLat = PitchShifter::latency (base + (cur[pitch_wham] > 0 || base != 0 ? 0 : -0.001), fs);
        if (snap || anyChanged (amp_drive, amp_low, amp_mid, amp_high, amp_pres)) amp.set ({ cur[amp_drive] / 10, cur[amp_low] / 10, cur[amp_mid] / 10, cur[amp_high] / 10, cur[amp_pres] / 10 });
        ts = { pc (thk_sub), pc (thk_low), pc (thk_sat), pc (thk_blend) }; if (changed (thk_freq)) thick.set (cur[thk_freq]);
        if (snap || anyChanged (par_gain, par_low, par_mid, par_high)) { const Amp::Controls c { cur[par_gain] / 10, cur[par_low] / 10, cur[par_mid] / 10, cur[par_high] / 10, 0.5 }; par.set (c); parM.set (c); }
        if (anyChanged (par_lc, par_hc)) { parF[0].highpass (cur[par_lc], 0.707, fs); parF[1].lowpass (cur[par_hc], 0.707, fs); }
        if (anyChanged (cab_lc, cab_hc)) for (int c = 0; c < 2; ++c) { cabF[c * 2].highpass (cur[cab_lc], 0.707, fs); cabF[c * 2 + 1].lowpass (cur[cab_hc], 0.707, fs); }
        if (anyChanged (lofi_mode, lofi_freq)) { lofiL.set ((int) cur[lofi_mode], cur[lofi_freq]); lofiR.set ((int) cur[lofi_mode], cur[lofi_freq]); }

        std::array<double, vfxa::GraphicEq::kBands> bands; for (int b = 0; b < vfxa::GraphicEq::kBands; ++b) bands[(size_t) b] = target[(size_t) (eq_b01 + b)].load (std::memory_order_relaxed);
        eq.setGains (bands, on (eq_on));
        fs_ = { pc (flt_depth), cur[flt_rate], pc (flt_wow), pc (flt_rand), pc (flt_vol), pc (flt_blend) };
        chs = { cur[cho_rate], pc (cho_depth), pc (cho_width), pc (cho_blend) }; if (anyChanged (cho_low, cho_tone)) chorus.setFilters (cur[cho_low], cur[cho_tone]);
        dp.on = on (dly_on); dp.pingPong = on (dly_ping); dp.mode = (int) cur[dly_mode]; dp.timeMs = on (dly_sync) ? syncedMs ((int) cur[dly_div], bpm.load (std::memory_order_relaxed)) : target[dly_time].load (std::memory_order_relaxed);
        dp.feedback = pc (dly_fb); dp.mix = pc (dly_mix); dp.lowCutHz = cur[dly_lc]; dp.highCutHz = cur[dly_hc]; dp.modDepth = pc (dly_mdep); dp.modRate = cur[dly_mrate]; dp.duck = pc (dly_duck); dp.diffusion = pc (dly_diff);
        rp.on = on (rvb_on); rp.program = (int) cur[rvb_prog]; rp.decayS = cur[rvb_decay]; rp.preDelayMs = cur[rvb_pre]; rp.size = pc (rvb_size); rp.diffusion = pc (rvb_diff); rp.mod = pc (rvb_mod); rp.lowRT = cur[rvb_lowrt]; rp.highRT = cur[rvb_hirt];
        rp.early = pc (rvb_early); rp.lowCutHz = cur[rvb_lc]; rp.highCutHz = cur[rvb_hc]; rp.width = pc (rvb_width); rp.mix = pc (rvb_mix);

        const auto ramp = [&] (Ramp& r, double v) { if (snap) r.reset (v); else r.to (v, kChunk); };
        ramp (gIn, dbToGain (cur[in_gain])); ramp (gAmp, dbToGain (cur[amp_out])); ramp (gCab, dbToGain (cur[cab_level])); ramp (gOut, dbToGain (cur[out_gain]) * 0.55);
        
        if (on (dual_on)) { const double p = (1 - pc (dual_spread)) * kPi / 4, b = cur[dual_bal] * 0.01, a1 = std::min (1.0, 1 - b), b1 = std::min (1.0, 1 + b); ramp (gAL, std::cos (p) * a1); ramp (gAR, std::sin (p) * a1); ramp (gBL, std::sin (p) * b1); ramp (gBR, std::cos (p) * b1); }
        else { const double b = pc (par_blend); ramp (gAL, std::sqrt (1 - b)); ramp (gAR, std::sqrt (1 - b)); ramp (gBL, std::sqrt (b)); ramp (gBR, std::sqrt (b)); }
        ramp (gWidth, pc (cab_width)); ramp (gAlign, cur[par_align] * 0.001 * fs);
        invG += (snap ? 1 : 0.15) * ((on (par_inv) ? -1.0 : 1.0) - invG); ramp (gInv, invG); ramp (gEq, on (eq_on) ? dbToGain (cur[eq_level]) : 1.0);
        unit1.control (namSlot, on (nam_on), (int) cur[nam_mode], pc (nam_blend), on (nam_match), dbToGain (cur[nam_in]), dbToGain (cur[nam_out]), snap);
        unit2.control (nam2Slot, on (nam2_on), (int) cur[nam2_mode], pc (nam2_blend), on (nam2_match), dbToGain (cur[nam2_in]), dbToGain (cur[nam2_out]), snap);
        const int r1 = unit1.run && unit1.mode ? unit1.latency : 0, r2 = unit2.run && unit2.mode && fPar.active() ? unit2.latency : 0, D = std::max (r1, r2);
        if (D > 0) ampInL.len = ampInR.len = D; ampWait = D; ramp (gAmpIn, D > 0 ? 1 : 0); unit1.align.len = osLat + std::max (0, D - r1); unit2.align.len = osLat + std::max (0, D - r2);

        // a new order is applied while the output is faded out
        const auto req = orderReq.load (std::memory_order_relaxed);
        if (snap) { unpack (req); gOrder.reset (1); }
        else if (req != orderNow) { if (gOrder.v <= 0) { unpack (req); gOrder.to (1, (int) (0.02 * fs)); orderFading = false; } else if (! orderFading) { gOrder.to (0, (int) (0.008 * fs)); orderFading = true; } }
        else if (orderFading) { orderFading = false; gOrder.to (1, (int) (0.02 * fs)); }
        const auto between = [&] (int to) { int l = 0; for (int i = where[mAmp] + 1; i < to; ++i) l += delayOf (order[(size_t) i]); return l; };
        rigAt = std::max (where[mAmp], where[mCab]); mixAt = std::max (rigAt, where[mPar]);
        tapDelay.len = osLat + between (where[mThick]); rigDelay.len = between (rigAt); parExtra = between (mixAt);
        ms = { on (met_on) && ! offline, on (met_accent), metTempo > 0 ? metTempo : cur[met_bpm], pc (met_vol), (int) cur[met_beats] + 1, (int) cur[met_sub] + 1, (int) cur[met_sound] };

        mainCab.control(); parCab.control(); gate.publish(); chug.publish(); snap = false;
    }
    double lastSemis = 1e9, invG = 1;

    /** One capture in the chain. Mode 0 works where the module sits, 1 and 2 at the amplifier (amp / full rig). */
    struct Unit
    {
        CaptureSlot* slot = nullptr; double w = 0, wOn = 0; Ramp gain, path, in, out; Delay dryL, dryR, align; bool run = false, match = true; int mode = 0, latency = 0; float buf[kChunk] {};
        void prepare (double fs, CaptureSlot& s) { slot = &s; s.prepare (fs); for (auto* d : { &dryL, &dryR }) d->prepare (2048); align.prepare (4096); w = wOn = 0; }
        void control (CaptureSlot& s, bool on, int want, double blend, bool m, double gi, double go, bool snap)
        {
            slot = &s; s.control(); on = on && s.current() != nullptr; match = m; if (snap || w < 1e-4) mode = want; // a change of use fades out first
            const auto glide = [&] (double& v, double t) { v = snap || std::abs (t - v) < 1e-4 ? t : v + 0.06 * (t - v); }; glide (w, on && mode == want ? blend : 0); glide (wOn, on ? 1 : 0);
            const auto ramp = [&] (Ramp& r, double v) { if (snap) r.reset (v); else r.to (v, kChunk); }; ramp (gain, w); ramp (path, wOn); ramp (in, gi); ramp (out, go);
            run = s.current() != nullptr && (on || w > 0 || wOn > 0); if (s.current()) latency = s.current()->latency; dryL.len = dryR.len = latency;
        }
        void process (const double* x, int n) // result in buf
        { if (! run) { std::fill (buf, buf + kChunk, 0.0f); return; } float t[kChunk]; for (int i = 0; i < n; ++i) t[i] = (float) (x[i] * in.next()); slot->process (t, buf, n, match, mode == 0); for (int i = 0; i < n; ++i) buf[i] *= (float) out.next(); }
    };
    Unit unit1, unit2; ChainOrder order = defaultOrder(); std::array<int, kNumModules> where {}; uint64_t orderNow = 0; std::atomic<uint64_t> orderReq { pack (defaultOrder()) }; bool orderFading = false; int rigAt = 0, mixAt = 0, parExtra = 0, ampWait = 0;
    double bl[kChunk] {}, br[kChunk] {}, second[kChunk] {}; Metronome::Set ms; double metTempo = 0;

    static uint64_t pack (const ChainOrder& o) { uint64_t v = 0; for (int i = 0; i < kNumModules; ++i) v |= (uint64_t) o[(size_t) i] << (4 * i); return v; }
    static ChainOrder unpacked (uint64_t v) { ChainOrder o; for (int i = 0; i < kNumModules; ++i) o[(size_t) i] = (unsigned char) (v >> (4 * i) & 15); return o; }
    void unpack (uint64_t v) { orderNow = v; order = unpacked (v); for (int i = 0; i < kNumModules; ++i) where[order[(size_t) i]] = i; }
    int delayOf (int m) const // audio thread: samples a module adds to the main path right now
    { return m == mDirt ? dirtLat : m == mPitch ? (fPitch.was ? pitchLat : 0) : m == mNam ? (unit1.run && unit1.mode == 0 ? unit1.latency : 0) : m == mNam2 ? (unit2.run && unit2.mode == 0 ? unit2.latency : 0) : m == mAmp ? osLat + ampWait : m == mFlutter ? (fFlt.was ? Flutter::latency (fs) : 0) : 0; }

    /** Blends a mono module into both channels: `f` gets the sum and returns the new signal. */
    template <class F> void mono (Fade& fd, int n, F&& f) { for (int i = 0; i < n; ++i) { const double w = fd.r.next(); if (w > 0) { const double y = f (0.5 * (bl[i] + br[i])); bl[i] += w * (y - bl[i]); br[i] += w * (y - br[i]); } } }
    template <class F> void floats (int n, F&& f) { float a[kChunk], b[kChunk]; for (int i = 0; i < n; ++i) { if (! (std::isfinite (bl[i]) && std::isfinite (br[i]))) bl[i] = br[i] = 0; a[i] = (float) bl[i]; b[i] = (float) br[i]; } f (a, b); for (int i = 0; i < n; ++i) { bl[i] = a[i]; br[i] = b[i]; } }
    void pedal (Unit& u, int n)
    {
        if (! u.run || u.mode != 0) { for (int i = 0; i < n; ++i) { u.dryL.push (bl[i]); u.dryR.push (br[i]); } return; }
        double x[kChunk]; for (int i = 0; i < n; ++i) x[i] = 0.5 * (bl[i] + br[i]);
        u.process (x, n); for (int i = 0; i < n; ++i) { const double p = u.path.next(), g = u.gain.next(); bl[i] += p * (u.dryL.process (bl[i]) - bl[i]); br[i] += p * (u.dryR.process (br[i]) - br[i]); bl[i] += g * (u.buf[i] - bl[i]); br[i] += g * (u.buf[i] - br[i]); }
    }
    void amplifier (int n)
    {
        double m[kChunk]; for (int i = 0; i < n; ++i) m[i] = 0.5 * (bl[i] + br[i]);
        const bool n1 = unit1.run && unit1.mode != 0, pa = fPar.active(), n2 = pa && unit2.run && unit2.mode != 0; if (n1) unit1.process (m, n); if (n2) unit2.process (m, n);
        for (int i = 0; i < n; ++i)
        {
            const double wait = gAmpIn.next(); bl[i] += wait * (ampInL.process (bl[i]) - bl[i]); br[i] += wait * (ampInR.process (br[i]) - br[i]); const double pre = 0.5 * (bl[i] + br[i]);
            const double g1 = n1 ? unit1.gain.next() : 0, nd = unit1.align.process (n1 ? unit1.buf[i] : 0.0), wA = unit1.mode == 1 ? g1 : 0, wR = unit1.mode == 2 ? g1 : 0; tapDelay.push (pre);
            double l = ampDryL.process (bl[i]) * 0.8, r = ampDryR.process (br[i]) * 0.8;
            { const double w = fAmp.r.next(); if (w > 0 && wA + wR < 0.9999) { const double y = osA.process (pre * kVolts, [this] (double v) { return amp.process (v); }) * gAmp.next(); l += w * (y - l); r += w * (y - r); } else gAmp.next(); }
            bl[i] = l + wA * (nd - l); br[i] = r + wA * (nd - r); rigDelay.push (nd * 1.15); rigW[i] = wR;

            if (! pa) { second[i] = 0; fVoice.r.next(); unit2.align.push (0); continue; }
            const double g2 = n2 ? unit2.gain.next() : 0, n2d = unit2.align.process (n2 ? unit2.buf[i] : 0.0), wS = unit2.mode == 1 ? g2 : 0, wSR = unit2.mode == 2 ? g2 : 0, v2 = fVoice.r.next(); double y = 0;
            if (wS + wSR < 0.9999) { if (v2 < 1) y += (1 - v2) * osP.process (pre * kVolts, [this] (double v) { return par.process (v); }); if (v2 > 0) y += v2 * osM.process (pre * kVolts, [this] (double v) { return parM.process (v); }); }
            y += wS * (n2d - y); float ql, qr; parCab.process ((float) y, ql, qr); double q = 0.5 * (ql + qr); q += wSR * (n2d * 1.15 - q); second[i] = parF[1].process (parF[0].process (q));
        }
    }
    double rigW[kChunk] {};
    void rigMix (int n) // a full rig brings its own cabinet, so it replaces the signal after ours
    { const int len = rigDelay.len; for (int i = 0; i < n; ++i) { const double w = rigW[i]; if (w > 0) { const double y = rigDelay.at (len + n - 1 - i); bl[i] += w * (y - bl[i]); br[i] += w * (y - br[i]); } } }
    void secondMix (int n)
    {
        for (int i = 0; i < n; ++i)
        {
            const double al = gAlign.next(), iv = gInv.next(), pw = fPar.r.next(), aL = gAL.next(), aR = gAR.next(), bL = gBL.next(), bR = gBR.next(); if (pw <= 0) { parDelay.push (0); continue; }
            parDelay.push (second[i] * iv); mainDelay.push (bl[i]); mainDelayR.push (br[i]);
            if (capState.load (std::memory_order_relaxed) == 1) capture (0.5 * (bl[i] + br[i]), iv * parDelay.at (parExtra)); else capPos = 0;
            const double pd = parDelay.read (1 + parExtra + std::max (0.0, al)), back = 1 + std::max (0.0, -al), l = mainDelay.read (back) * aL + pd * bL, r = mainDelayR.read (back) * aR + pd * bR;
            bl[i] += pw * (l - bl[i]); br[i] += pw * (r - br[i]);
        }
    }
    void run (int m, int n)
    {
        switch (m)
        {
            case mGate:   for (int i = 0; i < n; ++i) { const double w = fGate.r.next(); if (w > 0) { const double x = 0.5 * (bl[i] + br[i]); gate.process (x, gs); const double g = 1 + w * (gate.level() - 1); bl[i] *= g; br[i] *= g; } } break;
            case mChug:   mono (fChug, n, [&] (double x) { return chug.process (x, cs); }); break;
            case mDirt:   for (int i = 0; i < n; ++i) { const double x = 0.5 * (bl[i] + br[i]), w = fDirt.r.next(); bl[i] = dirtDryL.process (bl[i]); br[i] = dirtDryR.process (br[i]); if (w > 0) { const double y = dirt.process (x, ds); bl[i] += w * (y - bl[i]); br[i] += w * (y - br[i]); } } break;
            case mPitch:  mono (fPitch, n, [&] (double x) { return pitch.process (x, cur[pitch_mix] * 0.01, pitchLat); }); break;
            case mNam:    pedal (unit1, n); break;
            case mNam2:   pedal (unit2, n); break;
            case mAmp:    amplifier (n); break;
            case mThick:
            {
                const bool after = where[mThick] > where[mAmp]; int i = 0;
                for (; i < n; ++i) { const double w = fThk.r.next(); if (w > 0) { const double x = 0.5 * (bl[i] + br[i]), y = thick.process (after ? tapDelay.at (tapDelay.len + n - 1 - i) : x, x, ts); bl[i] += w * (y - bl[i]); br[i] += w * (y - br[i]); } } break;
            }
            case mCab:
                for (int i = 0; i < n; ++i)
                {
                    const double x = 0.5 * (bl[i] + br[i]), w = fCab.r.next(), cg = gCab.next(); float cl, cr; mainCab.process ((float) x, cl, cr);
                    const double l = bl[i] + w * (cabF[1].process (cabF[0].process (cl)) * cg - bl[i]), r = br[i] + w * (cabF[3].process (cabF[2].process (cr)) * cg - br[i]);
                    const double mid = 0.5 * (l + r), side = 0.5 * (l - r) * gWidth.next(); bl[i] = mid + side; br[i] = mid - side;
                }
                break;
            case mEq:     floats (n, [&] (float* a, float* b) { eq.process (a, b, n); }); for (int i = 0; i < n; ++i) { const double g = gEq.next(); bl[i] *= g; br[i] *= g; } break;
            case mLofi:   for (int i = 0; i < n; ++i) { const double w = fLofi.r.next(); if (w > 0) { const double d = cur[lofi_dist] * 0.01, b = cur[lofi_blend] * 0.01 * w; bl[i] = lofiL.process (bl[i], d, b); br[i] = lofiR.process (br[i], d, b); } } break;
            case mFlutter: for (int i = 0; i < n; ++i) { const double w = fFlt.r.next(); if (w > 0) { double a = bl[i], b = br[i]; flutter.process (a, b, fs_); bl[i] += w * (a - bl[i]); br[i] += w * (b - br[i]); } else flutter.feed (bl[i], br[i]); } break;
            case mChorus: for (int i = 0; i < n; ++i) { const double w = fCho.r.next(); if (w > 0) { double a = bl[i], b = br[i]; chorus.process (a, b, chs); bl[i] += w * (a - bl[i]); br[i] += w * (b - br[i]); } else chorus.feed (bl[i], br[i]); } break;
            case mDelay:  floats (n, [&] (float* a, float* b) { delay.process (a, b, n, dp); }); break;
            case mReverb: floats (n, [&] (float* a, float* b) { reverb.process (a, b, n, rp); }); break;
            default: break; // Parallel Amp is mixed in after the cabinet, see process()
        }
    }
public:
    DIMatch match; Tuner tuner; ConvolverSlot mainCab, parCab; CaptureSlot namSlot, nam2Slot; Metronome metronome;
    std::atomic<float> inPeak { 0 }, outPeakL { 0 }, outPeakR { 0 }, limiting { 0 };
    std::atomic<bool> inClip { false }; std::atomic<double> bpm { 120 }; // host tempo, for the synced delay
    static double syncedMs (int div, double tempo)
    { static const double beats[] { 4, 2, 1.5, 1, 2.0 / 3, 0.75, 0.5, 1.0 / 3, 0.25 }; return clampv (beats[clampv (div, 0, 8)] * 60000 / clampv (tempo, 20.0, 400.0), 1.0, 2500.0); }

    Engine() { for (int i = 0; i < kNumParams; ++i) target[(size_t) i].store (kParams[i].def); }
    void set (int p, float v) { target[(size_t) p].store (v, std::memory_order_relaxed); }
    float get (int p) const { return target[(size_t) p].load (std::memory_order_relaxed); }
    float autoGainDb() const { return autoIn.current.load(); }
    void recallAutoGain (float db) { autoIn.recall.store (db); }
    float gateGain() const { return gate.gain.load(); }
    float palmMute() const { return chug.palm.load(); }

    bool offline = false; // set before prepare(): bounces always use the highest oversampling
    /** Not real-time: call while audio is stopped. */
    void prepare (double sampleRate)
    {
        fs = sampleRate; const int q = offline ? 2 : (int) target[quality_].load(); quality = q == 0 ? 4 : q == 2 ? 16 : 8;
        if (fs > 50000) quality = std::max (2, quality / (fs > 100000 ? 4 : 2)); // same internal rate at higher sample rates
        match.prepare (fs); autoIn.prepare (fs); gate.prepare (fs); chug.prepare (fs); dirt.prepare (fs); pitch.prepare (fs); thick.prepare (fs); tuner.prepare (fs); lofiL.prepare (fs); lofiR.prepare (fs);
        eq.prepare (fs); delay.prepare (fs); reverb.prepare (fs); flutter.prepare (fs); chorus.prepare (fs);
        osA.prepare (quality); osP.prepare (quality); osM.prepare (quality); amp.prepare (fs * quality); par.prepare (fs * quality); parM.prepare (fs * quality); measureLatency();
        for (auto& b : cabF) b.reset();
        for (auto& b : parF) b.reset();
        for (auto* d : { &ampDryL, &ampDryR, &dirtDryL, &dirtDryR }) d->prepare (64);
        ampDryL.len = ampDryR.len = osLat; dirtDryL.len = dirtDryR.len = dirtLat; for (auto* d : { &ampInL, &ampInR }) d->prepare (2048);
        const int most = (int) (0.03 * fs) + 4200; for (auto* d : { &tapDelay, &rigDelay, &parDelay }) d->prepare (most);
        for (auto* d : { &mainDelay, &mainDelayR }) d->prepare ((int) (0.005 * fs) + 8);
        unit1.prepare (fs, namSlot); unit2.prepare (fs, nam2Slot); metronome.prepare (fs); orderFading = false;
        mainCab.prepare (fs); parCab.prepare (fs); seen.fill (1e30); lastSemis = 1e9; phase = 0; snap = true; limG = 1;
        riff = TestRiff::render (fs); riffPos = 0; riffFade.reset (0); riffWas = false; capA.assign (16384, 0.0f); capB.assign (16384, 0.0f); capState = 0;
        control(); snap = true;
    }
    /** Delay of the chain in samples for the current settings. */
    int latency() const
    {
        int l = osLat + dirtLat;
        if (get (pitch_on) > 0.5f) { const double b = std::round (get (pitch_tune)) + 12 * (get (pitch_oct) - 2); l += PitchShifter::latency (b, fs); }
        const bool pa = get (par_on) > 0.5f || get (dual_on) > 0.5f; if (pa) l += 1 + (int) std::lround (std::max (0.0, -get (par_align) * 0.001 * fs));
        const bool a = get (nam_on) > 0.5f && namSlot.isLoaded(), b2 = get (nam2_on) > 0.5f && nam2Slot.isLoaded(); int atAmp = 0;
        if (a) { if (get (nam_mode) < 0.5f) l += namSlot.latency(); else atAmp = namSlot.latency(); }
        if (b2) { if (get (nam2_mode) < 0.5f) l += nam2Slot.latency(); else if (pa) atAmp = std::max (atAmp, nam2Slot.latency()); }
        l += atAmp;
        if (get (flt_on) > 0.5f) l += Flutter::latency (fs);
        return l;
    }
    double tailSeconds() const
    {
        double t = 0.6;
        if (get (dly_on) > 0.5f) { const double ms = get (dly_sync) > 0.5f ? syncedMs ((int) get (dly_div), bpm) : get (dly_time), fb = get (dly_fb) * 0.01; t += std::min (60.0, 2 * ms * 0.001 * (1 + (fb > 0.01 ? 6.9 / -std::log (fb) : 0.0))); }
        if (get (rvb_on) > 0.5f) t += get (rvb_decay) * std::max (1.0f, get (rvb_lowrt)) + get (rvb_pre) * 0.001;
        return t;
    }
    /** Rearranges the movable modules. Safe from any thread; ignored unless every module appears exactly once. */
    void setOrder (const ChainOrder& o) { if (isValidOrder (o)) orderReq.store (pack (o)); }
    ChainOrder getOrder() const { return unpacked (orderReq.load()); }
    /** Audio thread, before process(): host tempo (0 = none) and position in quarter notes when it is playing. */
    void setTransport (double tempo, bool playing, double quarter)
    {
        const bool follow = get (met_sync) > 0.5f; metTempo = follow ? tempo : 0; metronome.hosted = follow && playing; bpm = tempo > 0 ? tempo : get (met_bpm);
        if (metronome.hosted) metronome.locate (quarter - latency() * tempo / 60 / fs); // lines the click up with the delay-compensated guitar
    }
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
        for (int k = 0; k < kNumModules; ++k) { run (order[(size_t) k], len); if (k == rigAt) rigMix (len); if (k == mixAt) secondMix (len); }
        for (int i = at; i < end; ++i)
        {
            double l = bl[i - at], r = br[i - at];
            const double g = gOut.next() * gOrder.next() * (1 - fMute.r.next()); l *= g; r *= g;
            if (cur[out_limit] > 0.5)
            {
                const double pk = std::max (std::abs (l), std::abs (r)), need = pk > 0.89 ? 0.89 / pk : 1;
                limG = std::min (need, limG + (1 - limG) * (8.0 / fs)); l *= limG; r *= limG;
            }
            else limG = 1;
            if (! (std::isfinite (l) && std::isfinite (r))) { l = r = 0; }
            { const double c = metronome.process (ms); if (c != 0) { l += c; r += c; if (cur[out_limit] > 0.5) { l = AutoInput::guard (l); r = AutoInput::guard (r); } } }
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
