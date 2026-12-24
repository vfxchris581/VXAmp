// Offline renderer: plays the built-in riff (or a raw float32 file) through the engine. Usage: render out.raw [id=value ...] [cab=N] [parcab=N] [in=file.raw]
#include "Engine.h"
#include "NamFile.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif
int main (int argc, char** argv)
{
#if defined(__SSE__)
    _mm_setcsr (_mm_getcsr() | 0x8040);
#endif
    using namespace vx; Engine e; const double fs = 48000; int cab = 0, pcab = 4; auto in = TestRiff::render (fs); NamFile nam; std::vector<std::pair<int, NamFile*>> late;
    for (int i = 2; i < argc; ++i)
    {
        std::string a = argv[i]; const auto q = a.find ('='); if (q == std::string::npos) continue; const auto k = a.substr (0, q), v = a.substr (q + 1);
        if (k == "cab") cab = std::atoi (v.c_str()); else if (k == "parcab") pcab = std::atoi (v.c_str());
        else if (k == "nam2" || k == "nam3" || k == "pnam") { static NamFile more[4]; const int u = k == "nam2" ? 1 : k == "nam3" ? 2 : 3; more[u].load (v); late.push_back ({ u, &more[u] }); }
        else if (k == "nam") { const auto e2 = nam.load (v); if (! e2.empty()) std::printf ("%s\n", e2.c_str()); }
        else if (k == "in") { in.clear(); if (auto* f = std::fopen (v.c_str(), "rb")) { float s; while (std::fread (&s, 4, 1, f) == 1) in.push_back (s); std::fclose (f); } }
        else { bool ok = false; for (int p = 0; p < kNumParams; ++p) if (k == kParams[p].id) { e.set (p, (float) std::atof (v.c_str())); ok = true; } if (! ok) { std::printf ("unknown %s\n", k.c_str()); return 1; } }
    }
    e.prepare (fs);
    e.mainCab.give (std::make_unique<Convolver> (conditionImpulse (makeFactoryCab (factoryCabs()[(size_t) cab]), fs)));
    e.parCab.give (std::make_unique<Convolver> (conditionImpulse (makeFactoryCab (factoryCabs()[(size_t) pcab]), fs)));
    for (auto& q : late) if (auto c = q.second->make (fs)) e.namSlots[(size_t) q.first].give (std::move (c));
    if (auto c = nam.make (fs)) { std::printf ("%s: in %.3f out %.3f, %d samples\n", nam.info.architecture.c_str(), c->rmsIn, c->rmsOut, c->latency); e.namSlots[0].give (std::move (c)); }
    std::vector<float> x; for (int k = 0; k < 3; ++k) x.insert (x.end(), in.begin(), in.end()); std::vector<float> l (x.size()), r (x.size());
    const auto t0 = std::chrono::steady_clock::now(); for (size_t i = 0; i < x.size(); i += 64) e.process (&x[i], nullptr, &l[i], &r[i], (int) std::min<size_t> (64, x.size() - i));
    const double t = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    double pk = 0, s = 0; const size_t from = in.size() * 2; for (size_t i = from; i < x.size(); ++i) { pk = std::max (pk, (double) std::abs (l[i])); s += l[i] * l[i]; }
    std::printf ("peak %.1f dB  rms %.1f dB  auto %.1f dB  cpu %.1f%%  latency %d\n", gainToDb (pk), 10 * std::log10 (s / in.size() + 1e-12), e.autoGainDb(), 100 * t / (x.size() / fs), e.latency());
    if (auto* f = std::fopen (argv[1], "wb")) { for (size_t i = from; i < x.size(); ++i) { std::fwrite (&l[i], 4, 1, f); std::fwrite (&r[i], 4, 1, f); } std::fclose (f); }
}
