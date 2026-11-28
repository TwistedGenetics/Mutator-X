// MUTATOR X: the MUTATOR module's own Motion effects that HELIX's library didn't have (ported from MUTATOR v0.9
// fx.js, MutMotion). Its other Motion types already exist in the library (Tape Echo, Ensemble, Flanger, Barber-pole)
// and its Space reverb is the library's Super-Massive (same Horizon code).
//
//   Reverse Echo   two crossfaded readers sweep backwards through a Time-long window, darkened, fed back
//   Pitch Spiral   every repeat is pitch-shifted (Mod picks the interval, -12 .. +12), so echoes climb or fall
//   Tape Stop      at each slice (Time) it may lock onto the last slice and repeat it (Feedback = chance),
//                  slowing down like a stopping tape while it repeats (Mod = how fast)
//   Grain Cloud    six grains from the last Time window, random length and pan, pitch spread by Mod,
//                  density by Feedback
// Knobs (0..1): A Time (10 ms .. 2.7 s, or a note division with Sync), B Feedback, C Tone, D Mod, E Width, F Sync.
// No allocation after prepare(); the output is the wet signal alone (the library slot mixes it).
#pragma once
#include <string>
#include <vector>

namespace helix {

class MutatorMotion
{
public:
    enum Type : int { ReverseEcho = 0, PitchSpiral, TapeStop, GrainCloud, kNumTypes };
    void prepare(double sampleRate);
    void reset();
    void process(float* l, float* r, int n, int type, const float* knobs, double bpm);

    static const char* typeName(int t);
    static std::string knobName(int t, int k);
    static std::string knobText(int t, int k, float v, const float* knobs, double bpm);
    static float knobDefault(int t, int k);

private:
    struct PShift   // two-tap rotating-delay pitch shifter, ~45 ms window
    {
        std::vector<float> b;
        int w = 0;
        float p = 0.0f;
        void init() { b.assign(4096, 0.0f); w = 0; p = 0.0f; }
        float run(float x, float ratio);
    };
    float rd(const std::vector<float>& buf, float d) const;
    float rand01();
    float timeSamples(const float* k, double bpm) const;

    double sr_ = 44100.0;
    static constexpr int kN = 131072;   // ~2.7 s at 48 kHz
    std::vector<float> bl_, br_;
    int w_ = 0;
    long long t_ = 0;
    float lp_[2] = {0, 0};
    PShift psL_, psR_;
    // tape stop
    int seg_ = 0;
    bool rep_ = false;
    float rs_ = 0, rr_ = 1, rpos_ = 0;
    // grains
    struct Grain { float p = 0, len = 1, pos = 1, rate = 1, pan = 0.5f; };
    Grain g_[6];
    unsigned rnd_ = 12345u;
    int type_ = -1;
};

} // namespace helix
