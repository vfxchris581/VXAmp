#pragma once
#include "Amp.h"
#include "Capture.h"
#include "Effects.h"
#include "FactoryCabs.h"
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
/** The complete signal chain. process() never allocates, locks or touches the disk. */
class Engine
{
    static constexpr int kChunk = 16;         // control rate: parameters are smoothed and filters updated every 16 samples
    static constexpr double kVolts = 3.0;     // volts at the amp input for 0 dBFS
    double fs = 48000; int phase = 0, osLat = 0, dirtLat = 0, pitchLat = 0; bool snap = true;
    std::array<std::atomic<float>, kNumParams> target {}; std::array<double, kNumParams> cur {}; std::array<double, kNumParams> seen {};

    AutoInput autoIn; Gate gate; Chug chug; LowDirt dirt; PitchShifter pitch; Amp amp { Amp::modern() }, par { Amp::classic() };
    Oversampler osA, osP; Thicken thick; LoFi lofiL, lofiR; Biquad cabF[4], parF[2]; Delay namDry, namAlign, ampDry, dirtDry, cleanTap, parDelay, mainDelay, mainDelayR;
    Gate::Set gs; Chug::Set cs; LowDirt::Set ds; Thicken::Set ts;
    vfxa::GraphicEq eq; vfxa::StudioDelay delay; vfxa::StudioReverb reverb; vfxa::StudioDelay::Params dp; vfxa::StudioReverb::Params rp; Flutter flutter; Chorus chorus; Organ organ; Shutter shutter; Shutter::Set shs; double orgL[kChunk] {}, orgR[kChunk] {}; Flutter::Set fs_; Chorus::Set chs;
    // bypass cross-fades
    struct Fade { Ramp r; bool was = false; bool active() const { return r.v > 0 || r.left > 0; } };
    Fade fDi, fGate, fChug, fDirt, fPitch, fAmp, fThk, fPar, fCab, fLofi, fMute, fFlt, fCho, fOrg, fSht;
    Ramp gIn, gAmp, gCab, gOut, gBlend, gWidth, gAlign, gInv, gEq, gOrg, gOrgAmp; double limG = 1; int quality = 8, osNow = 0;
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
        start (fPar, on (par_on), [&] { par.reset(); osP.reset(); });
        fade (fCab, on (cab_on), snap); start (fLofi, on (lofi_on), [&] { lofiL.reset(); lofiR.reset(); });
        fade (fFlt, on (flt_on), snap); fade (fCho, on (cho_on), snap);
        start (fOrg, on (org_on), [&] { organ.reset(); });
        if (on (sht_on) && ! fSht.active()) shutter.reset();
        fade (fSht, on (sht_on), snap);
        if (fOrg.active() || fOrg.was) { Organ::Set o; for (int b = 0; b < Organ::kBars; ++b) o.bar[(size_t) b] = target[(size_t) (org_b1 + b)].load (std::memory_order_relaxed); o.click = pc (org_click); o.attack = cur[org_att] * 0.001; o.sustain = pc (org_sus); o.drive = pc (org_drive); o.rotary = (int) cur[org_rot]; organ.set (o); }
        { const double q = on (sht_sync) ? shutterRate ((int) cur[sht_div], bpm.load (std::memory_order_relaxed)) : cur[sht_rate]; shs.rate = q; shs.mode = (int) cur[sht_mode]; shs.pattern = (int) cur[sht_pat]; shs.repeats = (int) std::lround (target[sht_rep].load()); shs.steps = clampv ((int) std::lround (target[sht_steps].load()), 1, 8); shs.key = (int) cur[sht_key]; shs.scale = (int) cur[sht_scale]; shs.open = pc (sht_open); shs.edge = cur[sht_edge] * 0.001; shs.depth = pc (sht_depth); for (int i = 0; i < 8; ++i) shs.interval[(size_t) i] = (int) std::lround (target[(size_t) (sht_i1 + i)].load (std::memory_order_relaxed)); }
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
        if (snap || anyChanged (par_gain, par_low, par_mid, par_high)) par.set ({ cur[par_gain] / 10, cur[par_low] / 10, cur[par_mid] / 10, cur[par_high] / 10, 0.5 });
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
        ramp (gBlend, pc (par_blend)); ramp (gWidth, pc (cab_width)); ramp (gAlign, cur[par_align] * 0.001 * fs);
        invG += (snap ? 1 : 0.15) * ((on (par_inv) ? -1.0 : 1.0) - invG); ramp (gInv, invG); { const double m = pc (org_mix); const bool own = cur[org_route] < 0.5; orgOwn += (snap ? 1 : 0.1) * ((own ? 1 : 0) - orgOwn); ramp (gOrg, m); ramp (gOrgAmp, orgOwn); } ramp (gEq, on (eq_on) ? dbToGain (cur[eq_level]) : 1.0);
        namSlot.control(); const bool nam = on (nam_on) && namSlot.current() != nullptr; const int mode = (int) cur[nam_mode]; const double nb = pc (nam_blend);
        const double want[4] { nam && mode == 0 ? nb : 0, nam && mode == 1 ? nb : 0, nam && mode == 2 ? nb : 0, nam ? 1.0 : 0.0 }; // pedal, amp, rig, latency path
        namRun = nam; for (int i = 0; i < 4; ++i) { auto& v = namW[(size_t) i]; v = snap || std::abs (want[i] - v) < 1e-4 ? want[i] : v + 0.06 * (want[i] - v); namRun |= v > 0; ramp (rNam[(size_t) i], v); }
        namRun &= namSlot.current() != nullptr; namMatch = on (nam_match); if (nam) { namPedal = mode == 0; namDry.len = namSlot.current()->latency; } ramp (gNamIn, dbToGain (cur[nam_in])); ramp (gNamOut, dbToGain (cur[nam_out]));
        ms_ = { on (met_on) && ! offline, on (met_accent), metTempo > 0 ? metTempo : cur[met_bpm], pc (met_vol), (int) cur[met_beats] + 1, (int) cur[met_sub] + 1, (int) cur[met_sound] };
        mainCab.control(); parCab.control(); gate.publish(); chug.publish(); snap = false;
    }
    double orgOwn = 1, orgDry[kChunk] {}; Metronome::Set ms_; double metTempo = 0; double lastSemis = 1e9, invG = 1; std::array<double, 4> namW {}; std::array<Ramp, 4> rNam; Ramp gNamIn, gNamOut; bool namRun = false, namMatch = true, namPedal = false; float preB[kChunk] {}, namB[kChunk] {};
