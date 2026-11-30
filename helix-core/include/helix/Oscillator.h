// Wavetable oscillator with up to 7 unison lanes and two warp slots (one per voice per oscillator).
//
// Signal per lane and sample:
//   phase -> + FM (from the other oscillator, the sub or the noise) -> phase warp 1 -> phase warp 2
//         -> table read (frame morph x linear interpolation x mip crossfade)
//         -> output warps (AM, RM, bit reduction, sync / formant windows)
// The mip level is chosen per block from the lane's frequency times the warp "speed-up", so phase warps that
// squeeze the cycle (PWM, sync, formant, bend) still read a band-limited level.
#pragma once
#include "helix/Config.h"
#include "helix/Math.h"
#include "helix/TableRead.h"
#include "helix/Halfband.h"
#include "helix/Blep.h"
#include "helix/Splice.h"
#include "helix/Mitosis.h"
#include "helix/Swarm.h"

namespace helix {

enum class Warp : int
{
    Off = 0, BendPlus, BendMinus, Asym, Pwm, Mirror, Sync, Formant, FmOther, FmSub, FmNoise, Am, Rm, Quantize, BitRed,
    Scrunch, Fold, Mutate,   // MUTATOR X 0.1.0, from the MUTATOR module
    Count
};

struct OscBlock   // control-rate values for one block
{
    float freqHz = 440.0f;
    float pos0 = 0.0f, pos1 = 0.0f;        // wavetable position at block start / end (ramped)
    float level0 = 1.0f, level1 = 1.0f;    // ramped
    float pan = 0.0f;
    Warp warp[2] = {Warp::Off, Warp::Off};
    float warpAmt0[2] = {0, 0}, warpAmt1[2] = {0, 0};   // ramped
    int unison = 1;
    float detune = 0.0f, blend = 0.75f, spread = 0.5f;
    bool crossfade = true;
    bool oversample = false;              // 2x with a half-band decimator (Quality: High)
};

// Per-sample modulation inputs (may be null when not used).
struct OscModInputs
{
    const float* other = nullptr;   // the other oscillator's mono output
    const float* sub = nullptr;
    const float* noise = nullptr;
    // Modulation oscillator (-1..1 per sample): phase modulation (pmAmt 0..1 = up to +-1 cycle) and
    // wavetable position modulation (posAmt 0..1 = up to +-half the table).
    const float* pm = nullptr;
    float pmAmt = 0.0f;
    const float* posMod = nullptr;
    float posAmt = 0.0f;
    // SPLICE mutator (MUTATOR X 0.2.0): the cycle read through a slice pattern, crossfading from the previous
    // pattern (xf0 -> xf1 over the block), smoothed slice edges, dry/wet mix.
    const splice::Pattern* splice = nullptr;
    const splice::Pattern* splicePrev = nullptr;
    float spliceXf0 = 1.0f, spliceXf1 = 1.0f, spliceSmooth = 0.3f, spliceMix = 1.0f;
    // MITOSIS mutator (MUTATOR X 0.3.0): the lanes become the colony's cells (in place of unison)
    const mitosis::Colony* cells = nullptr;
    // SWARM mutator (MUTATOR X 0.4.0): the oscillator becomes 2-8 cross-modulating voices, blended in by swarmMix
    const swarm::Voices* swarm = nullptr;
    float swarmWarp = 0.0f;    // -1 phase mod ... 0 ... +1 exponential FM between the voices
    float swarmChaos = 0.0f, swarmRing = 0.0f, swarmMix = 0.0f;
};

constexpr int kMaxLanes = mitosis::kMaxCells;   // 8: unison uses up to kMaxUnison of them

class WtOscillator
{
public:
    void setSampleRate(float sr) { invSr_ = 1.0f / sr; }
    // phase: start phase 0..1, randomAmt: 0..1 random offset per lane
    // colony: the Mitosis cells start spread round the cycle (as on the module), not on top of each other
    void start(float phase, float randomAmt, Rng& rng, bool colony = false)
    {
        for (int i = 0; i < kMaxUnison; ++i) phase_[i] = wrap01(phase + randomAmt * rng.uni());
        // the 8th lane (Mitosis only) takes no draw from rng, so unison patches start exactly as before
        phase_[kMaxLanes - 1] = wrap01(phase + randomAmt * wrap01(phase_[3] * 7.31f));
        if (colony) for (int i = 1; i < kMaxLanes; ++i) phase_[i] = wrap01(phase_[i] + 0.137f * (float)i);
        // swarm voices: every note starts the same (as on the module)
        for (int k = 0; k < swarm::kMaxVoices; ++k) { swPh_[k] = std::fmod(k * 0.137, 1.0); swY_[k] = 0.0f; swDp_[k] = std::fmod(k * 0.29f, 1.0f); }
        decL_.reset(); decR_.reset();
    }

