// Band-limited steps (BLEP) for the oscillators' jumps: the saw's wrap, a pulse's two edges, a square sub.
//
// From Twisted Genetics' tracker Paula's Revenge (TwistedGenetics/Paula-s-Revenge, Source/engine/Blep.h / Blep.cpp,
// its "G4" change): BlepTable is the same table, BlepRing the same ring, with one addition here for the engines that
// render a block per oscillator (add()'s `ahead`). Only std headers, so the ported character engines can use it too.
//
// A naive saw jumps by -2 at each wrap; that jump's images above Nyquist fold back as out-of-tune tones. A 2-point
// polyBLEP only rounds the jump over two samples: on a high C its leftovers still fold back about 45 dB down. Here each
// jump instead gets what a minimum-phase band-limited step (nothing above about 20 kHz, -80 dB stopband) still lacks
// at the output samples after it, added through a short ring: folds go below -100 dB, with no added delay (the step
// starts at once) and no change below 20 kHz.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace helix {

// The step table for one output sample rate. Build it off the audio thread (a few ms; on a rate change only).
class BlepTable
{
public:
    static constexpr int kTaps = 64;    // the step's length, in output samples
    static constexpr int kPhase = 128;  // phases per output sample

    void build(double sampleRate);
    double rate() const { return builtRate_; }
    double cutoff() const { return fc_; }
    int length() const { return len_; }   // output samples until the step has settled (below -100 dB)
    // the step's delay at DC, in output samples (about 2.8): the area it lacks against an instant jump. A waveform's
    // ramps aren't filtered, so an oscillator adds -(slope per sample) x delay() to stay in line with its jumps:
    // without that a saw gains a DC offset that follows its pitch (2 x gain x dt x delay)
    float delay() const { return delay_; }
    // the step's value x output samples after it started (0 before, 1 once settled)
    float at(double x) const
    {
        if (x <= 0.0) return 0.0f;
        const double p = x * kPhase;
        if (p >= (double)(kTaps * kPhase)) return 1.0f;
        const int i = (int)p;
        const float f = (float)(p - i);
        return step_[(size_t)i] + (step_[(size_t)i + 1] - step_[(size_t)i]) * f;
    }
    // step(k + q / kPhase) - 1 for k = 0 .. length() - 1: what a jump q/kPhase of a sample before an output instant
    // still lacks at that instant and the ones after it
    const float* residual(int q) const { return res_.data() + (size_t)q * (size_t)kTaps; }

private:
    std::vector<float> step_, res_;
    double builtRate_ = 0, fc_ = 0;
    float delay_ = 0;
    int len_ = kTaps;
};

// One oscillator's (or one voice's summed oscillators') band-limited jumps: what each jump's band-limited step still
// lacks at the coming output samples. add() any jumps, then take() once per output sample. Fixed size, no allocation.
struct BlepRing
{
    static constexpr int kRing = 128;   // a power of two >= kTaps + the longest block that adds ahead (64)
    float acc[kRing] {};
    int pos = 0;
    bool busy = false;   // something added since the last clear(): clear() is free otherwise

    // a jump of d that happened `before` output samples (0..1) ahead of output instant `ahead` (0 = the next take())
    void add(const BlepTable& tab, float d, float before, int ahead = 0)
    {
        const float f = (before < 0.0f ? 0.0f : (before > 1.0f ? 1.0f : before)) * (float)BlepTable::kPhase;
        const int q = std::min((int)f, BlepTable::kPhase - 1);
        const float b = f - (float)q, a = 1.0f - b;   // between two phases: a rounded phase is timing jitter (noise)
        const float da = d * a, db = d * b;
        const float* r0 = tab.residual(q);
        const float* r1 = tab.residual(q + 1);
        const int n = tab.length();
        const int at = (pos + ahead) & (kRing - 1);
        // two straight runs round the end of the ring (so the compiler can vectorise them)
        const int first = n < kRing - at ? n : kRing - at;
        float* p0 = acc + at;
        for (int k = 0; k < first; ++k) p0[k] += da * r0[k] + db * r1[k];
        for (int k = first; k < n; ++k) acc[k - first] += da * r0[k] + db * r1[k];
        busy = true;
    }
    // the correction for this output sample (once a sample, after any add() for it)
    float take() { const float v = acc[pos]; acc[pos] = 0.0f; pos = (pos + 1) & (kRing - 1); return v; }
    void clear() { if (!busy) return; for (float& x : acc) x = 0.0f; pos = 0; busy = false; }
};

// A saw (2t - 1) x gain read `off` ahead of a phase ph that has just moved on by dt (the read instant `ahead` output
// samples on from the ring's next take()). Returns the naive value, its ramp held back by the step's delay (see
// delay()); if it wrapped during that step, its jump (-2 x gain) goes into the ring. A pulse is two of these, the
// second with -gain (the ramps' offsets cancel); a square is a pulse of width 0.5.
inline float blepSawAt(float ph, float off, float dt, float gain, BlepRing& ring, const BlepTable& tab, int ahead = 0)
{
    float t = ph + off;   // (phases and offsets are >= 0: truncation is floor)
    t -= (float)(int)t;
    if (t < dt) ring.add(tab, -2.0f * gain, t / dt, ahead);
    return (2.0f * t - 1.0f - 2.0f * dt * tab.delay()) * gain;
}

} // namespace helix