public:
    DIMatch match; Tuner tuner; ConvolverSlot mainCab, parCab; CaptureSlot namSlot; Metronome metronome;
    std::atomic<float> inPeak { 0 }, outPeakL { 0 }, outPeakR { 0 }, limiting { 0 };
    std::atomic<bool> inClip { false }; std::atomic<double> bpm { 120 }; // host tempo, for the synced delay
    static double shutterRate (int div, double tempo) { static const double beats[] { 1, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125, 0.0625 }; return clampv (tempo, 20.0, 400.0) / 60 / beats[clampv (div, 0, 6)]; } // steps per second
    static double syncedMs (int div, double tempo)
    { static const double beats[] { 4, 2, 1.5, 1, 2.0 / 3, 0.75, 0.5, 1.0 / 3, 0.25 }; return clampv (beats[clampv (div, 0, 8)] * 60000 / clampv (tempo, 20.0, 400.0), 1.0, 2500.0); }

    Engine() { for (int i = 0; i < kNumParams; ++i) target[(size_t) i].store (kParams[i].def); }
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
        eq.prepare (fs); delay.prepare (fs); reverb.prepare (fs); flutter.prepare (fs); chorus.prepare (fs);
        osA.prepare (quality); osP.prepare (quality); amp.prepare (fs * quality); par.prepare (fs * quality); measureLatency();
        for (auto& b : cabF) b.reset();
        for (auto& b : parF) b.reset();
        for (auto* d : { &ampDry, &dirtDry, &cleanTap }) d->prepare (64);
        namDry.prepare (2048); namAlign.prepare (64); namAlign.len = osLat; namSlot.prepare (fs); namW = {};
        ampDry.len = cleanTap.len = osLat; dirtDry.len = dirtLat;
        for (auto* d : { &parDelay, &mainDelay, &mainDelayR }) d->prepare ((int) (0.005 * fs) + 8);
        metronome.prepare (fs); organ.prepare (fs); shutter.prepare (fs); mainCab.prepare (fs); parCab.prepare (fs); seen.fill (1e30); lastSemis = 1e9; phase = 0; snap = true; limG = 1;
        riff = TestRiff::render (fs); riffPos = 0; riffFade.reset (0); riffWas = false; capA.assign (16384, 0.0f); capB.assign (16384, 0.0f); capState = 0;
        control(); snap = true;
    }
    /** Delay of the chain in samples for the current settings. */
    int latency() const
    {
        int l = osLat + dirtLat;
        if (get (pitch_on) > 0.5f) { const double b = std::round (get (pitch_tune)) + 12 * (get (pitch_oct) - 2); l += PitchShifter::latency (b, fs); }
        if (get (par_on) > 0.5f) l += 1 + (int) std::lround (std::max (0.0, -get (par_align) * 0.001 * fs));
        if (get (nam_on) > 0.5f && namSlot.isLoaded()) l += namSlot.latency();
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
    /** Audio thread, before process(): host tempo (0 = none) and position in quarter notes when it is playing. */
    void setTransport (double tempo, bool playing, double quarter)
    {
        const bool follow = get (met_sync) > 0.5f; metTempo = follow ? tempo : 0; metronome.hosted = follow && playing; bpm = tempo > 0 ? tempo : get (met_bpm);
        if (metronome.hosted) metronome.locate (quarter - latency() * tempo / 60 / fs); // lines the click up with the delay-compensated guitar
        if (playing && tempo > 0 && get (sht_sync) > 0.5f) shutter.locate ((quarter - latency() * tempo / 60 / fs) * shutterRate ((int) get (sht_div), tempo) * 60 / tempo);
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
        for (int i = at; i < end; ++i) // guitar to cabinet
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

            { const double w = fGate.r.next(); if (w > 0) x += w * (gate.process (x, gs) - x); }
            { const double w = fChug.r.next(); if (w > 0) x += w * (chug.process (x, cs) - x); }
            { const double d = dirtDry.process (x), w = fDirt.r.next(); if (w > 0) { const double y = dirt.process (x, ds); x = d + w * (y - d); } else x = d; }
            { const double w = fPitch.r.next(); if (w > 0) x += w * (pitch.process (x, cur[pitch_mix] * 0.01, pitchLat) - x); }

            {
                const double w = fOrg.r.next(), m = gOrg.next(), own = gOrgAmp.next(), into = w * (1 - own); double a = 0, b = 0; shutter.track (x);
                if (w > 0) { organ.process (x, a, b); x = x * (1 - into * std::max (0.0, 2 * m - 1)) + into * std::min (1.0, 2 * m) * (a + b) * 1.1; }
                orgL[i - at] = a * 6.5 * w * own * std::min (1.0, 2 * m); orgR[i - at] = b * 6.5 * w * own * std::min (1.0, 2 * m); orgDry[i - at] = 1 - w * own * std::max (0.0, 2 * m - 1);
            }
            preB[i - at] = (float) x;
        }
        if (namRun) { float t[kChunk]; for (int i = 0; i < len; ++i) t[i] = preB[i] * (float) gNamIn.next(); namSlot.process (t, namB, len, namMatch, namPedal); for (int i = 0; i < len; ++i) namB[i] *= (float) gNamOut.next(); }
        else std::fill (namB, namB + len, 0.0f);
        for (int i = at; i < end; ++i) // amplifiers to cabinet
        {
            const double nx = namB[i - at], wP = rNam[0].next(), wA = rNam[1].next(), wR = rNam[2].next(); double x = preB[i - at];
            x += rNam[3].next() * (namDry.process (x) - x); x += wP * (nx - x); const double nd = namAlign.process (nx); const bool vxHeard = wA + wR < 0.9999;

            const double pre = x; double a = ampDry.process (x) * 0.8; const double tap = cleanTap.process (pre);
            { const double w = fAmp.r.next(); if (w > 0 && vxHeard) { const double y = osA.process (pre * kVolts, [this] (double v) { return amp.process (v); }) * gAmp.next(); a += w * (y - a); } else gAmp.next(); }
            a += wA * (nd - a);
            { const double w = fThk.r.next(); if (w > 0) a += w * (thick.process (tap, a, ts) - a); }

            float cl, cr; mainCab.process ((float) a, cl, cr); const double w = fCab.r.next(), cg = gCab.next();
            double l = a + w * (cabF[1].process (cabF[0].process (cl)) * cg - a), r = a + w * (cabF[3].process (cabF[2].process (cr)) * cg - a);
            l += wR * (nd * 1.15 - l); r += wR * (nd * 1.15 - r); // a full rig brings its own cabinet
            const double mid = 0.5 * (l + r), side = 0.5 * (l - r) * gWidth.next(); l = mid + side; r = mid - side;

            const double al = gAlign.next(), bl = gBlend.next(), iv = gInv.next(), pw = fPar.r.next();
            if (pw > 0)
            {
                const double y = osP.process (pre * kVolts, [this] (double v) { return par.process (v); });
                float ql, qr; parCab.process ((float) y, ql, qr);
                const double p = parF[1].process (parF[0].process (0.5 * (ql + qr)));
                capture (mid, p);
                parDelay.push (p * iv); mainDelay.push (l); mainDelayR.push (r);
                const double pd = parDelay.read (1 + std::max (0.0, al)), back = 1 + std::max (0.0, -al), ps = std::sqrt (bl), ms = std::sqrt (1 - bl);
                const double lWet = mainDelay.read (back) * ms + pd * ps, rWet = mainDelayR.read (back) * ms + pd * ps;
                l += pw * (lWet - l); r += pw * (rWet - r);
            }
            l = l * orgDry[i - at] + orgL[i - at]; r = r * orgDry[i - at] + orgR[i - at];
            outL[i] = (float) l; outR[i] = (float) r;
        }
        eq.process (outL + at, outR + at, len);
        for (int i = at; i < end; ++i)
        {
            const double eg = gEq.next(); double l = outL[i] * eg, r = outR[i] * eg;
            { const double lw = fLofi.r.next(); if (lw > 0) { const double d = cur[lofi_dist] * 0.01, b = cur[lofi_blend] * 0.01 * lw; l = lofiL.process (l, d, b); r = lofiR.process (r, d, b); } }

            { const double w = fFlt.r.next(); if (w > 0) { double a = l, b = r; flutter.process (a, b, fs_); l += w * (a - l); r += w * (b - r); } else flutter.feed (l, r); }
            { const double w = fCho.r.next(); if (w > 0) { double a = l, b = r; chorus.process (a, b, chs); l += w * (a - l); r += w * (b - r); } else chorus.feed (l, r); }
            { const double w = fSht.r.next(); if (w > 0) { double a = l, b = r; shutter.process (a, b, shs); l += w * (a - l); r += w * (b - r); } else shutter.feed (l, r); }
            if (! (std::isfinite (l) && std::isfinite (r))) l = r = 0; // nothing broken may enter the delay and reverb loops
            outL[i] = (float) l; outR[i] = (float) r;
        }
        delay.process (outL + at, outR + at, len, dp); reverb.process (outL + at, outR + at, len, rp);
        for (int i = at; i < end; ++i)
        {
            double l = outL[i], r = outR[i];
            const double g = gOut.next() * (1 - fMute.r.next()); l *= g; r *= g;
            if (cur[out_limit] > 0.5)
            {
                const double pk = std::max (std::abs (l), std::abs (r)), need = pk > 0.89 ? 0.89 / pk : 1;
                limG = std::min (need, limG + (1 - limG) * (8.0 / fs)); l *= limG; r *= limG;
            }
            else limG = 1;
            if (! (std::isfinite (l) && std::isfinite (r))) { l = r = 0; }
            { const double c = metronome.process (ms_); if (c != 0) { l += c; r += c; if (cur[out_limit] > 0.5) { l = AutoInput::guard (l); r = AutoInput::guard (r); } } }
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
