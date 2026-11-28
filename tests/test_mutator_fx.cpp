// MUTATOR X: MUTATOR's Motion effects in the library (Reverse Echo, Pitch Spiral, Tape Stop, Grain Cloud):
// reachable by name, finite and bounded at extreme settings, produce a wet signal, and the knob texts read.
#include "TestUtil.h"
#include "helix/FxLibrary.h"
#include "helix/MutatorFx.h"
#include <cmath>
#include <string>
#include <vector>

using namespace helix;

int main()
{
    const char* names[] = {"Reverse Echo", "Pitch Spiral", "Tape Stop", "Grain Cloud"};
    for (double sr : {44100.0, 48000.0, 96000.0})
        for (const char* nm : names)
        {
            int type = -1;
            for (int t = 0; t < fxlib::numTypes(); ++t) if (std::string(fxlib::typeName(t)) == nm) type = t;
            CHECK(type > 0, "%s not in the library", nm);
            if (type < 0) continue;
            CHECK(std::string(fxlib::typeGroup(type)) == "Motion", "%s group", nm);
            fxlib::Slot slot;
            slot.prepare(sr, 128);
            float knobs[fxlib::kNumKnobs];
            for (int k = 0; k < fxlib::kNumKnobs; ++k) knobs[k] = fxlib::knobDefault(type, k);
            knobs[1] = 1.0f;   // feedback / chance / density all the way up
            fxlib::Context ctx;
            ctx.bpm = 170.0;
            std::vector<float> l(128), r(128);
            double wet = 0.0, peak = 0.0;
            bool ok = true;
            const int blocks = (int)(sr * 4.0 / 128.0);
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < 128; ++i)
                {
                    // a 0.25 s burst of saw, then silence: what comes after it is the effect
                    const long n = (long)b * 128 + i;
                    const float s = n < (long)(sr * 0.25) ? 0.5f * (2.0f * std::fmod((float)n * 110.0f / (float)sr, 1.0f) - 1.0f) : 0.0f;
                    l[(size_t)i] = r[(size_t)i] = s;
                }
                slot.process(l.data(), r.data(), 128, type, 1.0f, knobs, ctx);
                for (int i = 0; i < 128; ++i)
                {
                    if (!std::isfinite(l[(size_t)i]) || !std::isfinite(r[(size_t)i])) ok = false;
                    peak = std::max(peak, (double)std::fabs(l[(size_t)i]));
                    if ((long)b * 128 + i > (long)(sr * 0.3)) wet += l[(size_t)i] * l[(size_t)i] + r[(size_t)i] * r[(size_t)i];
                }
            }
            CHECK(ok, "%s @%.0f: non-finite output", nm, sr);
            CHECK(peak < 4.0, "%s @%.0f: peak %.2f", nm, sr, peak);
            if (std::string(nm) != "Tape Stop") CHECK(wet > 1e-3, "%s @%.0f: no tail (%g)", nm, sr, wet);
            for (int k = 0; k < fxlib::kNumKnobs; ++k)
                if (!fxlib::knobName(type, k, knobs).empty()) CHECK(!fxlib::knobText(type, k, 0.5f, knobs, 170.0).empty(), "%s knob %d text", nm, k);
        }
    CHECK(MutatorMotion::knobText(MutatorMotion::PitchSpiral, 3, 0.8f, nullptr, 120.0) == "+7 st", "spiral interval text");
    TEST_MAIN_END();
}
