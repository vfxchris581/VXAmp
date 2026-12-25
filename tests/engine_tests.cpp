// Engine tests. Every module is measured; every parameter must change the audio.
#include "Engine.h"
#include "NamFile.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <new>
#include <string>
#if defined(__SSE__) || defined(_M_X64)
#include <xmmintrin.h>
#endif
static std::atomic<bool> gWatch { false }; static std::atomic<int> gAllocs { 0 };
void* operator new (std::size_t n) { if (gWatch) ++gAllocs; if (void* p = std::malloc (n ? n : 1)) return p; throw std::bad_alloc(); }
void operator delete (void* p) noexcept { if (gWatch && p) ++gAllocs; std::free (p); }
void operator delete (void* p, std::size_t) noexcept { if (gWatch && p) ++gAllocs; std::free (p); }

using namespace vx;
static int failed = 0, passed = 0;
static void check (bool ok, const std::string& what, double value = 0, const char* unit = "")
{ (ok ? passed : failed)++; std::printf ("%s  %s  [%.4g %s]\n", ok ? "ok  " : "FAIL", what.c_str(), value, unit); }
constexpr double fs = 48000; using Buf = std::vector<float>;
static double rms (const Buf& b, size_t a = 0, size_t e = 0) { if (! e) e = b.size(); double s = 0; for (size_t i = a; i < e; ++i) s += (double) b[i] * b[i]; return std::sqrt (s / (double) (e - a)); }
static std::vector<double> spectrum (const std::function<double (double)>& f, double amp, int bin, int N)
{ std::vector<std::complex<double>> s ((size_t) N); for (int i = 0; i < 2 * N; ++i) { const double y = f (amp * std::sin (2 * kPi * bin * i / N)); if (i >= N) s[(size_t) (i - N)] = y * (0.5 - 0.5 * std::cos (2 * kPi * i / N)); } FFT<double> F (N); F.run (s.data(), false); std::vector<double> m; for (int i = 0; i < N / 2; ++i) m.push_back (std::abs (s[(size_t) i])); return m; }

static std::unique_ptr<Capture> capture (const char*, double rate);
static std::unique_ptr<Engine> make (const std::function<void (Engine&)>& setup = {}, bool cabs = true)
{
    auto e = std::make_unique<Engine>(); if (setup) setup (*e); e->prepare (fs);
    if (cabs) { static const Impulse a = conditionImpulse (makeFactoryCab (factoryCabs()[8]), fs), b = conditionImpulse (makeFactoryCab (factoryCabs()[4]), fs);
        e->giveCab (a); e->parCab.give (std::make_unique<Convolver> (b)); }
    { const Param n[] { nam_on, nam2_on, nam3_on, pnam_on }; for (size_t u = 0; u < 4; ++u) if (e->get (n[u]) > 0.5f) if (auto c = capture ("lstm.nam", fs)) e->namSlots[u].give (std::move (c)); }
    return e;
}
static Buf run (Engine& e, const Buf& x, int block = 64, Buf* right = nullptr)
{ Buf l (x.size()), r (x.size()); for (size_t i = 0; i < x.size(); i += (size_t) block) e.process (&x[i], nullptr, &l[i], &r[i], (int) std::min<size_t> ((size_t) block, x.size() - i)); if (right) *right = r; return l; }

