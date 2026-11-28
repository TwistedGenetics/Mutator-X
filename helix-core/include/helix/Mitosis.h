// MUTATOR X mitosis mutator (ported from the MUTATOR proof, mitosis.js v0.1).
//
// The target oscillator's voice becomes a colony of up to 8 CELLS: copies of it, each with its own detune
// (semitones), stereo position and level. Each generation (on the chosen clock) the colony changes: cells divide
// (1 -> 2 -> 4 -> 8), drift apart in pitch and space, pulse between one and many, or scatter. Merge pulls them back
// to one centred cell. The audio thread glides every cell to its new place (Glide), so the change breathes.
//
// Threads: Cells runs on the non-real-time side (Engine::collectGarbage); the audio thread only sees a Colony
// (24 floats) handed over through a triple buffer, and plays the cells as the oscillator's lanes (in place of
// unison).
#pragma once
#include "helix/Genetics.h"
#include <cstdint>
#include <vector>

namespace helix {
namespace mitosis {

constexpr int kMaxCells = 8;
constexpr int kNumCellChoices = 3;
constexpr int kCells[kNumCellChoices] = {2, 4, 8};
enum Style : int { ST_MIXED = 0, ST_DIVIDE, ST_DRIFT, ST_PULSE, ST_SCATTER, kNumStyles };

// What the audio thread plays: each cell's detune (semitones), pan (-1..1) and level (0 / 1, glided)
struct Colony
{
    float det[kMaxCells] = {};
    float pan[kMaxCells] = {};
    float lvl[kMaxCells] = {1.0f, 0, 0, 0, 0, 0, 0, 0};
};

struct Options
{
    int max = 8;            // cells at most (2 / 4 / 8)
    float spread = 0.3f;    // semitones of drift
    float width = 0.7f;     // 0..1 stereo
    float merge = 0.2f;     // 0..1 pull back to one centred cell
    int style = ST_MIXED;
    bool oct = false;       // a cell may jump an octave
    float wild = 0.0f;      // Mutations Mid / Crazy: the colony flies apart
};
// Spread knob 0..1 -> semitones (MUTATOR: .05 + v^2 * 1.95)
inline float spreadSemis(float v) { return 0.05f + v * v * 1.95f; }

struct State { int n = 1; float det[kMaxCells] = {}, pan[kMaxCells] = {}; int gen = 0; bool up = true; };

class Cells
{
public:
    explicit Cells(uint32_t seed = 1) : seed_(seed ? seed : 1u) { reset(); }
    void setSeed(uint32_t s) { seed_ = s ? s : 1u; }
    uint32_t seed() const { return seed_; }
    void reset();                       // one centred cell (same seed: the same colony again)
    int step(const Options& o);         // one generation (replays history after Back); returns the style used
    bool back();
    int generation() const { return s_.gen; }
    int cells() const { return s_.n; }
    int lastStyle() const { return lastStyle_; }
    State state() const { return s_; }
    void load(const State& s) { s_ = s; }
    Colony colony() const;
private:
    void divide(float spread, float width);
    void merge() { s_.n = s_.n > 1 ? s_.n >> 1 : 1; }
    void push();
    uint32_t seed_;
    gen::Rng rng_{1};
    State s_;
    int lastStyle_ = 0;
    std::vector<State> hist_;
    int hpos_ = 0;
};

} // namespace mitosis
} // namespace helix
