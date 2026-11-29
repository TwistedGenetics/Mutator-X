// MUTATOR X virus mutator: MUTATOR's VIRUS v2 SPECTRAL INFECTION (ported from virus.js and the engine's vsUpdate).
//
// The target oscillator's cycle (HOST DNA) and the virus (VIRUS DNA: the other oscillator, or a built-in spectrum:
// Hollow, Bell, Vocal, Glass, Growl, Random) are analysed into 64 harmonics. A per-harmonic INFECTION MASK
// (infection level x protected regions, fundamental and low harmonics kept, x up to 3 moving resonant CLUSTERS x
// Spread, smoothed across neighbouring harmonics) moves the chosen harmonics from the host towards what the MODE makes
// of them. Phases stay the host's unless Coherence is lowered. The result is limited per harmonic, damped at the top
// and level-matched to the host. At zero infection it is simply the host.
//
// Each generation (on the chosen clock; by default every key press) the virus catches a new CASE: a set of offsets
// (cluster positions, vowel, pulse pattern, the Random DNA's seed) as far as Variation allows. The infection then runs
// its COURSE: Each Note = it spreads (Incubation) to its peak and the target recovers (Recovery, or never), Steady =
// it sits at full infection, Waves = it rises and falls at Pace, Relapse = it comes back, weaker each time.
//
// In MUTATOR X the infection works on the target slot's wavetable on the non-real-time side (like Genetic, and after
// it: a Genetic organism can be infected), updated about 30 times a second and crossfaded in.
#pragma once
#include "helix/Genetics.h"
#include <cmath>
#include <cstdint>
#include <vector>

namespace helix {
namespace virus {

constexpr int kH = 64;           // harmonics the infection works on
enum Mode : int { MD_SYMBIOTIC = 0, MD_PARASITIC, MD_FORMANT, MD_RESONANT, MD_SUBHARMONIC, MD_MAGNETIC, MD_DORMANT,
                  MD_PULSE, MD_PHASE, MD_ADAPTIVE, MD_DECAYING, MD_AGGRESSIVE, kNumModes };
enum Dna : int { DNA_OTHER = 0, DNA_HOLLOW, DNA_BELL, DNA_VOCAL, DNA_GLASS, DNA_GROWL, DNA_RANDOM, kNumDna };
enum Course : int { CO_EACH_NOTE = 0, CO_STEADY, CO_WAVES, CO_RELAPSE };

// Incubation / Recovery knobs (0..1) -> seconds (MUTATOR's virInc / virRec); Recovery >= 30 s = never
inline float incubationSeconds(float v) { return 0.01f * std::pow(400.0f, v); }
inline float recoverySeconds(float v) { return v >= 0.98f ? 30.0f : 0.05f * std::pow(160.0f, v / 0.98f); }

// One case of the virus: 11 offsets 0..1 (0.5 = no change)
struct Case { float c[11] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f}; };
struct State { Case cs; int gen = 0; int mode = 0; };

class Virus
{
public:
    explicit Virus(uint32_t seed = 1) : seed_(seed ? seed : 1u) { reset(); }
    void setSeed(uint32_t s) { seed_ = s ? s : 1u; }
    void reset();
    void step(int mode, float variation, float wild);   // a new case
    bool back();
    int generation() const { return s_.gen; }
    int lastMode() const { return s_.mode; }
    const Case& current() const { return s_.cs; }
    State state() const { return s_; }
    void load(const State& s) { s_ = s; }
private:
    void push();
    uint32_t seed_;
    gen::Rng rng_{1};
    State s_;
    std::vector<State> hist_;
    int hpos_ = 0;
};

struct Settings
{
    int mode = MD_SYMBIOTIC, dna = DNA_VOCAL;
    float pos = 0.45f, width = 0.4f, res = 0.5f, motion = 0.35f, protect = 0.8f, smooth = 0.75f, damp = 0.5f,
          spread = 0.3f, coherence = 0.9f, memory = 0.05f, mix = 1.0f, incubation = 0.3f;
    float bpm = 120.0f;
    float noteHz = 130.0f;      // the target's pitch (Formant, Adaptive)
};

// The spectral infection (non-real-time). update() takes the host's and the virus's harmonics (1..64, [0] unused)
// and gives the infected ones; sub[] = the Subharmonic mode's half-harmonics (odd k = k / 2 of the host's
// fundamental, 1..15), all zero in the other modes.
class Infection
{
public:
    Infection();
    void noteOn(const Case& cs);                 // a key press: the note clock, cluster motion, the Random DNA restart
    void update(const float* hostA, const float* hostP, const float* virA, const float* virP, float infection,
                const Case& cs, const Settings& s, float dt, float* outA, float* outP, float* sub);
    static void builtinDna(int dna, float* A);   // Hollow ... Growl (1..64); Random is per note (randomDna)
    const float* randomDna() const { return rnd_; }
    void reset();
private:
    float lh_[kH + 2] = {}, cl_[4] = {}, cc_[3] = {}, dm_[kH + 2] = {}, dust_[kH + 2] = {}, dtg_[kH + 2] = {},
          rnd_[kH + 2] = {}, prev_[kH + 2] = {}, cur_[kH + 2] = {}, cph_[kH + 2] = {}, ea_[kH + 2] = {},
          eb_[kH + 2] = {}, tmp_[kH + 2] = {}, M_[kH + 2] = {}, G_[kH + 2] = {}, dist_[kH + 2] = {},
          X_[kH + 2] = {}, XP_[kH + 2] = {}, A_[kH + 2] = {};
    float g_ = 1.0f, nt_ = 0.0f, pu_ = 0.0f, dk_ = 0.0f;
    uint32_t rs_ = 4242;
    bool fresh_ = true;
};

} // namespace virus
} // namespace helix