static void foundation()
{
    for (int f : { 4, 8, 16 })
    {
        Oversampler o; o.prepare (f); std::vector<std::complex<double>> h (8192); for (int i = 0; i < 8192; ++i) h[(size_t) i] = o.process (i == 0, [] (double x) { return x; });
        FFT<double> F (8192); F.run (h.data(), false); double worst = 0; for (int i = 1; i < 19000 * 8192 / fs; ++i) worst = std::max (worst, std::abs (gainToDb (std::abs (h[(size_t) i]))));
        check (worst < 0.05, "oversampler " + std::to_string (f) + "x flat to 19 kHz", worst, "dB");
    }
    struct R { double t, m, l, f, db; }; const ToneStack::Parts p { 250e3, 1e6, 25e3, 47e3, 470e-12, 22e-9, 22e-9 }; double w = 0;
    for (auto r : std::initializer_list<R> { { 0.1, 0.5, 0.05, 60, -7.0867 }, { 0.5, 0.1, 0.3, 250, -7.2303 }, { 0.5, 0.9, 0.3, 700, -7.4897 }, { 0.9, 0.5, 0.9, 2500, -1.8896 }, { 0.1, 0.1, 0.9, 8000, -16.3760 }, { 0.9, 0.9, 0.05, 120, -5.2503 },  })
    { double B[4], A[4]; ToneStack::analogue (p, r.t, r.m, r.l, B, A); const std::complex<double> s (0, 2 * kPi * r.f); w = std::max (w, std::abs (gainToDb (std::abs ((B[0] + s * (B[1] + s * (B[2] + s * B[3]))) / (A[0] + s * (A[1] + s * (A[2] + s * A[3]))))) - r.db)); }
    check (w < 0.01, "tone stack equals an independent nodal circuit solution", w, "dB");
}
static void amplifier()
{
    static const char* names[] { "VX Modern", "Overlord", "Guillotine", "Monarch", "Tar Pit", "Warhead", "Black Ice", "Colossus", "Classic" };
    for (int v = 0; v < AmpBank::kModels; ++v)
    {
        const std::string n = names[v]; const auto voice = AmpBank::voice (v);
        const int N = 16384, k = 425; std::vector<double> s;
        for (int f : { 16, 8 })
        {
            Amp a (voice); Oversampler o; o.prepare (f); a.prepare (fs * f); a.set ({ 0.6, 0.5, 0.5, 0.5, 0.5 }, true);
            s = spectrum ([&] (double x) { return o.process (x, [&] (double y) { return a.process (y); }); }, 0.3, k, N);
            double h = 0, al = 0; for (int i = 8; i < N / 2; ++i) { const int m = std::min (i % k, k - i % k); (m <= 4 ? h : al) = std::max (m <= 4 ? h : al, s[(size_t) i]); }
            check (gainToDb (al / h) < (f == 8 ? -56 : -70), n + ": aliasing at " + std::to_string (f) + "x (1.2 kHz, high gain)", gainToDb (al / h), "dB");
        }
        check (s[(size_t) (2 * k)] > s[(size_t) k] * 0.003 && s[(size_t) (3 * k)] > s[(size_t) k] * 0.02, n + ": even and odd harmonics", gainToDb (s[(size_t) (3 * k)] / s[(size_t) k]), "dB 3rd");
        const auto level = [&] (double in, double drive) { Amp b (voice); b.prepare (fs * 8); b.set ({ drive, 0.5, 0.5, 0.5, 0.5 }, true); double q = 0; for (int i = 0; i < (int) fs * 4; ++i) { const double y = b.process (in * std::sin (2 * kPi * 400 * i / (fs * 8))); if (i > fs * 2) q = std::max (q, std::abs (y)); } return q; };
        check (level (0.002, 0.9) > level (0.002, 0.2) * 2.5, n + ": Drive adds gain", gainToDb (level (0.002, 0.9) / level (0.002, 0.2)), "dB");
        check (level (1.0, 0.7) < level (0.05, 0.7) * 6, n + ": compresses when pushed (26 dB more in)", gainToDb (level (1.0, 0.7) / level (0.05, 0.7)), "dB out");
        // bias shift: gain right after a loud burst is lower than at rest
        Amp c (voice); c.prepare (fs * 8); c.set ({ 0.6, 0.5, 0.5, 0.5, 0.5 }, true); const auto probe = [&] { double u = 0, w = 0; for (int i = 0; i < 3840; ++i) { const double p = 2 * kPi * 1000 * i / (fs * 8), h = 1 - std::cos (2 * kPi * i / 3840), y = c.process (0.00005 * std::sin (p)) * h; u += y * std::sin (p); w += y * std::cos (p); } return std::hypot (u, w); };
        for (int i = 0; i < 200000; ++i) c.process (0); const double rest = probe(); for (int i = 0; i < 38400; ++i) c.process (1.5 * std::sin (2 * kPi * 110 * i / (fs * 8))); for (int i = 0; i < 1500; ++i) c.process (0); const double after = probe();
        check (std::abs (gainToDb (after / rest)) > 0.3, n + ": operating point moves with playing dynamics", gainToDb (after / rest), "dB");
    }
}
static void ampModels()
{
    const auto riff = TestRiff::render (fs); std::vector<Buf> all; std::vector<double> loud; static const double hz[] { 40, 90, 180, 350, 700, 1400, 2800, 5000, 10000 }; std::vector<std::array<double, 8>> tone;
    for (int m = 0; m < AmpBank::kModels - 1; ++m)
    {
        auto e = make ([&] (Engine& q) { q.set (amp_model, (float) m); q.set (out_limit, 0); }); run (*e, riff); all.push_back (run (*e, riff)); const int N = 65536; std::vector<std::complex<double>> s ((size_t) N); for (int i = 0; i < N; ++i) s[(size_t) i] = all.back()[(size_t) i]; FFT<double> F (N); F.run (s.data(), false);
        std::array<double, 8> b {}; double t = 0, k = 0; for (int i = 1; i < N / 2; ++i) { const double f = i * fs / N, p = std::norm (s[(size_t) i]); t += p; k += p * std::pow (f / 60, 4) / (1 + std::pow (f / 60, 4)) * (1 + 1.51 * std::pow (f / 1500, 4) / (1 + std::pow (f / 1500, 4))); for (int j = 0; j < 8; ++j) if (f >= hz[j] && f < hz[j + 1]) b[(size_t) j] += p; } for (auto& x : b) x = 10 * std::log10 (x / t + 1e-12); tone.push_back (b); loud.push_back (10 * std::log10 (k));
    }
    check (*std::max_element (loud.begin(), loud.end()) - *std::min_element (loud.begin(), loud.end()) < 2, "Amp models are equally loud", *std::max_element (loud.begin(), loud.end()) - *std::min_element (loud.begin(), loud.end()), "dB apart");
    double close = 99; for (size_t i = 0; i < tone.size(); ++i) for (size_t k = 0; k < i; ++k) { double d = 0; for (size_t j = 0; j < 8; ++j) d += std::pow (tone[i][j] - tone[k][j], 2) / 8; close = std::min (close, std::sqrt (d)); } check (close > 2, "Amp models have different tone balances", close, "dB between the closest two");
    double weak = 99; std::string which; for (int m = 0; m < AmpBank::kModels; ++m) for (int c = 1; c < 5; ++c) { const auto lv = [&] (double v) { Amp a (AmpBank::voice (m)); a.prepare (fs * 4); double q[] { 0.5, 0.5, 0.5, 0.5, 0.5 }; q[c] = v; a.set ({ q[0], q[1], q[2], q[3], q[4] }, true); static const double f[] { 400, 90, 600, 4000, 4000 }; double e = 0; for (int i = 0; i < 48000; ++i) { const double y = a.process (0.05 * std::sin (2 * kPi * f[c] * i / (fs * 4))); if (i > 24000) e += y * y; } return 10 * std::log10 (e); }; const double d = lv (1) - lv (0); if (d < weak) { weak = d; which = std::to_string (m) + "/" + std::to_string (c); } }
    check (weak > 2, "Low, Mid, High and Presence work on every model (weakest: " + which + ")", weak, "dB range");
}
static ChainOrder moved (std::initializer_list<std::pair<int, int>> after) // each pair: put the first module right behind the second
{ auto d = defaultOrder(); std::vector<unsigned char> o (d.begin(), d.end()); for (auto [m, a] : after) { o.erase (std::find (o.begin(), o.end(), m)); o.insert (a < 0 ? o.begin() : std::find (o.begin(), o.end(), a) + 1, (unsigned char) m); } for (int i = 0; i < kNumModules; ++i) d[(size_t) i] = o[(size_t) i]; return d; }
static ChainOrder shuffled (unsigned& r) { auto o = defaultOrder(); for (int i = kNumModules - 1; i > 0; --i) { r = r * 1664525u + 1013904223u; std::swap (o[(size_t) i], o[(size_t) ((r >> 8) % (unsigned) (i + 1))]); } return o; }
static double misfit (const Buf&, const Buf&); static void everythingOn (Engine&);
static void chain()
{
    const auto riff = TestRiff::render (fs); unsigned r = 7; { bool ok = packOrder (defaultOrder()) == 0; for (int i = 0; i < 20000; ++i) { const auto o = shuffled (r); ok &= isValidOrder (o) && unpackOrder (packOrder (o)) == o; } check (ok, "Chain: every order survives the trip to the audio thread", 20000, "orders"); }
    const auto go = [&] (const ChainOrder& o, const std::function<void (Engine&)>& f, Buf* right = nullptr) { auto e = make ([&] (Engine& q) { f (q); q.setOrder (o); }); run (*e, riff); return run (*e, riff, 64, right); };
    { Engine e; auto bad = defaultOrder(); bad[0] = bad[1]; e.setOrder (bad); check (e.getOrder() == defaultOrder(), "Chain: refuses an incomplete order"); }
    { int off = 0; for (int t = 0; t < 40; ++t) { const auto o = shuffled (r); auto e = make ([&] (Engine& q) { for (Param p : { gate_on, chug_on, amp_on, cab_on, ai_on, ai_protect, out_limit }) q.set (p, 0); for (Param p : { pitch_on, flt_on }) q.set (p, 1); q.set (pitch_mix, 0); q.set (flt_blend, 0); if (t & 1) { q.set (par_on, 1); q.set (par_blend, 0); } q.setOrder (o); }); Buf x (6000); x[1000] = 0.5f; const auto y = run (*e, x); int at = 0; for (int i = 0; i < 6000; ++i) if (std::abs (y[(size_t) i]) > std::abs (y[(size_t) at])) at = i; off = std::max (off, std::abs (at - 1000 - e->latency())); } check (off <= (int) (0.0056 * fs) && true, "Chain: reported latency holds in 40 random orders", off, "samples off"); }
    { const auto rig = [] (Engine& q) { for (Param p : { par_on, thk_on }) q.set (p, 1); q.set (par_align, 0.3f); }; const auto a = go (defaultOrder(), rig), b = go (moved ({ { mDirt, mAmp } }), rig), c = go (moved ({ { mPar, mReverb }, { mDirt, mCab } }), rig); check (misfit (a, b) < -90 && misfit (a, c) < -90, "Chain: both amps and Thicken stay in phase when something moves between them", std::max (misfit (a, b), misfit (a, c)), "dB"); }
    { const Param sw[] { dly_on, rvb_on, cho_on, flt_on, sht_on, eq_on, lofi_on, org_on }; const int mod[] { mDelay, mReverb, mChorus, mFlutter, mStutter, mEq, mLofi, mOrgan }; double w = -200; std::string which; for (int i = 0; i < 8; ++i) { const auto f = [&] (Engine& q) { q.set (sw[i], 1); q.set (eq_b05, 9); q.set (dly_mix, 60); q.set (rvb_mix, 60); q.set (sht_i2, 7); }; const auto a = go (defaultOrder(), f), b = go (moved ({ { mod[i], -1 } }), f), c = go (moved ({ { mod[i], mAmp } }), f); const double least = std::min (misfit (a, b), misfit (b, c)); /* between amp and cabinet, delays and filters trade places with a linear cabinet, so only front against back counts */ if (least < -30 && least > w) w = least; if (least < -30 && mod[i] != mFlutter /* bending time commutes with a static curve, so it comes out nearly alike */) which += std::string (" ") + kModuleNames[mod[i]]; } check (which.empty(), "Chain: moving an effect in front of or behind the amp changes the sound" + which); }
    { const auto f = [] (Engine& q) { q.set (cho_on, 1); q.set (cho_blend, 100); }; Buf q; const auto a = go (moved ({ { mChorus, mAmp } }), f, &q); check (misfit (a, q) > -15, "Chain: stereo effects stay stereo through the cabinet", misfit (a, q), "dB"); }
    { const auto f = [] (Engine& q) { q.set (nam_on, 1); q.set (nam_mode, 2); q.set (eq_on, 1); q.set (eq_b10, 12); }; const auto a = go (moved ({ { mEq, mAmp } }), f), b = go (moved ({ { mEq, mAmp } }), [&] (Engine& q) { f (q); q.set (eq_b10, 0); }); check (misfit (b, a) > -20, "Chain: effects between amp and cabinet also act on a full rig capture", misfit (b, a), "dB"); }
    { // rearranging while playing: silent hand-over, no memory, no clicks
        double worst = 0; for (int t = 0; t < 12; ++t) { Buf tone; for (int i = 0; i < 48000; ++i) tone.push_back ((float) (0.2 * std::sin (2 * kPi * 110 * i / fs))); auto e = make ([] (Engine& q) { q.set (cab_hc, 2500); }); const auto pre = run (*e, tone); e->setOrder (shuffled (r)); const auto post = run (*e, tone); const auto rough = [] (const Buf& b, size_t s, size_t n) { double m = 0; for (size_t i = s + 3; i < n; ++i) m = std::max (m, (double) std::abs (b[i] - 3 * b[i - 1] + 3 * b[i - 2] - b[i - 3])); return m; }; worst = std::max (worst, rough (post, 0, 4800) / std::max ({ rough (pre, 40000, 48000), rough (post, 30000, 48000), 1e-3 })); } check (worst < 2, "Chain: rearranging while playing is click-free", worst, "x normal");
        auto e = make (everythingOn); run (*e, Buf (riff.begin(), riff.begin() + 4800)); Buf l (512), q (512); gAllocs = 0; double pk = 0; bool fin = true; for (size_t i = 0; i + 512 < riff.size(); i += 512) { if (i % 4096 == 0) { const auto o = shuffled (r); e->setOrder (o); } gWatch = true; e->process (&riff[i], nullptr, l.data(), q.data(), 512); gWatch = false; for (auto v : l) { fin &= std::isfinite (v); pk = std::max (pk, (double) std::abs (v)); } } check (gAllocs == 0 && fin && pk <= 1, "Chain: constant rearranging with everything on stays clean and allocates nothing", pk, "peak"); }
    { double worst = 0; for (int t = 0; t < 4; ++t) { const auto o = shuffled (r); const auto f = [&] (Engine& q) { everythingOn (q); q.setOrder (o); }; auto a = make (f), b = make (f); const auto x = run (*a, riff, 480), y = run (*b, riff, 77); for (size_t i = 0; i < x.size(); ++i) worst = std::max (worst, (double) std::abs (x[i] - y[i])); } check (worst < 1e-5, "Chain: any order sounds the same at every buffer size", worst); }
}
static void inputModules()
{
    { // DI match brings a dull DI onto the reference
        DIMatch m; m.prepare (fs); m.startAnalysis(); Biquad dull; dull.shelf (1500, -9, true, fs); unsigned r = 5; std::vector<double> x; OnePole tilt; tilt.set (250, fs);
        for (int i = 0; i < fs * 7; ++i) { r = r * 1664525u + 1013904223u; const double v = dull.process (tilt.lp (r / 4294967296.0 - 0.5)) * 0.5; x.push_back (v); m.analyse (v); }
        check (m.progress() >= 1, "DI Match: analysis completes from the audio", m.progress());
        const auto before = m.measured(); m.setControls (0, 1, 0); for (int i = 0; i < 2000; ++i) m.updateFilters();
        DIMatch q; q.prepare (fs); q.startAnalysis(); for (auto v : x) q.analyse (m.process (v)); const auto after = q.measured();
        double a = 0, b = 0, c1[16], c2[16]; DIMatch::curve (before.data(), 0, 0, c1); DIMatch::curve (after.data(), 0, 0, c2); for (int i = 2; i < 14; ++i) { a += std::abs (c1[i]); b += std::abs (c2[i]); }
        check (b < a * 0.40, "DI Match: distance to the reference shrinks", b / a * 100, "% left");
    }
    for (double g : { 0.03, 0.9 })
    {
        AutoInput a; a.prepare (fs); auto x = TestRiff::render (fs); double pk = 0; for (int k = 0; k < 5; ++k) for (auto v : x) { const double y = a.process (v / 0.35 * g, true, -10, 0); if (k == 4) pk = std::max (pk, std::abs (y)); }
        check (std::abs (gainToDb (pk) + 10) < 2.0, "Auto Input: reaches the -10 dB target", gainToDb (pk), "dB");
    }
    { double m = 0; for (double v = -8; v < 8; v += 0.01) m = std::max (m, std::abs (AutoInput::guard (v))); check (m <= 1.0 && AutoInput::guard (0.5) == 0.5, "Clip Guard: never over 0 dBFS, clean below -4 dB", m); }
    {
        Gate g; g.prepare (fs); const auto s = Gate::make (-50, 0.3, 30, 15, 6, 90, fs); const auto tone = [&] (double db, int n, double& last) { double p = 0; for (int i = 0; i < n; ++i) { last = g.process (dbToGain (db) * std::sin (2 * kPi * 200 * i / fs), s); if (i > n - 400) p = std::max (p, std::abs (last)); } return p; };
        double l; tone (-60, 9600, l); check (gainToDb (tone (-60, 4800, l)) < -140, "Gate: silent below threshold", g.gain);
        check (gainToDb (tone (-30, 480, l)) > -30.2, "Gate: fully open 10 ms after the pick", gainToDb (tone (-30, 480, l)), "dB");
        check (gainToDb (tone (-53, 9600, l)) > -53.5, "Gate: hysteresis keeps it open 3 dB under threshold", 0);
        int n = 0; tone (-20, 4800, l); do { g.process (0, s); g.publish(); ++n; } while (g.gain > 0.01 && n < 48000);
        check (n / fs * 1000 < 60, "Gate: closed soon after a hard stop", n / fs * 1000, "ms");
        { Gate q; q.prepare (fs); double low = 1; for (int i = 0; i < 48000; ++i) { q.process (dbToGain (-38) * std::sin (2 * kPi * 36.7 * i / fs), s); q.publish(); if (i > 4800) low = std::min (low, (double) q.gain); } check (low > 0.99, "Gate: no chatter on a sustained low D (36.7 Hz)", low); }
        const auto h = Gate::make (-50, 0.3, 30, 200, 6, 90, fs); for (int i = 0; i < 4800; ++i) g.process (0.1 * std::sin (0.03 * i), h); double keep = 1; for (int i = 0; i < 1200; ++i) { g.process (0.0016, h); } g.publish(); keep = g.gain; check (keep > 0.5, "Gate: Hold delays closing", keep);
    }
    {
        const auto palm = [] (double mute) { Chug c; c.prepare (fs); double m = 0; int n = 0; for (auto x : TestRiff::note (55, 0.4, mute, 1, fs, 5)) { c.process (x * 0.9, { 0.5, 0.5, 0.5, 1, 0.5 }); c.publish(); if (++n < 9600) m = std::max (m, (double) c.palm); } return m; };
        check (palm (0.9) > 0.5 && palm (0.05) < 0.15, "Chug: tells palm mutes from open strings", palm (0.9) - palm (0.05));
        const auto attackRatio = [] (double att) { Chug c; c.prepare (fs); const auto x = TestRiff::note (55, 0.3, 0.3, 1, fs, 5); Buf y; for (auto v : x) y.push_back ((float) c.process (v, { 1, att, 0, 1, 0.6 })); return rms (y, 0, 480) / rms (y, 4800, 9600); };
        check (attackRatio (1) > attackRatio (0) * 1.25, "Chug: Attack lifts the pick over the sustain", gainToDb (attackRatio (1) / attackRatio (0)), "dB");
    }
}
static void toneModules()
{
    for (double st : { -24., -12., -7., -1., 1., 5., 12., 24. })
    {
        PitchShifter p; p.prepare (fs); const double r = std::pow (2, st / 12), f[] = { 82.41, 123.47, 164.81 }; p.setRatio (r); const int N = 65536; std::vector<std::complex<double>> s ((size_t) N);
        for (int i = 0; i < N * 2; ++i) { double x = 0; for (double q : f) x += 0.1 * std::sin (2 * kPi * q * i / fs); const double y = p.process (x, 1, 0); if (i >= N) s[(size_t) (i - N)] = y * (0.5 - 0.5 * std::cos (2 * kPi * i / N)); }
        FFT<double> F (N); F.run (s.data(), false); double e = 0, t = 0; for (int i = 1; i < N / 2; ++i) { const double hz = i * fs / N, m = std::norm (s[(size_t) i]); t += m; for (double q : f) if (std::abs (hz - q * r) < 4) { e += m; break; } }
        check (e / t > 0.99, "Pitch: three-note chord shifted " + std::to_string ((int) st) + " st", 100 * e / t, "% in tune");
    }
    {
        Thicken t; t.prepare (fs); const int N = 65536; std::vector<std::complex<double>> s ((size_t) N); for (int i = 0; i < 2 * N; ++i) { const double x = 0.2 * std::sin (2 * kPi * 82.4 * i / fs) + 0.1 * std::sin (2 * kPi * 164.8 * i / fs), y = t.process (x, x, { 1, 0, 0, 1 }) - x; if (i >= N) s[(size_t) (i - N)] = y; }
        FFT<double> F (N); F.run (s.data(), false); int b = 1; for (int i = 1; i < N / 2; ++i) if (std::abs (s[(size_t) i]) > std::abs (s[(size_t) b])) b = i; check (std::abs (b * fs / N - 41.2) < 1, "Thicken: generates the octave below 82.4 Hz", b * fs / N, "Hz");
    }
    for (int mode : { 0, 1 })
    { LoFi l; l.prepare (fs); l.set (mode, 1000); const auto g = [&] (double hz) { l.reset(); double q = 0; for (int i = 0; i < 9600; ++i) { const double y = l.process (0.05 * std::sin (2 * kPi * hz * i / fs), 0, 1); if (i > 4800) q = std::max (q, std::abs (y)); } return gainToDb (q / 0.05); };
      check (g (1000) - g (80) > 40 && g (1000) - g (9000) > 40, mode ? "Lo-Fi: telephone band" : "Lo-Fi: radio band", g (1000) - g (9000), "dB rejection"); }
    double w = 0; for (double f : { 23.12, 27.5, 30.87, 41.2, 51.91, 61.74, 82.41, 110.0, 196.0, 329.63, 659.26 }) for (double c : { -11.0, 0.0, 7.0 })
    { Tuner t; t.prepare (fs); const double g = f * std::pow (2, c / 1200); Tuner::Result r; int i = 0; for (auto v : TestRiff::note (g, 1.0, 0.05, 1, fs, 3)) { t.push (v); if (++i % 1600 == 0 && i > 20000) r = t.analyse (440); } w = std::max (w, r.valid ? std::abs (100 * (r.note + r.cents / 100 - 69 - 12 * std::log2 (g / 440))) : 999); }
    check (w < 1, "Tuner: worst error from F#0 (23 Hz) to E5", w, "cents");
}
static void cabinet()
{
    Impulse ir = conditionImpulse (makeFactoryCab (factoryCabs()[8]), fs); Convolver c (ir); double e = 0; Buf x (7000); unsigned r = 1; for (auto& v : x) { r = r * 1664525u + 1013904223u; v = (float) (r / 4294967296.0 - 0.5); }
    for (int i = 0; i < 7000; ++i) { float a, b; c.process (x[(size_t) i], a, b); if (i % 7) continue; double y = 0, z = 0; for (int k = 0; k <= i && k < (int) ir.l.size(); ++k) { y += x[(size_t) (i - k)] * ir.l[(size_t) k]; z += x[(size_t) (i - k)] * ir.r[(size_t) k]; } e = std::max ({ e, std::abs (a - y), std::abs (b - z) }); }
    check (e < 2e-5, "Convolution: equals direct calculation, zero latency, stereo", e);
    Buf s; for (int i = 0; i < 4410; ++i) s.push_back ((float) std::sin (2 * kPi * 1000 * i / 44100.0)); const auto q = resample (s, 44100, 96000); double err = 0; const double g = 44100.0 / 96000; for (int i = 1000; i < 8000; ++i) err = std::max (err, std::abs (q[(size_t) i] / g - std::sin (2 * kPi * 1000 * i / 96000.0)));
    check (err < 1e-4, "IR sample-rate conversion 44.1 -> 96 kHz", gainToDb (err), "dB error");
    bool ok = true; for (auto& f : factoryCabs()) { const auto h = conditionImpulse (makeFactoryCab (f), 44100); for (auto v : h.l) ok &= std::isfinite (v) && std::abs (v) < 4; ok &= f.stereo == h.stereo(); } check (ok, "All factory cabinets are valid", (double) factoryCabs().size(), "cabs");
}
static double toneLevel (const Buf& b, double hz, size_t a, size_t e) { std::complex<double> s = 0; for (size_t i = a; i < e; ++i) s += (double) b[i] * (0.5 - 0.5 * std::cos (2 * kPi * (double) (i - a) / (double) (e - a))) * std::polar (1.0, -2 * kPi * hz * (double) i / fs); return 4 * std::abs (s) / (double) (e - a); }
static void effects()
{
    { vfxa::GraphicEq q; q.prepare (fs); double worst = 0; for (int b = 0; b < 16; ++b) for (double db : { 12.0, -12.0 }) { std::array<double, 16> g {}; g[(size_t) b] = db; q.setGains (g, true); const double hz = vfxa::GraphicEq::kFreqs[(size_t) b]; Buf l (24000), r; for (int i = 0; i < 24000; ++i) l[(size_t) i] = (float) (0.1 * std::sin (2 * kPi * hz * i / fs)); r = l; for (int i = 0; i < 24000; i += 16) q.process (&l[(size_t) i], &r[(size_t) i], 16); worst = std::max (worst, std::abs (gainToDb (toneLevel (l, hz, 12000, 24000) / 0.1) - db)); }
      check (worst < 0.1, "EQ: all 16 bands hit their gain", worst, "dB off"); std::array<double, 16> z {}; q.setGains (z, true); Buf l (4800, 0.1f), r (4800, 0.1f); q.process (l.data(), r.data(), 4800); Buf a (512), b; for (int i = 0; i < 512; ++i) a[(size_t) i] = (float) std::sin (i * 0.3); b = a; r = a; q.process (b.data(), r.data(), 512); check (a == b, "EQ: bit-exact when flat"); }
    { Flutter f; f.prepare (fs); const auto swing = [&] (double depth, double rate) { f.reset(); double last = 0, lo = 1e9, hi = 0; int at = -1; double prev = 0; for (int i = 0; i < 96000; ++i) { double a = std::sin (2 * kPi * 1000 * i / fs), b = a; f.process (a, b, { depth, rate, 0, 0, 0, 1 }); if (prev < 0 && a >= 0) { const double t = i - a / (a - prev); if (at++ > 100) { const double hz = fs / (t - last); lo = std::min (lo, hz); hi = std::max (hi, hz); } last = t; } prev = a; } return 1200 * std::log2 (hi / lo) / 2; };
      const double c = swing (1, 6.3); check (std::abs (c - 100) < 8, "Flutter: full depth swings one semitone each way", c, "cents"); check (swing (0, 6.3) < 0.5, "Flutter: no warble at zero depth"); }
    { Chorus c; c.prepare (fs); Buf l, r; for (int i = 0; i < 96000; ++i) { double a = 0.1 * std::sin (2 * kPi * 50 * i / fs) + 0.1 * std::sin (2 * kPi * 1000 * i / fs), b = a; c.process (a, b, { 0.8, 0.8, 1, 1 }); l.push_back ((float) a); r.push_back ((float) b); } Buf d; for (size_t i = 0; i < l.size(); ++i) d.push_back (l[i] - r[i]); check (rms (d, 48000) > 0.3 * rms (l, 48000), "Chorus: wide", rms (d, 48000) / rms (l, 48000)); const double low = toneLevel (d, 50, 48000, 96000); check (low < 0.02, "Chorus: low end stays centred", gainToDb (low / 0.1), "dB"); }
    for (int m = 0; m < 6; ++m)
    { vfxa::StudioDelay d; d.prepare (fs); vfxa::StudioDelay::Params p; p.on = true; p.mode = m; p.timeMs = 250; p.mix = 1; p.feedback = 0.5; p.modDepth = 0; Buf l (96000), r; for (int i = 0; i < 200; ++i) l[(size_t) i] = (float) (0.5 * std::sin (2 * kPi * 800 * i / fs)); r = l; for (size_t i = 0; i < l.size(); i += 16) d.process (&l[i], &r[i], 16, p); 
      if (m == 4) { check (rms (l, 6000, 40000) > 1e-4, "Delay: Reverse repeats"); continue; } int at = 1000; for (int i = 1000; i < 20000; ++i) if (std::abs (l[(size_t) i]) > std::abs (l[(size_t) at])) at = i; check (std::abs (at / 48.0 - 252) < 5, std::string ("Delay: ") + vfxa::StudioDelay::modeName (m) + " repeat arrives on time", at / 48.0, "ms"); }
    check (std::abs (Engine::syncedMs (5, 120) - 375) < 1e-9 && std::abs (Engine::syncedMs (3, 100) - 600) < 1e-9, "Delay: tempo sync"); 
    for (int prog = 0; prog < 6; ++prog)
    { vfxa::StudioReverb v; v.prepare (fs); vfxa::StudioReverb::Params p; p.on = true; p.program = prog; p.decayS = 2; p.mix = 1; p.lowRT = p.highRT = 1; p.preDelayMs = 0; p.lowCutHz = 20; p.highCutHz = 20000; Buf l (144000), r; unsigned s = 3; for (int i = 0; i < 2400; ++i) { s = s * 1664525u + 1013904223u; l[(size_t) i] = (float) (0.3 * (s / 4294967296.0 - 0.5)); } r = l; for (size_t i = 0; i < l.size(); i += 16) v.process (&l[i], &r[i], 16, p); const double t = 60 * (1.5) / (gainToDb (rms (l, 14400, 24000)) - gainToDb (rms (l, 86400, 96000))); check (std::abs (t - 2) < 0.35, std::string ("Reverb: ") + vfxa::StudioReverb::programName (prog) + " decays in the time shown (2 s)", t, "s"); }
}
static std::unique_ptr<Capture> capture (const char* n, double rate = fs) { NamFile f; const auto e = f.load (std::filesystem::path (VX_NAM_EXAMPLES) / n); if (! e.empty()) std::printf ("%s\n", e.c_str()); return f.make (rate); }
static double misfit (const Buf& a, const Buf& b) { Buf d (a.size()); for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i]; return gainToDb (rms (d) / std::max (rms (a), 1e-9)); }
static void namLoader()
{
    for (auto* n : { "A2.nam", "wavenet_a1_standard.nam", "slimmable_container.nam", "slimmable_wavenet.nam", "wavenet_a2_feature_test.nam", "wavenet_condition_dsp.nam", "wavenet.nam", "lstm.nam" }) { NamFile f; const auto e = f.load (std::filesystem::path (VX_NAM_EXAMPLES) / n); check (e.empty() && f.make (fs) != nullptr, std::string ("NAM: loads ") + n + " (" + f.info.architecture + " " + f.info.version + ")"); }
    { NamFile f; check (! f.load ("/nowhere/x.nam").empty() && ! f.isLoaded(), "NAM: missing file gives a message"); const auto bad = std::filesystem::temp_directory_path() / "vx_bad.nam"; if (auto* o = std::fopen (bad.string().c_str(), "wb")) { std::fputs ("{\"architecture\":\"WaveNet\",\"weights\":[1]}", o); std::fclose (o); } check (! f.load (bad).empty(), "NAM: damaged file gives a message"); std::filesystem::remove (bad); }
    { // the same capture must sound the same at every session rate, at the reported delay
        const auto level = [] (double rate, double hz, double& delay) { auto c = capture ("A2.nam", rate); const int n = (int) rate; Buf x ((size_t) n), y ((size_t) n); for (int i = 0; i < n; ++i) x[(size_t) i] = (float) (0.05 * std::sin (2 * kPi * hz * i / rate)); for (int i = 0; i + 16 <= n; i += 16) c->process (&x[(size_t) i], &y[(size_t) i], 16); std::complex<double> s = 0; int m = 0; for (int i = n / 2; i < n - 16; ++i, ++m) s += (double) y[(size_t) i] * std::polar (1.0, -2 * kPi * hz * (i - c->latency) / rate); delay = -std::arg (s) / (2 * kPi * hz); return 2 * std::abs (s) / m; };
        for (double rate : { 44100.0, 96000.0 }) { double d0, d1; const double a = level (48000, 500, d0), b = level (rate, 500, d1); check (std::abs (gainToDb (b / a)) < 0.1 && std::abs (d1 - d0) < 1.5e-5, "NAM: identical at " + std::to_string ((int) rate) + " Hz", gainToDb (b / a), "dB apart"); }
    }
    const auto riff = TestRiff::render (fs); const auto rig = [&] (int mode, bool on) { auto e = make ([&] (Engine& q) { q.set (nam_on, on); q.set (nam_mode, (float) mode); }); e->namSlots[0].give (capture ("A2.nam")); run (*e, riff); return run (*e, riff); };
    const auto vx = rig (1, false), amp = rig (1, true), ped = rig (0, true), full = rig (2, true);
    for (auto [b, n] : { std::pair { &amp, "amp" }, std::pair { &ped, "pedal" }, std::pair { &full, "full rig" } }) check (std::abs (gainToDb (rms (*b) / rms (vx))) < 4, std::string ("NAM: level matched as ") + n, gainToDb (rms (*b) / rms (vx)), "dB vs VX amp");
}
static void moreNam()
{
    const auto riff = TestRiff::render (fs); const auto rig = [&] (const std::function<void (Engine&)>& f, std::initializer_list<int> load) { auto e = std::make_unique<Engine>(); f (*e); e->prepare (fs); e->giveCab (conditionImpulse (makeFactoryCab (factoryCabs()[0]), fs)); e->parCab.give (std::make_unique<Convolver> (conditionImpulse (makeFactoryCab (factoryCabs()[4]), fs))); for (int u : load) e->namSlots[(size_t) u].give (capture ("A2.nam", fs)); run (*e, riff); return run (*e, riff); };
    const auto vx = rig ([] (Engine&) {}, {}), one = rig ([] (Engine& q) { q.set (nam_on, 1); }, { 0 });
    check (misfit (one, rig ([] (Engine& q) { q.set (nam2_on, 1); }, { 1 })) < -120 && misfit (one, rig ([] (Engine& q) { q.set (nam3_on, 1); }, { 2 })) < -120, "NAM 2 and NAM 3 sound exactly like NAM with the same capture");
    const auto pedals = rig ([] (Engine& q) { for (Param p : { nam_on, nam2_on, nam3_on }) { q.set (p, 1); q.set (p + 1, 0); } }, { 0, 1, 2 }), solo = rig ([] (Engine& q) { q.set (nam_on, 1); q.set (nam_mode, 0); }, { 0 }); check (misfit (solo, pedals) > -25, "Three NAM pedals run in series", misfit (solo, pedals), "dB"); check (std::abs (gainToDb (rms (pedals) / rms (vx))) < 7, "Three pedals stay level matched", gainToDb (rms (pedals) / rms (vx)), "dB");
    const auto both = rig ([] (Engine& q) { q.set (nam_on, 1); q.set (nam2_on, 1); q.set (nam2_blend, 50); }, { 0, 1 }); check (misfit (one, both) < -100, "Two identical NAM amps blend in phase", misfit (one, both), "dB");
    { const auto y = rig ([] (Engine& q) { q.set (nam_on, 1); q.set (nam_mode, 0); q.set (nam2_on, 1); }, { 0, 1 }); check (misfit (one, y) > -30 && rms (y) > 0.02, "A NAM pedal drives a NAM amp", misfit (one, y), "dB"); }
    const auto par = [] (Engine& q) { q.set (par_on, 1); q.set (par_blend, 100); }; const auto classic = rig (par, {}), pn = rig ([&] (Engine& q) { par (q); q.set (pnam_on, 1); }, { 3 }), rigged = rig ([&] (Engine& q) { par (q); q.set (pnam_on, 1); q.set (pnam_mode, 1); }, { 3 });
    check (misfit (classic, pn) > -10 && std::abs (gainToDb (rms (pn) / rms (classic))) < 5, "Parallel Amp plays its own NAM capture, level matched", gainToDb (rms (pn) / rms (classic)), "dB"); check (misfit (pn, rigged) > -10, "Parallel NAM as full rig skips the cabinet", misfit (pn, rigged), "dB");
    { // converted captures: whatever runs beside them must wait, so blends stay in phase
        const auto go = [&] (float blend) { auto e = std::make_unique<Engine>(); e->set (nam_on, 1); e->set (nam2_on, 1); e->set (nam2_blend, blend); e->prepare (44100); e->namSlots[0].give (capture ("A2.nam", 44100)); e->namSlots[1].give (capture ("A2.nam", 44100)); const auto r = TestRiff::render (44100); run (*e, r); return run (*e, r); }; const auto a = go (0), b = go (50); check (misfit (a, b) < -90, "Blended captures stay in phase at 44.1 kHz", misfit (a, b), "dB");
        int off = 0; for (int t = 0; t < 4; ++t) { auto e = std::make_unique<Engine>(); for (Param p : { gate_on, chug_on, amp_on, cab_on, ai_on, ai_protect, out_limit }) e->set (p, 0); for (Param p : { nam_on, nam2_on, nam3_on, pnam_on, par_on }) e->set (p, 1); for (Param p : { nam_blend, nam2_blend, nam3_blend, par_blend }) e->set (p, 0); e->set (nam_mode, (float) (t & 1)); e->set (nam2_mode, (float) (t >> 1 & 1)); e->prepare (44100); for (auto& q : e->namSlots) q.give (capture ("lstm.nam", 44100)); Buf x (9000); x[4000] = 0.5f; const auto y = run (*e, x); int at = 0; for (int i = 0; i < 9000; ++i) if (std::abs (y[(size_t) i]) > std::abs (y[(size_t) at])) at = i; off = std::max (off, std::abs (at - 4000 - e->latency())); } check (off == 0, "Latency is exact with four captures at 44.1 kHz", off, "samples off"); }
}
static std::vector<double> power (const Buf& x, int N) { std::vector<std::complex<double>> s ((size_t) N); for (int i = 0; i < N; ++i) s[(size_t) i] = x[x.size() - (size_t) N + (size_t) i] * (0.5 - 0.5 * std::cos (2 * kPi * i / N)); FFT<double> F (N); F.run (s.data(), false); std::vector<double> m; for (int i = 0; i < N / 2; ++i) m.push_back (std::norm (s[(size_t) i])); return m; }
static double inTune (const Buf& x, const std::vector<double>& hz) { const int N = 65536; const auto m = power (x, N); double t = 0, g = 0; for (int i = 1; i < N / 2; ++i) { t += m[(size_t) i]; for (double q : hz) if (std::abs (i * fs / N - q) < 4) { g += m[(size_t) i]; break; } } return 100 * g / t; }
static void organ()
{
    double worst = 100, quiet = 9, loud = 0; for (int d = 0; d < Organ::kBars; ++d) { Organ o; o.prepare (fs); Organ::Set s; s.bar[(size_t) d] = 8; s.rotary = 0; s.sustain = 0; o.set (s); Buf y; const double f[] { 82.41, 123.47, 196.0 }; for (int i = 0; i < 120000; ++i) { double x = 0, l, r; for (double q : f) x += 0.1 * std::sin (2 * kPi * q * i / fs); o.process (x, l, r); y.push_back ((float) l); } const double k = Organ::ratio (d); worst = std::min (worst, inTune (y, { f[0] * k, f[1] * k, f[2] * k })); quiet = std::min (quiet, rms (y, 60000)); loud = std::max (loud, rms (y, 60000)); }
    check (worst > 88, "Organ: all nine drawbars play a chord in tune", worst, "% worst"); check (gainToDb (loud / quiet) < 1, "Organ: drawbars are equally loud", gainToDb (loud / quiet), "dB apart");
    { Organ o; o.prepare (fs); Organ::Set s; s.bar[2] = 8; s.rotary = 0; s.sustain = 0; o.set (s); int at = -1, i = 0; for (auto v : TestRiff::note (82.4, 1, 0.05, 1, fs, 3)) { double l, r; o.process (v, l, r); if (at < 0 && std::abs (l) > 0.02) at = i; ++i; } check (at >= 0 && at < 48 * 25, "Organ: speaks quickly after the pick", at / 48.0, "ms"); }
    { const auto hold = [] (double sus) { Organ o; o.prepare (fs); Organ::Set s; s.bar[2] = 8; s.rotary = 0; s.sustain = sus; o.set (s); Buf y; for (auto v : TestRiff::note (110, 2, 0.05, 1, fs, 3)) { double l, r; o.process (v, l, r); y.push_back ((float) l); } return gainToDb (rms (y, 72000, 81600) / rms (y, 14400, 24000)); }; check (hold (1) > hold (0) + 6, "Organ: Sustain holds notes", hold (1) - hold (0), "dB more after 1.5 s"); }
    { Rotary q; q.prepare (fs); Buf l, r; for (int i = 0; i < 48000 * 4; ++i) { double a, b; q.process (0.1 * std::sin (2 * kPi * 1500 * i / fs), true, a, b); l.push_back ((float) a); r.push_back ((float) b); } int ups = 0; double e = 0, avg = rms (l, 144000); bool hi = false; for (int i = 144000; i < 192000; ++i) { e += 0.002 * (std::abs (l[(size_t) i]) - e); if (! hi && e > avg * 1.0) { hi = true; ++ups; } else if (hi && e < avg * 0.75) hi = false; } check (ups >= 5 && ups <= 8, "Organ: rotary spins at tremolo speed", ups, "turns per second"); check (misfit (l, r) > -12, "Organ: rotary is stereo", misfit (l, r), "dB"); }
}
static void shutterFx()
{
    const auto go = [] (const std::function<void (Shutter::Set&)>& f, double hz, int n = 192000) { Shutter s; s.prepare (fs); Shutter::Set q; q.rate = 8; f (q); Buf y; for (int i = 0; i < n; ++i) { double a = 0.2 * std::sin (2 * kPi * hz * i / fs), b = a; s.track (a); s.process (a, b, q); y.push_back ((float) a); } return y; };
    { const auto y = go ([] (Shutter::Set& q) { q.open = 0.5; q.edge = 0.0005; }, 440); double on = 0, off = 0; for (int k = 0; k < 16; ++k) { on += rms (y, (size_t) (k * 6000 + 600), (size_t) (k * 6000 + 2700)) / 16; off += rms (y, (size_t) (k * 6000 + 3300), (size_t) (k * 6000 + 5800)) / 16; } check (gainToDb (on / 0.1414) > -0.2 && gainToDb (off / on) < -100, "Stutter-Shutter: opens and closes on time at 8 Hz", gainToDb (off / on), "dB when closed"); }
    { Shutter s; s.prepare (fs); Shutter::Set q; q.rate = 8; q.mode = 1; q.repeats = 4; q.open = 1; Buf x, y; unsigned r = 4; for (int i = 0; i < 24000; ++i) { r = r * 1664525u + 1013904223u; double a = 0.3 * (r / 4294967296.0 - 0.5), b = a; x.push_back ((float) a); s.process (a, b, q); y.push_back ((float) a); } double w = 0; for (int k = 1; k < 4; ++k) for (int i = 400; i < 5800; ++i) w = std::max (w, (double) std::abs (y[(size_t) (k * 6000 + i)] - x[(size_t) i])); check (w < 1e-6, "Stutter-Shutter: Repeat plays the same slice again, sample for sample", w); }
    { const auto rig = [] (float on, float mix) { auto e = make ([&] (Engine& q) { q.set (sht_on, on); q.set (sht_mix, mix); q.set (sht_i2, 7); q.set (out_limit, 0); }); const auto r = TestRiff::render (fs); run (*e, r); return run (*e, r); }; const auto dry = rig (0, 100), none = rig (1, 0), half = rig (1, 50), full = rig (1, 100); Buf sum; for (size_t i = 0; i < dry.size(); ++i) sum.push_back (0.5f * (dry[i] + full[i])); check (misfit (dry, none) < -120, "Stutter-Shutter: Mix at 0% is the original amp signal", misfit (dry, none), "dB"); check (misfit (half, sum) < -100 && misfit (dry, full) > -10, "Stutter-Shutter: Mix at 50% is half amp, half stutter, in phase", misfit (half, sum), "dB"); }
    { int wrong = 0, n = 0; for (int key = 0; key < 12; ++key) for (int sc = 1; sc < 10; ++sc) for (int note = 28; note < 64; ++note) for (int iv = -24; iv <= 24; ++iv) { if (iv == 0) continue; const double st = Shutter::shiftFor (note, iv, key, sc); const int t = note + (int) st; ++n; if (! (Shutter::scaleMask (sc) >> ((((t - key) % 12) + 12) % 12) & 1) || std::abs (st - iv) > 2) ++wrong; } check (wrong == 0, "Stutter-Shutter: every interval lands in key, in every key and scale", n, "combinations"); }
    { const auto y = go ([] (Shutter::Set& q) { q.open = 1; q.steps = 1; q.interval[0] = 3; q.key = 4; q.scale = 1; }, 82.41); const auto z = go ([] (Shutter::Set& q) { q.open = 1; q.steps = 1; q.interval[0] = 3; q.key = 4; q.scale = 2; }, 82.41); check (inTune (y, { 82.41 * std::pow (2, 4 / 12.0) }) > 97 && inTune (z, { 82.41 * std::pow (2, 3 / 12.0) }) > 97, "Stutter-Shutter: a third on low E is major in E major, minor in E minor", inTune (y, { 82.41 * std::pow (2, 4 / 12.0) }), "% in tune"); }
    { double w = 0; for (double f : { 41.2, 51.91, 61.74, 82.41, 110.0, 196.0, 329.63 }) { NoteTracker t; t.prepare (fs); for (auto v : TestRiff::note (f, 0.5, 0.1, 1, fs, 4)) t.push (v); w = std::max (w, std::abs (t.note - 69 - 12 * std::log2 (f / 440))); } check (w < 0.2, "Stutter-Shutter: recognises the played note", w * 100, "cents worst"); }
}
static void metronome()
{
    const auto clicks = [] (const std::function<void (Engine&)>& f, bool host = false, double start = 0) { auto e = make ([&] (Engine& q) { q.set (met_on, 1); q.set (met_vol, 100); f (q); }); std::vector<int> at; Buf z (64), a (64), b (64); double quiet = -1; for (int i = 0; i < 4 * 48000; i += 64) { if (host) e->setTransport (90, true, start + i * 90 / 60.0 / fs); else e->setTransport (0, false, 0); e->process (z.data(), nullptr, a.data(), b.data(), 64); for (int k = 0; k < 64; ++k) { const bool loud = std::abs (a[(size_t) k]) > 0.1; if (loud && i + k > quiet) at.push_back (i + k); if (loud) quiet = i + k + 5000; } } return at; };
    const auto even = [] (const std::vector<int>& c, double step) { double w = 0; for (size_t i = 1; i < c.size(); ++i) w = std::max (w, std::abs (c[i] - c[i - 1] - step)); return w; };
    const auto a = clicks ([] (Engine& q) { q.set (met_bpm, 150); }); check (a.size() == 10 && even (a, 19200) < 30, "Metronome: 150 BPM clicks every 400 ms", even (a, 19200) / 48, "ms off");
    const auto t = clicks ([] (Engine& q) { q.set (met_bpm, 120); q.set (met_sub, 2); }); check (t.size() == 24 && even (t, 8000) < 30, "Metronome: triplets", (double) t.size(), "clicks in 4 s");
    { auto e = make ([] (Engine& q) { q.set (met_on, 1); q.set (met_beats, 0); q.set (met_accent, 0); }); Buf a (24000), z (24000), b (24000); e->process (z.data(), nullptr, a.data(), b.data(), 24000); float pk = 0; for (auto v : a) pk = std::max (pk, std::abs (v)); const auto riff = TestRiff::render (fs); auto g = make(); run (*g, riff); const double guitar = rms (run (*g, riff)), click = rms (a, 0, 1200); check (click > guitar * 1.5 && pk <= 1.0, "Metronome: clearly louder than the guitar at the default volume", gainToDb (click / guitar), "dB"); }
    const auto h = clicks ([] (Engine&) {}, true, 0.5); check (! h.empty() && std::abs (h[0] - (16000 + 11)) < 40 && even (h, 32000) < 40, "Metronome: follows the host's beat, delay included", h.empty() ? -1 : h[0] / 48.0, "ms"); check (clicks ([] (Engine& q) { q.offline = true; }).empty(), "Metronome: silent in bounces");
}
/** Turns the reverb into Gravewake, on a type that has a use for the given parameter. */
static void useGravewake (Engine& q, int p = -1)
{
    q.set (rvb_on, 1); q.set (rvb_type, 1); q.set (gw_mix, 100); int type = gw::Hall; if (p >= kGwFirst && ! gravewakeUses (type, p)) for (type = 0; type < gw::kNumEngines - 1 && ! gravewakeUses (type, p); ++type) {}
    q.set (gw_engine, (float) type); const std::string id = p >= 0 ? kParams[p].id : "";
    if (type == gw::Swell) q.set (gw_param1, 0); if (type == gw::Shimmer) q.set (gw_param1, 0.9f); if (type == gw::Cloud) { q.set (gw_cloud_shift, 60); q.set (gw_cloud_shift_mix, 80); q.set (gw_cloud_pitch_mix, 80); } if (type == gw::Chorale) { q.set (gw_chorale_interval, 1); q.set (gw_chorale_reg_mix, 90); } if (type == gw::Shimmer) q.set (gw_shimmer_blend, 90); if (type == gw::Magneto) { q.set (gw_tape_wow, 60); q.set (gw_param1, 0.2f); }
    if (p == gw_swell_mode) q.set (gw_mix, 40); if (p == gw_swell_fall) { for (Param o : { amp_on, cab_on, gate_on, chug_on, ld_on, par_on, thk_on, pitch_on, ai_on, eq_on, nam_on, nam2_on, nam3_on }) q.set (o, 0); q.set (gw_param2, 0.4f); } // natural picking dynamics, so the swell closes between notes
    if (p == gw_pre_mod_rate) q.set (gw_pre_mod, 100); if (p == gw_mod_rate) q.set (gw_mod, 100); if (p == gw_duck_release) q.set (gw_duck, 100); if (p == gw_hold_release) q.set (gw_freeze, 1); if (p == gw_low_xover) q.set (gw_low_decay, 0.2f); if (p == gw_damping) q.set (gw_high_decay, 0.1f);
}
static void gravewake()
{
    const auto riff = TestRiff::render (fs); bool finite = true; std::string silent; std::vector<Buf> all; double most = 0; const auto dry = [&] { auto e = make(); run (*e, riff); return run (*e, riff); }();
    for (int t = 0; t < gw::kNumEngines; ++t) { auto e = make ([&] (Engine& q) { q.set (rvb_on, 1); q.set (rvb_type, 1); q.set (gw_engine, (float) t); q.set (gw_mix, 35); if (t == gw::Swell) q.set (gw_param1, 0.1f); }); run (*e, riff); auto y = run (*e, riff); for (auto v : y) finite &= std::isfinite (v); const double off = gainToDb (rms (y) / rms (dry)); most = std::max (most, std::abs (off)); if (misfit (dry, y) < -30) silent += std::string (gw::engineInfo (t).name) + " "; all.push_back (y); }
    check (finite && silent.empty(), "Gravewake: all twelve reverbs sound " + silent); check (most < 3, "Gravewake: reverbs keep the level of the rig at default mix", most, "dB"); double close = 99; for (size_t i = 0; i < all.size(); ++i) for (size_t k = 0; k < i; ++k) close = std::min (close, misfit (all[i], all[k])); check (close > -30, "Gravewake: all twelve differ", close, "dB");
    { auto a = make ([] (Engine& q) { q.set (rvb_on, 1); }), b = make ([] (Engine& q) { q.set (rvb_on, 1); q.set (gw_engine, 8); q.set (gw_decay, 1); q.set (gw_freeze, 1); }); check (run (*a, riff) == run (*b, riff) && b->gravewake.sleeping(), "Gravewake: the Studio reverb is untouched and Gravewake sleeps beside it"); }
    { auto e = make ([] (Engine& q) { useGravewake (q); q.set (gw_mix, 40); }); run (*e, riff); e->set (rvb_on, 0); const auto t = run (*e, Buf (24000)); check (gainToDb (rms (t, 2400, 12000)) > -65, "Gravewake: tail rings out when switched off", gainToDb (rms (t, 2400, 12000)), "dB"); for (int i = 0; i < 30; ++i) run (*e, Buf (48000)); check (e->gravewake.sleeping(), "Gravewake: goes to sleep after the tail"); }
    { auto e = make ([] (Engine& q) { useGravewake (q); q.set (gate_on, 0); }); run (*e, riff); e->set (gw_freeze, 1); run (*e, Buf (24000)); const auto a = run (*e, Buf (48000)); for (int i = 0; i < 20; ++i) run (*e, Buf (48000)); const auto b = run (*e, Buf (48000)); check (rms (a) > 1e-4 && std::abs (gainToDb (rms (b) / rms (a))) < 1.5, "Gravewake: Freeze holds the tail for 20 seconds", gainToDb (rms (b) / rms (a)), "dB"); }
    { auto e = make ([] (Engine& q) { useGravewake (q); q.set (gw_decay, 0.7f); }); run (*e, riff); e->gravewake.beginChange(); e->set (gw_engine, gw::Room); e->set (gw_decay, 0.1f); e->gravewake.endChange(); const auto y = run (*e, Buf (24000)); check (gainToDb (rms (y, 7200, 16800)) > -55, "Gravewake: old tail spills over into a new preset", gainToDb (rms (y, 7200, 16800)), "dB"); }
    { std::vector<double> s; for (double tempo : { 60.0, 120.0 }) { auto e = make ([] (Engine& q) { for (Param o : { gate_on, chug_on, amp_on, cab_on, ai_on, ai_protect, out_limit }) q.set (o, 0); useGravewake (q); q.set (gw_engine, gw::Magneto); q.set (gw_tape_sync, 5); q.set (gw_tape_heads, 0); q.set (gw_param2, 0); q.set (gw_tape_wow, 0); q.set (gw_tape_flutter, 0); q.set (gw_mod, 0); q.set (gw_predelay, 0); }); e->setTransport (tempo, false, 0); run (*e, Buf (4800)); Buf x (72000); for (int i = 0; i < 60; ++i) x[(size_t) i] = 0.4f; const auto y = run (*e, x); int at = 2000; for (int i = 2000; i < 72000; ++i) if (std::abs (y[(size_t) i]) > std::abs (y[(size_t) at])) at = i; s.push_back (at / 48.0); } check (std::abs (s[0] - 1000) < 15 && std::abs (s[1] - 500) < 15, "Gravewake: tape locks to the tempo", s[1], "ms at 120 BPM"); }
}
static void everythingOn (Engine& e) { for (Param p : { di_on, ld_on, pitch_on, thk_on, par_on, lofi_on, eq_on, flt_on, cho_on, dly_on, rvb_on, dly_sync, nam_on, nam2_on, nam3_on, pnam_on, org_on, sht_on }) e.set (p, 1); e.set (nam2_mode, 0); e.set (nam2_blend, 50); e.set (nam3_blend, 50); e.set (sht_open, 70); e.set (sht_depth, 60); e.set (sht_i3, 7); e.set (sht_i5, -5); e.set (org_mix, 40); e.set (nam_blend, 60); e.set (eq_b05, 5); e.set (dly_mode, 1); e.set (dly_mix, 60); e.set (rvb_mix, 60); e.set (flt_vol, 20); e.set (flt_blend, 70); e.set (dly_fb, 60); e.set (pitch_tune, -2); e.set (pitch_wham, 30); e.set (pitch_mix, 70); e.set (lofi_blend, 50); }
static void engine()
{
    auto riff = TestRiff::render (fs); unsigned r = 9; for (auto& v : riff) { r = r * 1664525u + 1013904223u; v += (float) ((r / 4294967296.0 - 0.5) * 0.0006); }
    { auto a = make (everythingOn), b = make (everythingOn); const auto x = run (*a, riff, 512), y = run (*b, riff, 37); double d = 0; for (size_t i = 0; i < x.size(); ++i) d = std::max (d, (double) std::abs (x[i] - y[i])); check (d < 1e-6, "Same output for every host buffer size", d); /* -120 dB: compilers round vectorised and scalar loops differently */ }
    { auto a = make (everythingOn); run (*a, Buf (riff.begin(), riff.begin() + 4800)); std::vector<std::unique_ptr<Convolver>> c; Buf l (512), q (512); gAllocs = 0;
      for (size_t i = 0; i + 512 < 96000; i += 512) { if (i == 20480) { a->giveCab (conditionImpulse (makeFactoryCab (factoryCabs()[1]), fs)); a->namSlots[0].give (capture ("A2.nam")); a->startAlign(); a->match.startAnalysis(); a->playRiff (true); } if (i == 40960) for (Param p : { ld_on, gate_on, amp_on, cab_on, par_on, pitch_on, thk_on, lofi_on, di_on, chug_on, eq_on, flt_on, cho_on, dly_on, rvb_on, nam_on, nam2_on, nam3_on, pnam_on, org_on, sht_on }) a->set (p, 0); if (i == 61440) for (int p = 0; p < kNumParams; ++p) if (p != quality) a->set (p, kParams[p].max); gWatch = true; a->process (&riff[i], nullptr, l.data(), q.data(), 512); gWatch = false; }
      check (gAllocs == 0, "No memory allocation in the audio callback", gAllocs); }
    { // latency: the chain with all processing off, against the reported value
        for (int pit : { 0, 1 }) { auto a = make ([&] (Engine& e) { for (Param p : { gate_on, chug_on, amp_on, cab_on, ai_on, ai_protect, out_limit }) e.set (p, 0); e.set (pitch_on, (float) pit); e.set (pitch_mix, 0); }); Buf x (4800); x[1000] = 0.5f; const auto y = run (*a, x); int at = 0; for (int i = 0; i < 4800; ++i) if (std::abs (y[(size_t) i]) > std::abs (y[(size_t) at])) at = i; check (at - 1000 == a->latency(), pit ? "Reported latency is exact (pitch on)" : "Reported latency is exact", at - 1000, "samples"); }
        auto a = make ([] (Engine& e) { for (Param p : { gate_on, chug_on, cab_on, ai_on }) e.set (p, 0); e.set (amp_drive, 0); }); Buf x (24000); for (int i = 0; i < 24000; ++i) x[(size_t) i] = (float) (0.004 * std::sin (2 * kPi * 1000 * i / fs) * (i > 12000)); const auto y = run (*a, x); int on = 12000; while (on < 23999 && std::abs (y[(size_t) on]) < 0.002) ++on; check (on - 12000 <= a->latency() + 24, "Amp path starts within the reported latency", on - 12000, "samples");
    }
    { auto a = make(); run (*a, riff); const auto y = run (*a, Buf (48000, 0.0f)); check (gainToDb (rms (y, 24000)) < -100, "Silent when you stop playing", gainToDb (rms (y, 24000)), "dB"); }
    { // switching: no step larger than the signal itself makes
        double worst = 0; std::string which; Buf tone; for (int i = 0; i < 48000; ++i) tone.push_back ((float) (0.2 * std::sin (2 * kPi * 110 * i / fs)));
        for (Param p : { di_on, gate_on, chug_on, ld_on, pitch_on, amp_on, thk_on, par_on, cab_on, lofi_on, cleanse, par_inv, tuner_on, eq_on, flt_on, cho_on, dly_on, rvb_on, org_on, rvb_type, gw_engine, gw_freeze, amp_model, par_model })
        { auto a = make(); a->set (cab_hc, 2500); const auto pre = run (*a, tone); if (p == par_model) a->set (par_on, 1), run (*a, tone); if (p == rvb_type) a->set (rvb_on, 1), run (*a, tone); if (p >= gw_engine) a->set (rvb_on, 1), a->set (rvb_type, 1), run (*a, tone); a->set (p, p == amp_model || p == par_model ? 5.0f : a->get (p) > 0.5f ? 0.0f : 1.0f); const auto post = run (*a, tone); const auto rough = [] (const Buf& b, size_t s, size_t e) { double m = 0; for (size_t i = s + 3; i < e; ++i) m = std::max (m, (double) std::abs (b[i] - 3 * b[i - 1] + 3 * b[i - 2] - b[i - 3])); return m; };
          const double jump = rough (post, 0, 2400) / std::max ({ rough (pre, 40000, 48000), rough (post, 30000, 48000), 1e-3 }); if (jump > worst) { worst = jump; which = kParams[p].id; } }
        check (worst < 2.0, "Switching modules is click-free (worst: " + which + ")", worst, "x normal");
    }
    { // robustness
        std::srand (3); bool ok = true; double pk = 0; for (int t = 0; t < 60; ++t) { auto a = make ([&] (Engine& e) { for (int p = 0; p < kNumParams; ++p) { const auto& i = kParams[p]; const int n = p == in_source || p == lofi_mode ? 1 : p == quality ? 0 : i.kind == Kind::Choice ? 2 : 0; const double u = std::rand() / (double) RAND_MAX; const double q = t % 3 == 0 ? std::round (u) : u; e.set (p, i.kind == Kind::Choice ? (float) (int) (u * (n + 0.99)) : i.kind == Kind::Toggle ? (float) (u > 0.4) : (float) (i.min + q * (i.max - i.min))); } e.set (out_limit, 1); e.set (tuner_on, 0); });
            Buf x (riff.begin(), riff.begin() + 9600); if (t % 4 == 0) for (auto& v : x) v = v > 0 ? 1.0f : -1.0f; if (t % 5 == 0) x[500] = std::numeric_limits<float>::quiet_NaN(); for (auto v : run (*a, x)) { ok &= std::isfinite (v); pk = std::max (pk, (double) std::abs (v)); } for (auto v : run (*a, Buf (4800))) ok &= std::isfinite (v); }
        check (ok && pk <= 1.0, "60 random settings with abusive input stay finite and below 0 dBFS", pk);
    }
    { auto a = make ([] (Engine& e) { e.set (par_on, 1); }); run (*a, riff); a->startAlign(); run (*a, riff); check (a->alignReady(), "Auto Align: captures both amps", 1); const auto al = a->finishAlign();
      const auto level = [&] (double ms, bool inv) { auto b = make ([&] (Engine& e) { e.set (par_on, 1); e.set (par_blend, 50); e.set (par_align, (float) ms); e.set (par_inv, inv); }); run (*b, riff); return rms (run (*b, riff)); };
      check (al.ok && level (al.ms, al.invert) >= level (al.ms, ! al.invert), "Auto Align: picks the polarity and offset that add up", al.ms, "ms"); }
    // every parameter must do something audible in a situation where it applies
    int dead = 0, n = 0;
    for (int p = 0; p < kNumParams; ++p)
    {
        if (p == tuner_ref || p == tuner_view) continue; // display only; covered by the tuner test
        const auto& i = kParams[p]; float lo = i.min, hi = i.max; if (i.kind == Kind::Choice) { int k = 1; for (const char* c = i.choices; *c; ++c) k += *c == '|'; lo = 0; hi = (float) (k - 1); }
        const auto render = [&] (float v)
        {
            auto e = make ([&] (Engine& q) { everythingOn (q); q.set (tuner_on, p == tuner_mute); q.set (tuner_mute, 1); if (p == ai_protect) q.set (in_gain, 24), q.set (ai_on, 0); if (p == cleanse) q.set (lofi_on, 0); const std::string id = kParams[p].id; if (id.rfind ("org_", 0) == 0) { for (Param z : { sht_on, dly_on, rvb_on, cho_on, flt_on, lofi_on }) q.set (z, 0); q.set (org_mix, 100); for (int z = org_b1; z <= org_b9; ++z) q.set (z, 3); } if (id.rfind ("sht_", 0) == 0) { for (Param z : { org_on, dly_on, rvb_on, cho_on, flt_on, lofi_on }) q.set (z, 0); q.set (sht_depth, 100); q.set (sht_sync, p != sht_rate); q.set (sht_mode, p == sht_rep); } if (p == sht_key) q.set (sht_scale, 1); if (p == sht_scale) for (int z = 0; z < 8; ++z) q.set (sht_i1 + z, (float) (z + 1)); if (p == sht_sync) q.set (sht_rate, 21); if (std::string (kParams[p].module) == "Metronome") { q.set (met_on, 1); q.set (met_vol, 100); q.set (met_bpm, 200); q.set (met_beats, 1); q.set (out_gain, -36); } if (p == nam_on) q.set (nam_blend, 100); if (id.rfind ("pnam", 0) == 0) q.set (par_blend, 90); if (id.rfind ("par_", 0) == 0) q.set (pnam_on, 0); if (p == dly_time) q.set (dly_sync, 0); if (p == dly_mdep || p == dly_mrate) q.set (dly_mode, 3), q.set (dly_mdep, 60); if (p == out_limit) q.set (out_gain, 12);
                q.set (gate_thr, -35); if (p >= kGwFirst) { for (Param z : { org_on, sht_on, dly_on, flt_on, cho_on, lofi_on }) q.set (z, 0); useGravewake (q, p); if (p == gw_mix) q.set (gw_mix, 0); } q.set ((int) p, v); });
            std::array<float, 16> m; for (int b = 0; b < 16; ++b) m[(size_t) b] = (float) (DIMatch::reference (1, b) + (b % 4) * 2 - b * 0.5); e->match.setMeasured (m.data(), true);
            Buf l (48000), q (48000), in (riff.begin(), riff.begin() + 48000), in2 (in); for (auto& s : in2) s *= -0.5f; e->setTransport (p == met_sync ? 90 : 0, false, 0); if (p == gw_swell_fall) { for (size_t s = 16000; s < in.size(); ++s) in[s] *= 0.004f; in2 = in; e->process (in.data(), in2.data(), l.data(), q.data(), 16000); e->process (&in[16000], &in2[16000], &l[16000], &q[16000], 32000); } else if (p == gw_spill || p == gw_spill_time || p == gw_freeze || p == gw_infinite || p == gw_hold_release) { std::fill (in.begin() + 16000, in.end(), 0.0f); in2 = in; e->process (in.data(), in2.data(), l.data(), q.data(), 16000); if (p == gw_spill || p == gw_spill_time) e->set (gw_engine, gw::Room), e->set (gw_decay, 0); else if (p == gw_hold_release) e->set (gw_freeze, 0), e->set (gw_decay, 0); e->process (&in[16000], &in2[16000], &l[16000], &q[16000], 32000); l.erase (l.begin(), l.begin() + 16000); } else e->process (in.data(), in2.data(), l.data(), q.data(), 48000); l.insert (l.end(), q.begin(), q.end()); return l;
        };
        const auto a = render (lo), b = render (hi); Buf d (a.size()); for (size_t k = 0; k < a.size(); ++k) d[k] = a[k] - b[k];
        const double db = gainToDb (rms (d) / std::max (rms (a), rms (b))); ++n; if (db < -45) { ++dead; std::printf ("      %s has no effect (%.1f dB)\n", i.id, db); }
    }
    check (dead == 0, "All " + std::to_string (n) + " audio parameters change the sound", dead, "without effect");
}
int main (int argc, char** argv)
{
#if defined(__SSE__) || defined(_M_X64)
    _mm_setcsr (_mm_getcsr() | 0x8040);
#endif
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    if (argc > 1 && std::string (argv[1]) == "gravewake") { gravewake(); engine(); std::printf ("%d failed\n", failed); return failed != 0; }
    if (argc > 1) { amplifier(); ampModels(); chain(); return failed != 0; } // quick run
    foundation(); amplifier(); ampModels(); chain(); inputModules(); toneModules(); cabinet(); effects(); namLoader(); moreNam(); organ(); shutterFx(); metronome(); gravewake(); engine();
    std::printf ("\n%d passed, %d failed\n", passed, failed); return failed != 0;
}
