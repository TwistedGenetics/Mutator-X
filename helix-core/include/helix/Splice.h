// MUTATOR X splice mutator (ported from the MUTATOR v1 proof, splice.js).
//
// The target oscillator's single cycle is cut into N slices (2-32). A pattern says, for each slice of the output,
// which source slice it plays and how: normal, reversed, dropped (silent), inverted, half speed or double speed.
// Each "generation" (on the chosen clock, like Genetic) the pattern mutates a little; Return pulls slices back to
// straight. Playback is phase maths inside the oscillator's table read (SplicePattern::read): no buffers, no FFT.
//
// Threads: Splicer runs on the non-real-time side (Engine::collectGarbage); the audio thread only ever sees
// SplicePattern, a small plain struct handed over through a triple buffer.
#pragma once
#include "helix/Genetics.h"
#include <cmath>
#include <cstdint>
#include <vector>

namespace helix {
namespace splice {

constexpr int kMaxSlices = 32;
constexpr int kNumSliceChoices = 5;
constexpr int kSlices[kNumSliceChoices] = {2, 4, 8, 16, 32};
enum Style : int { ST_MIXED = 0, ST_SHUFFLE, ST_REVERSE, ST_STUTTER, ST_GATE, ST_INVERT, ST_SPEED, kNumStyles };
enum Op : int8_t { OP_NORMAL = 0, OP_REVERSE, OP_DROP, OP_INVERT, OP_HALF, OP_DOUBLE };

// What the audio thread plays. A straight pattern is exactly the plain wave.
struct Pattern
{
    int n = 8;
    int8_t src[kMaxSlices] = {};
    int8_t op[kMaxSlices] = {};
    uint8_t fadeIn[kMaxSlices] = {}, fadeOut[kMaxSlices] = {};   // 1 where the slice doesn't join its neighbour
    bool hasDouble = false;                                       // a x2 slice: read one mip level duller

    // Output phase p (0..1) -> sample, through read(q) (the plain table read). sm = edge smoothing 0..1.
    template <typename F>
    inline float play(float p, float sm, F&& read) const
    {
        const float x = p * (float)n;
        int k = (int)x;
        if (k > n - 1) k = n - 1;
        if (k < 0) k = 0;
        const float t = x - (float)k;
        const int o = op[k];
        if (o == OP_DROP) return 0.0f;
        float u = o == OP_REVERSE ? 1.0f - t : o == OP_HALF ? t * 0.5f : o == OP_DOUBLE ? std::fmod(2.0f * t, 1.0f) : t;
        float q = ((float)src[k] + u) / (float)n;
        q -= (float)(int)q;
        float y = read(q);
        if (o == OP_INVERT) y = -y;
        if (sm > 0.0f)
        {
            const float w = sm * 0.5f;
            float g = 1.0f;
            if (fadeIn[k] && t < w) g = t / w;
            if (fadeOut[k] && 1.0f - t < w) g = std::min(g, (1.0f - t) / w);
            if (g < 1.0f) y *= g * g * (3.0f - 2.0f * g);
        }
        return y;
    }
    bool straight() const { for (int k = 0; k < n; ++k) if (src[k] != k || op[k] != 0) return false; return true; }
};

struct Options
{
    float chop = 0.3f;     // how many slices change per generation (0..2.5)
    int style = ST_MIXED;
    float ret = 0.3f;      // Return: chance an altered slice goes back to straight
    bool lock1 = false;    // slice 1 never changes (keeps the attack of the cycle)
    float wild = 0.0f;     // Mutations Mid / Crazy: whole-pattern moves
};

struct State { int8_t src[kMaxSlices]; int8_t op[kMaxSlices]; int gen = 0; };

class Splicer
{
public:
    explicit Splicer(uint32_t seed = 1) : seed_(seed ? seed : 1u) { reset(); }
    void setSeed(uint32_t s) { seed_ = s ? s : 1u; }
    uint32_t seed() const { return seed_; }
    void setSlices(int n);              // resets when the count changes
    int slices() const { return n_; }
    void reset();                       // back to straight (same seed: same pattern sequence again)
    int step(const Options& o);         // one generation (replays history after Back); returns the style used
    bool back();
    int generation() const { return gen_; }
    int changed() const;                // slices that aren't straight
    int lastStyle() const { return lastStyle_; }
    State state() const;
    void load(const State& s);          // Replay: put a recorded pattern back
    Pattern pattern() const;            // with fades where neighbours don't join
private:
    bool straight(int k) const { return src_[k] == k && op_[k] == 0; }
    void push();
    uint32_t seed_;
    gen::Rng rng_{1};
    int n_ = 8, gen_ = 0, lastStyle_ = 0;
    int8_t src_[kMaxSlices] = {}, op_[kMaxSlices] = {};
    std::vector<State> hist_;
    int hpos_ = 0;
};

} // namespace splice
} // namespace helix
