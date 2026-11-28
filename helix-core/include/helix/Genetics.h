// MUTATOR X genetic waveform engine (ported from the MUTATOR v0.9 proof, genetics.js, and extended).
//
// A waveform's DNA is its first kHarmonics harmonics: the amplitude and phase of each, read from one 2048-sample
// single cycle with an FFT.
//
//   analyse()     cycle -> DNA
//   crossover()   parent A x parent B -> child DNA, several ways (not a crossfade: genes are inherited)
//   mutate()      DNA -> the next generation, pulled back towards its ancestor by Stability
//   reconstruct() DNA -> one cycle (inverse FFT, conjugate-symmetric so the result is real, no DC)
//
// Bass protection: harmonics up to "Bass lock" keep the ancestor's level and phase exactly, so the sub and the
// fundamental never move however hard the rest mutates. Loudness: every generation is scaled back to the
// ancestor's energy (with a ceiling), so evolution doesn't jump in level. All randomness comes from a seeded
// generator: the same seed and settings give the same evolution again, on every platform.
//
// Thread rules: nothing here touches the audio thread. The Engine runs it on whichever non-audio thread calls
// Engine::collectGarbage() (the desktop timer, the MPC worker, the offline renderer after each block) and hands
// the result to the audio thread as an ordinary immutable Wavetable.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace helix {
namespace gen {

constexpr int kHarmonics = 512;     // genes per genome (a 2048-sample cycle holds up to 1023)
constexpr int kCycle = 2048;        // samples per analysed / rebuilt cycle (= kFrameSize)
constexpr int kHistory = 64;        // generations kept for Back
constexpr int kMaxCapture = 256;    // frames the evolution recorder keeps

// mulberry32: tiny, fast, and identical on every platform
struct Rng
{
    uint32_t s = 1;
    explicit Rng(uint32_t seed = 1) : s(seed ? seed : 1u) {}
    float next()
    {
        uint32_t t = (s += 0x6D2B79F5u);
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return (float)((t ^ (t >> 14)) >> 8) * (1.0f / 16777216.0f);   // [0, 1)
    }
    float range(float a, float b) { return a + (b - a) * next(); }
    int below(int n) { const int k = (int)(next() * (float)n); return k < n - 1 ? k : n - 1; }
};

struct Genome
{
    float amp[kHarmonics + 1] = {};   // [0] unused (DC is always removed)
    float ph[kHarmonics + 1] = {};    // sample = sum amp[h] * sin(2 pi h p + ph[h])
    int generation = 0;
    double energy() const;
    double energyFrom(int h0) const;  // energy of harmonics h0..kHarmonics
    // How different two genomes sound, 0..1: a 1/sqrt(h)-weighted spectral distance.
    static float distance(const Genome& a, const Genome& b);
};

// The choice lists for these live in Params.cpp (choices::genCrossover, genMutation, genParentB, genClock, genLock):
// append only, in the order of the enums below.
int lockHarmonics(int lockChoice);                        // choice -> highest protected harmonic

enum Crossover : int { XO_BLEND = 0, XO_BANDS, XO_ODDEVEN, XO_ALTERNATE, XO_RANDOM, XO_ENVELOPE, XO_PHASE, XO_DOMINANT, kNumCrossovers };
enum Mutation : int { MU_MIXED = 0, MU_DRIFT, MU_SHIFT, MU_THIN, MU_CLONE, MU_ODDEVEN, MU_STRETCH, MU_FORMANT, MU_CORRUPT,
                      MU_INVERT, MU_CLUSTER, kNumMutations };
enum ParentB : int { PB_NONE = 0, PB_OTHER_OSC, PB_TABLE_END, PB_SAW, PB_SQUARE, PB_TRIANGLE, PB_VOWEL_A, PB_VOWEL_O, PB_METAL, kNumParentB };
// Evolution clocks (MUTATOR v1 list without the CV jacks): Free, Tempo (host/own beat division), Note On (gate),
// Manual, Note Off, New note (pitch change while held), LFO (LFO 1 cycle), Perf step, Perf loop, Random (Rate on average)
enum Clock : int { CK_FREE = 0, CK_TEMPO, CK_NOTE, CK_MANUAL, CK_NOTE_OFF, CK_NEW_NOTE, CK_LFO, CK_PERF_STEP, CK_PERF_LOOP,
                   CK_RANDOM, kNumClocks };
// Every: only each Nth clock event breeds (index into this list)
constexpr int kNumEvery = 10;
constexpr int kEvery[kNumEvery] = {1, 2, 3, 4, 6, 8, 12, 16, 24, 32};

// MUTATIONS (global): how hard every mutator works. Normal = as set; Mid / Crazy scale each mutator up.
struct Intensity { float d, s, c, r, m; int l; float q, w; };   // size, stability, chop, return, smooth, max lock, speed, wild
inline Intensity intensity(int level)
{
    switch (level)
    {
        case 1:  return {1.8f, 0.45f, 1.8f, 0.45f, 0.6f, 2, 2.0f, 0.25f};
        case 2:  return {3.0f, 0.08f, 3.0f, 0.1f, 0.25f, 0, 4.0f, 0.7f};
        default: return {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 99, 1.0f, 0.0f};
    }
}

// ---- the operations ----
void analyse(const float* cycle, Genome& out);                       // cycle: kCycle samples
void reconstruct(const Genome& g, float* cycle, int maxHarmonic = kHarmonics);
void builtinParent(int parentB, Genome& out);                        // the synthetic parents (Saw ... Metal)
// amount: how much of B (0..1); split: harmonic where Bands switches parent (also the group size for Alternate)
void crossover(const Genome& a, const Genome& b, int mode, float amount, int split, Rng& rng, Genome& out);

struct MutateOptions
{
    float depth = 0.4f;       // 0..1
    int type = MU_MIXED;
    float stability = 0.35f;  // 0..1: pull towards the ancestor each generation
    int lock = 1;             // harmonics 1..lock copy the ancestor exactly
    float wild = 0.0f;        // chance of a wild move per generation (Mutations Mid .25, Crazy .7)
};
// One generation. Returns the mutation type actually applied (Mixed picks one at random).
int mutate(const Genome& cur, const Genome& ancestor, const MutateOptions& o, Rng& rng, Genome& out);
// Keeps a genome finite, bounded and as loud as the ancestor (locked harmonics untouched).
void sanitise(Genome& g, const Genome& ancestor, int lock);

// ---- the organism: ancestor, current generation, history, seed ----
class Organism
{
public:
    explicit Organism(uint32_t seed = 1) { setSeed(seed); }
    void setSeed(uint32_t seed) { seed_ = seed ? seed : 1u; }
    uint32_t seed() const { return seed_; }

    // New parents. keepEvolution = false restarts at generation 0 from them.
    void setAncestor(const Genome& g, bool keepEvolution);
    void reset();                                 // back to generation 0 (same seed: the same evolution again)
    int step(const MutateOptions& o);             // one generation forward (replays history after Back); returns type
    bool back();                                  // one generation back through history
    // Restore an exact state (frozen preset recall).
    void restore(const Genome& ancestor, const Genome& current, uint32_t rngState);

    const Genome& ancestor() const { return anc_; }
    const Genome& current() const { return cur_; }
    int generation() const { return cur_.generation; }
    float lastDistance() const { return lastDist_; }    // how far the last step moved, 0..1
    float drift() const { return Genome::distance(cur_, anc_); }
    int lastType() const { return lastType_; }
    uint32_t rngState() const { return rng_.s; }

private:
    void pushHistory();
    uint32_t seed_ = 1;
    Rng rng_{1};
    Genome anc_, cur_;
    std::vector<Genome> hist_;      // up to kHistory (allocated off the audio thread)
    int hpos_ = 0;
    float lastDist_ = 0.0f;
    int lastType_ = 0;
};

} // namespace gen
} // namespace helix
