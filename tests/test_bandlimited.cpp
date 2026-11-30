// Band-limited oscillators: a held high C (MIDI 84, 1046.5 Hz) with everything that moves turned down; the loudest
// folded harmonic (harmonics 20..60, wherever they fold to below 20 kHz, Goertzel over a Blackman window) against the
// fundamental, in dBc, at 48 kHz and 44.1 kHz. The same measurement as Paula's Revenge's testAuditBandLimited.
// Covers the sub oscillator (square / saw / triangle), the character oscillators (Hoover, Dread Bass, Rollers modes,
// knobs at rest) and, for scale, the wavetable oscillator's saw frame (mip-mapped) and a 2-point polyBLEP saw.
#include "TestUtil.h"
#include "helix/CharOsc.h"
#include "helix/Engine.h"
#include "helix/Oscillator.h"
#include "helix/WavetableGen.h"
#include "../helix-core/third_party/charosc/hoover_dsp.h"   // (the Hoover modes with their chorus and drift off)
#include "../helix-core/third_party/charosc/rollers.h"      // (the Rollers modes with their drift off)
#include <algorithm>
#include <vector>

using namespace helix;

static double level(const std::vector<float>& x, double f, double rate)
{
    const size_t n = x.size();
    const double w = 2.0 * 3.14159265358979 * f / rate, c = 2.0 * std::cos(w);
    double s1 = 0, s2 = 0, wsum = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double a = 2.0 * 3.14159265358979 * (double)i / (double)(n - 1);
        const double win = 0.42 - 0.5 * std::cos(a) + 0.08 * std::cos(2 * a);
        wsum += win;
        const double s0 = x[i] * win + c * s1 - s2; s2 = s1; s1 = s0;
    }
    return std::sqrt(std::max(0.0, s1 * s1 + s2 * s2 - c * s1 * s2)) * 2.0 / wsum;
}

// the fundamental near f (the engines' own tuning may differ a little), then the loudest fold against it.
// cents2: a second oscillator that far above the first (a built-in detune): its harmonics and folds count too.
static double worstFold(const std::vector<float>& x, double f0, double rate, double* fFound = nullptr, double cents2 = 0)
{
    double fund = 0, f = f0;
    for (double g = f0 * 0.985; g <= f0 * 1.015; g += 0.25) { const double l = level(x, g, rate); if (l > fund) { fund = l; f = g; } }
    if (fFound) *fFound = f;
    std::vector<double> fs { f };
    if (cents2 != 0) fs = { f * std::pow(2.0, -cents2 / 2400.0), f * std::pow(2.0, cents2 / 2400.0) };
    double worst = 0;
    for (double fi : fs)
        for (int k = 20; k <= 60; ++k)
        {
            double a = std::fmod(k * fi, rate); if (a > rate * 0.5) a = rate - a;   // where harmonic k folds to
            if (a < 30 || a > 20000) continue;
            bool onHarmonic = false;   // on a harmonic: can't tell
            for (double fj : fs) { const double h = a / fj; if (std::fabs(h - std::round(h)) * fj < 40) onHarmonic = true; }
            if (!onHarmonic) worst = std::max(worst, level(x, a, rate));
        }
    return 20.0 * std::log10(worst / std::max(fund, 1e-12) + 1e-12);
}

static const int kSkip = 48000, kLen = 1 << 15;   // (1 s in: pitch dips and attacks long settled)
static const double kF0 = 440.0 * std::pow(2.0, (84 - 69) / 12.0);

