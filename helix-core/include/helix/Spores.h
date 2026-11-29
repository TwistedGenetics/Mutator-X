// MUTATOR X spores mutator (ported from the MUTATOR proof: spores.js v0.1 and the engine's spProc).
//
// The target oscillator's sound (or the whole voice) bursts into a CLOUD of tiny grains (spores). The cloud keeps the
// last ~2.7 s of its input in a buffer and plays up to 32 overlapping grains from it, each with its own start point
// (Scatter = how far back), length (Size), pitch (some grains an octave / fifth up or down), direction (Reverse) and
// stereo place (Width). Each generation (on the chosen clock) the colony of spores changes: new GENES that scale the
// knobs. Styles: Cloud, Shimmer, Stutter, Scatter, Sub, Glitch (Mixed = one of them each time). DORMANT stops the
// buffer recording: the cloud keeps replaying the moment it went dormant.
//
// MUTATOR X is polyphonic, so (unlike the one-voice module) there is one cloud for the whole synth: every voice sends
// its target oscillator into it (or the cloud listens to all the voices together, Source = Whole Voice).
//
// Threads: Spores (the genes) runs on the non-real-time side; Cloud runs on the audio thread and gets the genes as a
// small Grains struct through a Handover.
#pragma once
#include "helix/Genetics.h"
#include <cstdint>
#include <vector>

namespace helix {
namespace spores {

enum Style : int { ST_MIXED = 0, ST_CLOUD, ST_SHIMMER, ST_STUTTER, ST_SCATTER, ST_SUB, ST_GLITCH, kNumStyles };
enum PitchSet : int { PS_NONE = 0, PS_OCTAVES, PS_SHIMMER, PS_FIFTHS, PS_SUB, PS_ANY };

// the genes: multipliers of the knobs, or set values
struct Genes { float ks = 1, kd = 1, kc = 1; int ps = 0; float pp = 0, rv = 0, kw = 1, jt = 0.3f; int an = 0; };
// the knobs (0..1)
struct Knobs { float size = 0.45f, density = 0.45f, scatter = 0.35f, pitch = 0.5f, width = 0.7f, reverse = 0.0f; };
// what the cloud plays with: size (s), density (grains/s), scatter (s), pitch set, pitch chance, reverse chance,
// width, timing jitter, anchored
struct Grains { float size = 0.08f, density = 15, scatter = 0.05f; int pitchSet = 0; float pitchChance = 0, reverse = 0, width = 0.7f, jitter = 0.3f; int anchor = 0; };

struct Options { int style = ST_MIXED; float pitch = 0.5f; float var = 0.5f; float wild = 0.0f; };
struct State { Genes g; int gen = 0; int lastStyle = 0; };

class Spores
{
public:
    explicit Spores(uint32_t seed = 1) : seed_(seed ? seed : 1u) { reset(); }
    void setSeed(uint32_t s) { seed_ = s ? s : 1u; }
    void reset();
    int step(const Options& o);
    bool back();
    int generation() const { return s_.gen; }
    int lastStyle() const { return s_.lastStyle; }
    State state() const { return s_; }
    void load(const State& s) { s_ = s; }
    Grains grains(const Knobs& k) const;
private:
    void push();
    uint32_t seed_;
    gen::Rng rng_{1};
    State s_;
    std::vector<State> hist_;
    int hpos_ = 0;
};

// The grain cloud (audio thread). Allocates in prepare() only.
struct CloudSettings
{
    float mix = 0.6f;
    int sync = 0;            // 0 free, else grains per beat (1/4 ... 1/32)
    bool dormant = false;
    int window = 0;          // 0 Soft (Hann), 1 Pluck, 2 Swell, 3 Flat
    float spray = 0, position = 0, scan = 0, tone = 0.5f, lofi = 0, duck = 0, feedback = 0, smooth = 0, tail = 0;
    int chord = 0;           // 0 off, Major, Minor, Sus, Penta, 7th
    bool fxPlace = false;    // Source = Whole Voice
    float bpm = 120;
    float period = 0;        // samples per cycle of the played note (pitch-synchronous grains), 0 = unknown
};

class Cloud
{
public:
    static constexpr int kLen = 131072, kMaxGrains = 32;
    void prepare(double sr);
    void clear();
    // one sample: x in, stereo cloud out; gate = a key is held, env = the amp envelope (Tail = 0 follows it)
    void process(float x, bool gate, float env, const Grains& g, const CloudSettings& s, float& outL, float& outR);
    bool ready() const { return !buf_.empty(); }
private:
    float rnd() { rs_ = rs_ * 1664525u + 1013904223u; return (float)rs_ / 4294967296.0f; }
    double sr_ = 44100;
    std::vector<float> buf_;
    std::vector<float> win_[4];
    int w_ = 0, ns_ = 0;
    bool long_ = false;
    bool on_[kMaxGrains] = {};
    double pos_[kMaxGrains] = {};
    float inc_[kMaxGrains] = {}, len_[kMaxGrains] = {}, age_[kMaxGrains] = {}, gl_[kMaxGrains] = {}, gr_[kMaxGrains] = {};
    uint8_t gw_[kMaxGrains] = {};
    float cnt_ = 0;
    uint32_t rs_ = 9973;
    float gSize_ = 0.08f, gDens_ = 15, gScat_ = 0.05f;   // gliding
    bool aset_ = true;
    int anc_ = 0;
    float fl_ = 0, fr_ = 0, tl_ = 0, tr_ = 0, hl_ = 0, hr_ = 0, fbm_ = 0, scp_ = 0, tg_ = 1, er_ = 1, dk_ = 1;
    int lc_ = 0;
    bool tf_ = false, gp_ = false;
};

} // namespace spores
} // namespace helix
