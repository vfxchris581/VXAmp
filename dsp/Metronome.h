#pragma once
#include "Common.h"

namespace vx
{
/** Click track. Runs freely, or follows the host's position when it plays. */
class Metronome
{
    static constexpr long long kNone = -(1LL << 60);
    double fs = 48000, pos = 0, env = 0, ph = 0, ph2 = 0, freq = 1000, decay = 0.99, level = 0; long long last = kNone; bool was = false;
public:
    struct Set { bool on = false, accent = true; double bpm = 120, volume = 0.5; int beats = 4, sub = 1, sound = 0; };
    std::atomic<int> beat { -1 }; // for the display: beat in the bar, -1 when stopped
    void prepare (double sr) { fs = sr; env = 0; pos = 0; last = kNone; was = false; beat = -1; }
    /** Song position in quarter notes for the next sample. */
    void locate (double quarter) { if (std::abs (quarter - pos) > 0.002) last = kNone; pos = quarter;  }
    double process (const Set& s)
    {
        if (! s.on) { if (was) { was = false; beat = -1; } if (env < 1e-5) return 0; }
        else
        {
            if (! was) { was = true; if (! hosted) pos = 0; last = kNone; }
            const long long tick = (long long) std::floor (pos * s.sub + 1e-7);
            if (tick != last)
            {
                const bool first = last == kNone; last = tick;
                if (! first || std::abs (pos * s.sub - (double) tick) < 1e-3) // joining mid-beat: wait for the next one
                {
                    const long long q = tick >= 0 ? tick / s.sub : (tick - s.sub + 1) / s.sub; const int in = (int) (((tick % s.sub) + s.sub) % s.sub), b = (int) (((q % s.beats) + s.beats) % s.beats);
                    const bool strong = in == 0 && b == 0 && s.accent, weak = in != 0; if (in == 0) beat = b;
                    static const double f[] { 2400, 860, 1000 }, d[] { 0.006, 0.014, 0.035 }; freq = f[s.sound] * (strong ? 1.5 : weak ? 0.8 : 1); decay = std::exp (-1 / (d[s.sound] * fs)); level = strong ? 1.0 : weak ? 0.4 : 0.7; env = 1; ph = ph2 = 0;
                }
            }
            pos += s.bpm / 60 / fs;
        }
        const double w = 2 * kPi * freq / fs; ph += w; ph2 += w * 1.47; const double y = s.sound == 1 ? 0.6 * std::sin (ph) + 0.5 * std::sin (ph2) : std::sin (ph); const double o = y * env * level * s.volume * 0.8; env *= decay; return o;
    }
    bool hosted = false;
};
}
