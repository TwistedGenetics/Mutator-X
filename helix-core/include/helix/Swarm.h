// MUTATOR X swarm mutator (ported from the MUTATOR proof, swarm.js v0.1 and the engine's swProc).
//
// After the cluster ideas of the Forge TME Vhikk X (MUTATOR wrote it from scratch; so does this): the target
// oscillator becomes a SWARM of 2-8 oscillators that modulate each other. Each voice plays a blend of a sine and the
// target's own wave (Wave), at its own pitch, level and stereo place, modulated by another voice of the swarm (its
// source). WARP left of centre = phase modulation between the voices (glassy, metallic), right of centre =
// exponential FM (growling, unstable). SPAN (bipolar) = how far the voices spread in pitch (right of centre also
// spreads them in stereo). SCALE = Free or the voices land on Major / Minor / Penta / Octaves + 5ths. CHAOS = each
// voice also modulates itself and drifts; RING = ring modulation by the source voice.
// Each generation (on the chosen clock) the swarm gets new GENES, chosen by the Style: per-voice pitch offsets, wave
// offsets, levels, pan and who modulates whom. The audio thread glides every voice to its new place.
#pragma once
#include "helix/Genetics.h"
#include <cstdint>
#include <vector>

namespace helix {
namespace swarm {

constexpr int kMaxVoices = 8;
constexpr int kNumVoiceChoices = 5;
constexpr int kVoices[kNumVoiceChoices] = {2, 3, 4, 6, 8};
enum Style : int { ST_MIXED = 0, ST_CLUSTER, ST_CHORD, ST_HARMONIC, ST_BELL, ST_CHAOS, ST_DRONE, kNumStyles };
enum Scale : int { SC_FREE = 0, SC_MAJOR, SC_MINOR, SC_PENTA, SC_OCT5, kNumScales };

// What the audio thread plays (and glides between): per voice the pitch ratio, level, pan, wave blend, source voice
struct Voices
{
    float ratio[kMaxVoices] = {1, 1, 1, 1, 1, 1, 1, 1};
    float level[kMaxVoices] = {};
    float pan[kMaxVoices] = {};
    float wave[kMaxVoices] = {};
    int8_t src[kMaxVoices] = {1, 2, 3, 4, 5, 6, 7, 0};
};

struct Genes
{
    int style = 0;
    float o[kMaxVoices] = {}, h[kMaxVoices] = {}, w[kMaxVoices] = {}, l[kMaxVoices] = {}, p[kMaxVoices] = {};
    int8_t s[kMaxVoices] = {};
};

struct Options { int style = ST_MIXED; float var = 0.5f; float wild = 0.0f; };
// the knobs that turn genes into voices
struct Knobs { int voices = 4; float span = 0.75f; int scale = SC_FREE; float wave = 0.3f; };

struct State { Genes g; int gen = 0; int lastStyle = 0; };

class Swarm
{
public:
    explicit Swarm(uint32_t seed = 1) : seed_(seed ? seed : 1u) { reset(); }
    void setSeed(uint32_t s) { seed_ = s ? s : 1u; }
    void reset();                       // generation 0: an even spread (already a cluster)
    int step(const Options& o);
    bool back();
    int generation() const { return s_.gen; }
    int lastStyle() const { return s_.lastStyle; }
    State state() const { return s_; }
    void load(const State& s) { s_ = s; }
    Voices voices(const Knobs& k) const;
private:
    static Genes zero();
    void push();
    uint32_t seed_;
    gen::Rng rng_{1};
    State s_;
    std::vector<State> hist_;
    int hpos_ = 0;
};

} // namespace swarm
} // namespace helix
