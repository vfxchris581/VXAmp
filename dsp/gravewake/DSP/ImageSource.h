// Image-source model of a rectangular room, producing tap delays, gains and a tone group per ear.
#pragma once
#include "Network.h"
namespace gw {

struct RoomGeometry {
    double dim[3] { 8, 6, 3 }, src[3] { 2, 3, 1.5 }, lis[3] { 6, 3, 1.5 };
    double reflect = 0.8;       // amplitude reflectance per bounce
    double ear = 0.09;          // half distance between the ears, metres
    double shadow = 0.5;        // how strongly the far ear is attenuated and darkened
    int maxPaths = 64; int order = 3; uint32_t seed = 1;
};

class ImageSource {
public:
    static constexpr int kTones = 3;    // bright, mid, dark
    // Emits groups in the order tone0L, tone0R, tone1L, ... starting at group g0. Returns paths used.
    template <class Set> int build (const RoomGeometry& r, double fs, Set& s, int g0, int& tap, int maxDelay)
    {
        int n = 0; const int R = r.order; Rng rng (r.seed);
        double direct = 0; for (int a = 0; a < 3; ++a) direct += (r.src[a] - r.lis[a]) * (r.src[a] - r.lis[a]);
        direct = std::sqrt (std::max (direct, 0.25));
        for (int x = -R; x <= R; ++x) for (int y = -R; y <= R; ++y) for (int z = -R; z <= R; ++z)
            for (int q = 0; q < 8; ++q)
            {
                const int c[3] = { x, y, z }; double v[3]; int bounces = 0;
                for (int a = 0; a < 3; ++a) { const int f = (q >> a) & 1; v[a] = (f ? -r.src[a] : r.src[a]) + 2 * c[a] * r.dim[a] - r.lis[a]; bounces += std::abs (2 * c[a] - f); }
                const float j1 = rng.bi(), j2 = rng.bi();
                if (bounces == 0 || n >= kMaxPaths) continue;
                // Slight scattering breaks up the regular lattice that otherwise rings and sweeps.
                double dist = std::sqrt (v[0]*v[0] + v[1]*v[1] + v[2]*v[2]) * (1 + 0.018 * j1 * std::min (bounces, 3));
                Path& p = paths[n++]; p.dist = (float) dist; p.b = (short) bounces;
                p.side = (float) (v[1] / std::max (dist, 0.1));
                p.g = (float) (std::pow (r.reflect, bounces) * direct / std::max (dist, direct * 0.5) * (1 + 0.15 * j2)) * ((rng.next() & 3) == 0 && bounces > 1 ? -1.0f : 1.0f);
            }
        const int use = std::min (n, r.maxPaths);
        std::nth_element (paths, paths + std::max (0, use - 1), paths + n, [] (const Path& a, const Path& b) { return a.dist < b.dist; });
        for (int tone = 0; tone < kTones; ++tone) for (int ear = 0; ear < 2; ++ear)
        {
            s.start[g0 + tone * 2 + ear] = tap;
            for (int i = 0; i < use; ++i)
            {
                const Path& p = paths[i]; const double facing = (ear ? 1 : -1) * p.side;   // +1: arrives at this ear directly
                const double dark = p.b * 0.45 + r.shadow * std::max (0.0, -facing) * 1.6;
                const int t = dark < 1.0 ? 0 : dark < 2.1 ? 1 : 2;
                if (t != tone) continue;
                const int d = (int) std::lround ((p.dist - direct - facing * r.ear * 1.3 + r.ear * 1.3) / 343.0 * fs);
                if (d < 1 || d >= maxDelay) continue;
                s.d[tap] = d; s.g[tap] = p.g * (float) (1 - r.shadow * 0.65 * std::max (0.0, -facing)); ++tap;
            }
        }
        s.start[g0 + kTones * 2] = tap;
        return use;
    }
private:
    static constexpr int kMaxPaths = 6000;
    struct Path { float dist, g, side; short b; };
    Path paths[kMaxPaths];
};
} // namespace gw