int main()
{
    for (const double sr : { 48000.0, 44100.0 })
    {
        std::printf("== %.1f kHz, high C (%.1f Hz): loudest folded harmonic\n", sr / 1000.0, kF0);
        BlepTable tab; tab.build(sr);   // (what the engine gives its voices)
        // the sub oscillator, played at the note itself
        static const char* const subNames[4] = { "sine", "triangle", "square", "saw" };
        for (int shape = 1; shape <= 3; ++shape)
        {
            SubOscillator s; s.setSampleRate((float)sr); s.setBlep(&tab); s.start(0.0f);
            std::vector<float> all((size_t)(kSkip + kLen));
            for (int i = 0; i < (int)all.size(); i += 256) s.render(shape, (float)kF0, 0.5f, all.data() + i, std::min(256, (int)all.size() - i));
            const std::vector<float> x(all.begin() + kSkip, all.end());
            const double db = worstFold(x, kF0, sr);
            double dc = 0; for (float v : x) dc += v; dc /= (double)x.size();
            std::printf("  SUB %-9s %7.1f dBc  (DC %.5f)\n", subNames[shape], db, dc);
            if (shape > 1) CHECK(std::fabs(dc) < 1e-3, "sub %s has DC %.4f (a ramp out of line with its jumps)", subNames[shape], dc);
            CHECK(db < -90.0, "sub %s folds at %.1f dBc at %.0f Hz", subNames[shape], db, sr);
        }
        // the character oscillators: every mode, knobs at rest (no detune / PWM / drive / sub / pitch envelope)
        static const char* const coNames[kNumCharTypes] = { "", "HOOVER", "MENTASM", "HOOVER REESE", "RAVE", "DREAD", "DONK",
                                                            "GROWL", "DREAD HOOVER", "ROLL SUB", "ROLL REESE", "ROLL SUB+REESE", "ROLL HOOVER" };
        auto charOsc = [&](int type, const BlepTable* t, double* fOut, double* rmsOut, float note = 84.0f, double* dcOut = nullptr)
        {
            CharOsc co; co.prepare((float)sr); co.setBlep(t); co.start(true);
            CharKnobs k; k.timbre = 0; k.character = 0; k.drive = 0; k.sub = 0; k.env = 0; k.time = 0;
            if (charFamily(type) == 1 && type != kCharDreadHoover) k.timbre = 1.0f;   // (DREAD / DONK: TIMBRE is the filter: open; HOOVER: PWM, none)
            std::vector<float> all((size_t)(kSkip + kLen));
            if (charFamily(type) == 0)
            {
                // CharOsc runs the Hoover unit with a fixed chorus and drift, whose wobble hides the folds: the engine
                // itself, at rest (same members, same phases, same output path)
                co.render(type, note, k, all.data(), 1);   // (sets the engine's rate for this thread)
                static hoover::Engine hv;
                hv.reset();
                hv.blep = t;
                hv.params.mode = type - kCharHoover;
                hv.params.detune = 0; hv.params.pwm = 0.5f; hv.params.chorus = 0; hv.params.drift = 0;
                hv.params.sub = 0; hv.params.drive = 0; hv.params.dive = 0;
                hv.trigger(0, true);
                for (int i = 0; i < (int)all.size(); i += 256) hv.render(0, note, all.data() + i, std::min(256, (int)all.size() - i));
            }
            else if (charFamily(type) == 2)
            {
                // likewise Rollers: CharOsc gives it a fixed drift (voices wandering a few cents apart); BLEND all upper
                rmath::setSampleRate((float)sr);
                static Rollers rl;
                rl.init(0x2468ACEu);
                rl.blep = t;
                rl.setParam(Rollers::kMode, type - kCharRollSub); rl.setParam(Rollers::kDetune, 0);
                rl.setParam(Rollers::kBlend, 1023); rl.setParam(Rollers::kDrive, 0); rl.setParam(Rollers::kCrunch, 0);
                rl.setParam(Rollers::kDrop, 0); rl.setParam(Rollers::kVoices, 3); rl.setParam(Rollers::kDrift, 0);
                rl.setParam(Rollers::kSubShape, 0);
                rl.setPitch((float)(440.0 * std::pow(2.0, (note - 69.0) / 12.0) / sr));
                rl.noteOn();
                rl.clearBlep();
                // (HOOVER's pulse widths always wander, a step once a block: a sample at a time, so those steps don't
                // show up as sidebands in a measure of folding)
                const int blk = type == kCharRollHoover ? 1 : 256;
                for (int i = 0; i < (int)all.size(); i += blk) rl.process(all.data() + i, (uint32_t)std::min(blk, (int)all.size() - i), 1, 1.35f);
            }
            else for (int i = 0; i < (int)all.size(); i += 256) co.render(type, note, k, all.data() + i, std::min(256, (int)all.size() - i));
            const std::vector<float> x(all.begin() + kSkip, all.end());
            double rms = 0, dc = 0; for (float v : x) { rms += (double)v * v; dc += v; } *rmsOut = std::sqrt(rms / (double)x.size());
            if (dcOut) *dcOut = dc / (double)x.size();
            return worstFold(x, kF0, sr, fOut, type == kCharDreadHoover ? 4.0 : 0.0);   // (DREAD HOOVER's osc 2: 4 cents up at least)
        };
        for (int type = 1; type < kNumCharTypes; ++type)
        {
            double f = 0, rms = 0, f0ld = 0, rmsOld = 0;
            double dc = 0, dcOld = 0;
            const double old = charOsc(type, nullptr, &f0ld, &rmsOld, 84.0f, &dcOld);   // (no table: their 2-point polyBLEP)
            const double db = charOsc(type, &tab, &f, &rms, 84.0f, &dc);
            std::printf("  CHAR %-15s %7.1f dBc  (polyBLEP %6.1f dBc; f0 %.1f Hz, rms %.3f, was %.3f)\n", coNames[type], db, old, f, rms, rmsOld);
            if (type == kCharGrowl) continue;   // (FM of sines: no jumps to band-limit)
            CHECK(std::fabs(dc - dcOld) < 2e-3, "char %s DC moved: %.4f, was %.4f", coNames[type], dc, dcOld);
            // (ROLL HOOVER's pulse widths always sweep, deep (0.12..0.88): that modulation's own sidebands, not folds,
            // sit about -70 dBc here; with the width held it measures -103 / -137 dBc)
            if (type == kCharRollHoover) CHECK(db < -65.0 && db < old - 20.0, "char %s folds at %.1f dBc at %.0f Hz", coNames[type], db, sr);
            else CHECK(db < -90.0, "char %s folds at %.1f dBc at %.0f Hz", coNames[type], db, sr);
            // the level is the same (on a low C: on the high C the polyBLEP's dulling of the top octave is gone)
            double lo = 0, loOld = 0, fl = 0;
            charOsc(type, nullptr, &fl, &loOld, 36.0f);
            charOsc(type, &tab, &fl, &lo, 36.0f);
            std::printf("       level on C2: rms %.4f, was %.4f\n", lo, loOld);
            CHECK(std::fabs(lo / loOld - 1.0) < 0.01, "char %s level changed: rms %.4f, was %.4f", coNames[type], lo, loOld);
        }
        // for scale: the wavetable oscillator's saw frame (band-limited mipmaps) through the whole engine, filter off
        for (int q = 0; q < 2; ++q)
        {
            Engine e; e.prepare(sr, 256); e.setRealtime(false);
            e.setTable(kSlotA, makeBuiltinTable(BuiltinTable::BasicShapes));
            e.params().set(P_A_POS, 2.0f / 3.0f);
            e.params().set(P_A_RAND, 0.0f);
            e.params().set(P_F1_ON, 0.0f);
            e.params().set(P_E1_A, 0.0f);
            e.params().set(P_E1_S, 1.0f);
            e.params().set(P_VEL_SENS, 0.0f);
            e.params().set(P_QUALITY, q ? 2.0f : 1.0f);
            std::vector<float> L((size_t)(kSkip + kLen)), R(L.size());
            MidiMsg on = MidiMsg::make(0, 0x90, 84, 127);
            Transport tr;
            for (int i = 0; i < (int)L.size(); i += 256)
                e.process(L.data() + i, R.data() + i, std::min(256, (int)L.size() - i), i == 0 ? &on : nullptr, i == 0 ? 1 : 0, tr);
            const std::vector<float> x(L.begin() + kSkip, L.end());
            std::printf("  WAVETABLE saw (%s)  %7.1f dBc\n", q ? "High" : "Normal", worstFold(x, kF0, sr));
        }
        {   // a 2-point polyBLEP saw, the same note (what the sub and character oscillators used)
            std::vector<float> x(kLen); double ph = 0.3; const double dt = kF0 / sr;
            for (auto& y : x)
            {
                ph += dt; ph -= std::floor(ph);
                double b = 0; if (ph < dt) { const double t = ph / dt; b = t + t - t * t - 1.0; } else if (ph > 1.0 - dt) { const double t = (ph - 1.0) / dt; b = t * t + t + t + 1.0; }
                y = (float)(2.0 * ph - 1.0 - b);
            }
            std::printf("  (2-point polyBLEP saw  %7.1f dBc)\n", worstFold(x, kF0, sr));
        }
    }
    TEST_MAIN_END();
}