    // Renders n samples: adds into l / r (stereo, panned) and writes the mono sum into mono (overwrites).
    void render(const Wavetable* wt, const OscBlock& b, const OscModInputs& mod, float* l, float* r, float* mono, int n);

    // Phase warps (exposed for tests). a: amount 0..1.
    static float warpPhase(Warp w, float p, float a, float modSample);
    static float warpSpeed(Warp w, float a);   // how much a warp raises the highest frequency read
    // Largest amount for warp w that keeps speed * otherSpeed * inc below 0.45 (so a squeezed cycle never
    // folds over Nyquist). Returns 1 when any amount is fine.
    static float maxWarpAmount(Warp w, float otherSpeed, float inc);

private:
    void configureLanes(const OscBlock& b, const mitosis::Colony* cells);
    void renderPlain(const Wavetable* wt, const OscBlock& b, const OscModInputs& mod, float* l, float* r, float* mono, int n);
    void renderSwarm(const Wavetable* wt, const OscBlock& b, const OscModInputs& mod, float* l, float* r, float* mono, int n);
    double swPh_[swarm::kMaxVoices] = {};
    float swY_[swarm::kMaxVoices] = {}, swDp_[swarm::kMaxVoices] = {};

    float invSr_ = 1.0f / 44100.0f;
    float phase_[kMaxLanes] = {};
    float ratio_[kMaxLanes] = {};
    float gainL_[kMaxLanes] = {}, gainR_[kMaxLanes] = {}, gainM_[kMaxLanes] = {};
    int lanes_ = 1;
    HalfbandDecimator decL_, decR_;
};

// Sub oscillator: sine / triangle / square / saw. The square's and saw's jumps are band-limited steps (Blep.h; they
// were a 2-point polyBLEP, whose leftovers folded back about 44 dB down on a high note); the triangle integrates the
// band-limited square. Without a table (setBlep) the edges are naive.
class SubOscillator
{
public:
    void setSampleRate(float sr) { invSr_ = 1.0f / sr; }
    void setBlep(const BlepTable* t) { blep_ = t; }
    void start(float phase) { phase_ = wrap01(phase); ring_.clear(); }
    void render(int shape, float freqHz, float level, float* out, int n);
    void silence() { ring_.clear(); }   // (not rendered: no half-finished step left for later)
private:
    float invSr_ = 1.0f / 44100.0f;
    float phase_ = 0.0f;
    float triState_ = 0.0f;
    const BlepTable* blep_ = nullptr;
    BlepRing ring_;
};

// Noise and texture source: plays shared, pre-generated loops (white, pink, brown, vinyl, tape hiss, crackle).
class NoiseSource
{
public:
    static constexpr int kNumTypes = 6;
    static constexpr int kLoopRate = 44100;
    static constexpr int kLoopLen = 3 * kLoopRate;
    // Builds the shared loops (non-real-time; call once before audio, e.g. from Engine's constructor).
    static void buildSharedLoops();

    void setSampleRate(float sr) { rateScale_ = (float)kLoopRate / sr; }
    // Loops start at a random point (every note sounds a little different); one-shots start at the top.
    void start(Rng& rng, bool loop) { pos_ = loop ? (double)(rng.next() % (uint32_t)kLoopLen) : 0.0; done_ = false; }
    // pitchRatio: 1 = original speed. loop = false plays once from the start position to the end.
    void render(int type, float pitchRatio, bool loop, float level, float* out, int n);
private:
    double pos_ = 0.0;
    float rateScale_ = 1.0f;
    bool done_ = false;
};

} // namespace helix
