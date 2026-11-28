// MUTATOR X genetic oscillator: DNA analysis / reconstruction, crossover, hereditary mutation (determinism, bass
// lock, bounds, energy), the organism (history, reset), and the engine integration (evolution clocks, level
// continuity across generations, freeze / max generations / commands, frozen preset recall, the evolution
// recorder, sample rates).
#include "TestUtil.h"
#include "helix/Engine.h"
#include "helix/Genetics.h"
#include "helix/Preset.h"
#include "helix/WavIO.h"
#include "helix/WavetableGen.h"
#include <cmath>
#include <cstdio>
#include <atomic>
#include <thread>
#include <vector>

using namespace helix;
using namespace helix::gen;

static float peak(const std::vector<float>& x) { float p = 0; for (float v : x) p = std::max(p, std::fabs(v)); return p; }
static bool finite(const Genome& g)
{
    for (int h = 1; h <= kHarmonics; ++h) if (!std::isfinite(g.amp[h]) || !std::isfinite(g.ph[h]) || g.amp[h] < 0) return false;
    return true;
}
static float phaseErr(float a, float b) { float d = std::fmod(std::fabs(a - b), 6.2831853f); return std::min(d, 6.2831853f - d); }

static void runEngine(Engine& e, int blocks, int n, std::vector<float>* out = nullptr, const MidiMsg* m = nullptr, int nm = 0,
                      double sr = 44100.0)
{
    std::vector<float> l((size_t)n), r((size_t)n);
    Transport tr;
    tr.valid = true; tr.playing = true; tr.bpm = 170.0;
    static double pos = 0.0;
    for (int b = 0; b < blocks; ++b)
    {
        tr.ppq = pos;
        e.process(l.data(), r.data(), n, b == 0 ? m : nullptr, b == 0 ? nm : 0, tr);
        pos += (double)n / sr * tr.bpm / 60.0;
        e.collectGarbage();   // the genetic service (the hosts call this from their timer / worker)
        if (out) out->insert(out->end(), l.begin(), l.end());
    }
}

int main()
{
    // ---------------------------------------------------------------- analyse <-> reconstruct
    {
        gen::Rng r(42);
        Genome g;
        for (int h = 1; h <= kHarmonics; ++h) { g.amp[h] = r.next() * 0.5f / (float)h; g.ph[h] = r.range(-3.1f, 3.1f); }
        std::vector<float> cyc(kCycle);
        reconstruct(g, cyc.data());
        double dc = 0; for (float v : cyc) dc += v;
        CHECK(std::fabs(dc / kCycle) < 1e-6, "reconstruction has DC (%g)", dc / kCycle);
        Genome back;
        analyse(cyc.data(), back);
        float aerr = 0, perr = 0;
        for (int h = 1; h <= kHarmonics; ++h)
        {
            aerr = std::max(aerr, std::fabs(back.amp[h] - g.amp[h]));
            if (g.amp[h] > 1e-3f) perr = std::max(perr, phaseErr(back.ph[h], g.ph[h]));
        }
        CHECK(aerr < 1e-5f, "harmonic amplitude round trip error %g", aerr);
        CHECK(perr < 1e-3f, "harmonic phase round trip error %g", perr);
        // a pure sine, phase 0: the convention is sum amp * sin(2 pi h p + ph)
        std::vector<float> s(kCycle);
        for (int i = 0; i < kCycle; ++i) s[(size_t)i] = 0.7f * std::sin(6.2831853f * 3.0f * (float)i / kCycle);
        analyse(s.data(), back);
        CHECK(std::fabs(back.amp[3] - 0.7f) < 1e-4f && phaseErr(back.ph[3], 0.0f) < 1e-3f && back.amp[1] < 1e-5f,
              "sine analysis (amp %g ph %g)", back.amp[3], back.ph[3]);
        // the built-in saw rebuilt and re-analysed keeps 1/h
        builtinParent(PB_SAW, g);
        reconstruct(g, cyc.data());
        analyse(cyc.data(), back);
        CHECK(std::fabs(back.amp[10] - 0.06f) < 1e-4f, "saw harmonic 10 (%g)", back.amp[10]);
    }

    // ---------------------------------------------------------------- crossover
    {
        Genome a, b, c;
        builtinParent(PB_SAW, a);
        builtinParent(PB_SQUARE, b);
        gen::Rng r(1);
        crossover(a, b, XO_BLEND, 0.0f, 8, r, c);
        CHECK(Genome::distance(a, c) < 1e-6f, "blend 0 = parent A");
        crossover(a, b, XO_BLEND, 1.0f, 8, r, c);
        CHECK(Genome::distance(b, c) < 1e-6f, "blend 1 = parent B");
        crossover(a, b, XO_BANDS, 1.0f, 8, r, c);
        CHECK(c.amp[7] == a.amp[7] && c.amp[9] == b.amp[9] && c.amp[10] == 0.0f, "bands split at harmonic 8");
        crossover(a, b, XO_ODDEVEN, 1.0f, 8, r, c);
        CHECK(c.amp[3] == a.amp[3] && c.amp[4] == b.amp[4], "odd from A, even from B");
        crossover(a, b, XO_PHASE, 1.0f, 8, r, c);
        CHECK(c.amp[2] == a.amp[2], "phase crossover keeps A's levels");
        gen::Rng r1(5), r2(5);
        Genome c1, c2;
        crossover(a, b, XO_RANDOM, 0.5f, 8, r1, c1);
        crossover(a, b, XO_RANDOM, 0.5f, 8, r2, c2);
        CHECK(Genome::distance(c1, c2) == 0.0f, "random inheritance is seeded");
        for (int m = 0; m < kNumCrossovers; ++m) { gen::Rng rr(9); crossover(a, b, m, 0.7f, 12, rr, c); CHECK(finite(c), "crossover %d finite", m); }
    }

    // ---------------------------------------------------------------- mutation: determinism, lock, bounds
    {
        Genome anc;
        builtinParent(PB_SAW, anc);
        auto evolve = [&](uint32_t seed, int gens, int type, float depth, float stab, int lock) {
            Organism o(seed);
            o.setAncestor(anc, false);
            MutateOptions mo; mo.depth = depth; mo.type = type; mo.stability = stab; mo.lock = lock;
            for (int i = 0; i < gens; ++i) o.step(mo);
            return o.current();
        };
        const Genome x1 = evolve(7, 60, MU_MIXED, 0.6f, 0.2f, 1), x2 = evolve(7, 60, MU_MIXED, 0.6f, 0.2f, 1);
        const Genome y = evolve(8, 60, MU_MIXED, 0.6f, 0.2f, 1);
        CHECK(Genome::distance(x1, x2) == 0.0f && x1.generation == 60, "same seed, same evolution");
        CHECK(Genome::distance(x1, y) > 0.01f, "different seed, different evolution (%g)", Genome::distance(x1, y));
        CHECK(Genome::distance(x1, anc) > 0.02f, "evolution moved away from the ancestor (%g)", Genome::distance(x1, anc));
        // every mutation type, at full depth with no stability, for 2000 generations: finite, bounded, same energy
        for (int t = 0; t < kNumMutations; ++t)
        {
            const Genome g = evolve(100 + t, 2000, t, 1.0f, 0.0f, 3);
            CHECK(finite(g), "mutation %d: non-finite genes", t);
            CHECK(g.amp[1] == anc.amp[1] && g.ph[1] == anc.ph[1] && g.amp[3] == anc.amp[3], "mutation %d: bass lock broken", t);
            const double ea = anc.energy(), eg = g.energy();
            CHECK(eg <= ea * 1.02 && eg >= ea * 0.05, "mutation %d: energy %g vs ancestor %g", t, eg, ea);
            std::vector<float> cyc(kCycle);
            reconstruct(g, cyc.data());
            CHECK(peak(cyc) < 8.0f, "mutation %d: peak %g", t, peak(cyc));
        }
        // stability 1 holds the organism close to its ancestor
        const Genome held = evolve(3, 200, MU_DRIFT, 1.0f, 1.0f, 1), loose = evolve(3, 200, MU_DRIFT, 1.0f, 0.0f, 1);
        CHECK(Genome::distance(held, anc) < Genome::distance(loose, anc), "stability pulls back (%g vs %g)",
              Genome::distance(held, anc), Genome::distance(loose, anc));
        // history: back, forward replays, reset gives the same evolution again
        Organism o(11);
        o.setAncestor(anc, false);
        MutateOptions mo;
        for (int i = 0; i < 5; ++i) o.step(mo);
        const Genome g5 = o.current();
        o.back(); o.back();
        CHECK(o.generation() == 3, "back (%d)", o.generation());
        o.step(mo); o.step(mo);
        CHECK(Genome::distance(o.current(), g5) == 0.0f && o.generation() == 5, "forward after back replays history");
        o.reset();
        for (int i = 0; i < 5; ++i) o.step(mo);
        CHECK(Genome::distance(o.current(), g5) == 0.0f, "reset + same seed = same evolution");
    }

    // ---------------------------------------------------------------- engine integration
    {
        Engine e;
        e.prepare(44100.0, 256);
        e.setRealtime(false);
        e.params().set(P_A_POS, 0.6f);
        e.params().set(P_GA_ON, 1.0f);
        e.params().set(P_GA_PARENT, (float)PB_VOWEL_A);
        e.params().set(P_GA_CLOCK, (float)CK_FREE);
        e.params().set(P_GA_RATE, 8.0f);
        e.params().set(P_GA_MORPH, 30.0f);
        e.params().set(P_GA_EVOLVE, 0.7f);
        e.params().set(P_GA_LOCK, 2.0f);   // harmonics 1-2
        e.params().set(P_E1_S, 1.0f);
        e.params().set(P_F1_ON, 0.0f);
        runEngine(e, 2, 256);
        CHECK(e.geneticInfo(0).active && e.uiTable(0) && e.uiTable(0)->numFrames() == 2, "organism playing a two-frame table");
        CHECK(e.sourceTable(0) && e.sourceTable(0)->numFrames() > 2, "source table kept");
        MidiMsg on = MidiMsg::make(0, 0x90, 45, 100);
        std::vector<float> out;
        runEngine(e, 860, 256, &out, &on, 1);   // ~5 s at 8 generations / s
        const int gens = e.geneticInfo(0).generation;
        CHECK(gens >= 25 && gens <= 45, "free clock generations %d (expected ~40)", gens);
        bool fin = true;
        for (float v : out) if (!std::isfinite(v)) fin = false;
        CHECK(fin, "non-finite output");
        // level continuity: 50 ms RMS windows after the attack never jump by more than 6 dB from one to the next
        const int w = 2205;
        double worst = 0.0;
        for (size_t i = (size_t)w * 4; i + 2 * (size_t)w < out.size(); i += (size_t)w)
        {
            double a = 0, b = 0;
            for (int k = 0; k < w; ++k) { a += out[i + (size_t)k] * out[i + (size_t)k]; b += out[i + (size_t)w + (size_t)k] * out[i + (size_t)w + (size_t)k]; }
            if (a > 1e-12 && b > 1e-12) worst = std::max(worst, std::fabs(10.0 * std::log10(b / a)));
        }
        CHECK(worst < 6.0, "level jump %.2f dB between 50 ms windows", worst);
        // clicks: no sample-to-sample step bigger than the signal's own maximum slope allows
        double maxStep = 0, maxAbs = 0;
        for (size_t i = (size_t)w * 4 + 1; i < out.size(); ++i) { maxStep = std::max(maxStep, (double)std::fabs(out[i] - out[i - 1])); maxAbs = std::max(maxAbs, (double)std::fabs(out[i])); }
        CHECK(maxStep < 0.5 * maxAbs + 1e-6, "step %.3f vs peak %.3f (click?)", maxStep, maxAbs);
        // bass lock in the played table: the fundamental of the current frame equals the ancestor's
        gen::Genome anc, cur;
        uint32_t rs;
        CHECK(e.geneticState(0, anc, cur, rs), "state");
        CHECK(cur.amp[1] == anc.amp[1] && cur.amp[2] == anc.amp[2] && cur.generation == gens, "bass lock in the engine");
        CHECK(e.geneticInfo(0).drift > 0.0f, "drift reported");

        // freeze stops it; commands step / back / reset
        e.params().set(P_GA_FREEZE, 1.0f);
        runEngine(e, 200, 256);
        CHECK(e.geneticInfo(0).generation == gens, "freeze (%d -> %d)", gens, e.geneticInfo(0).generation);
        e.geneticCommand(0, GC_STEP);
        runEngine(e, 2, 256);
        CHECK(e.geneticInfo(0).generation == gens + 1, "manual step while frozen");
        e.geneticCommand(0, GC_BACK);
        runEngine(e, 2, 256);
        CHECK(e.geneticInfo(0).generation == gens, "back");
        e.geneticCommand(0, GC_RESET);
        runEngine(e, 2, 256);
        CHECK(e.geneticInfo(0).generation == 0, "reset");
        // max generations
        e.params().set(P_GA_FREEZE, 0.0f);
        e.params().set(P_GA_MAXGEN, 5.0f);
        runEngine(e, 400, 256);
        CHECK(e.geneticInfo(0).generation == 5, "max gens (%d)", e.geneticInfo(0).generation);
        e.params().set(P_GA_MAXGEN, 0.0f);

        // note-on clock: one generation per note
        e.params().set(P_GA_CLOCK, (float)CK_NOTE);
        e.geneticCommand(0, GC_RESET);
        runEngine(e, 4, 256);
        for (int k = 0; k < 6; ++k)
        {
            MidiMsg ev[2] = {MidiMsg::make(0, 0x80, 45, 0), MidiMsg::make(10, 0x90, 45 + k, 100)};
            runEngine(e, 20, 256, nullptr, ev, 2);
        }
        CHECK(e.geneticInfo(0).generation == 6, "note-on clock (%d)", e.geneticInfo(0).generation);

        // tempo clock at 1/4 notes, 170 BPM: ~2.8 generations per second
        e.params().set(P_GA_CLOCK, (float)CK_TEMPO);
        e.params().set(P_GA_DIV, 7.0f);
        e.geneticCommand(0, GC_RESET);
        runEngine(e, 2, 256);
        runEngine(e, 862, 256);   // 5 s
        const int tg = e.geneticInfo(0).generation;
        CHECK(tg >= 12 && tg <= 15, "tempo clock generations %d (expected ~14)", tg);

        // frozen recall: the exact DNA comes back in another engine
        e.params().set(P_GA_RECALL, 1.0f);
        Preset p = capturePreset(e, nullptr);
        CHECK(p.genetic[0] != nullptr, "frozen state captured");
        const std::string text = p.toString();
        CHECK(text.find("\"genetic\"") != std::string::npos && text.find("mutatorx-preset") != std::string::npos, "genetic section in JSON");
        Preset q;
        CHECK(Preset::fromString(text, q) && q.genetic[0], "preset parses");
        Engine e2;
        e2.prepare(44100.0, 256);
        e2.setRealtime(false);
        applyPreset(q, e2, nullptr);
        e2.params().set(P_GA_CLOCK, (float)CK_MANUAL);
        runEngine(e2, 3, 256);
        gen::Genome a2, c2;
        CHECK(e2.geneticState(0, a2, c2, rs), "restored state");
        e.geneticState(0, anc, cur, rs);
        CHECK(Genome::distance(c2, cur) < 1e-4f && c2.generation == cur.generation, "frozen recall differs (%g, gen %d vs %d)",
              Genome::distance(c2, cur), c2.generation, cur.generation);
        // a HELIX preset still loads
        std::string helix = text;
        helix.replace(helix.find("mutatorx-preset"), 15, "helix-preset");
        CHECK(Preset::fromString(helix, q), "HELIX preset format accepted");

        // turning the organism off gives the loaded table back
        e.params().set(P_GA_ON, 0.0f);
        runEngine(e, 3, 256);
        CHECK(!e.geneticInfo(0).active && e.uiTable(0) == e.sourceTable(0), "source table restored");
    }

    // ---------------------------------------------------------------- evolution recorder
    {
        Engine e;
        e.prepare(48000.0, 256);
        e.setRealtime(false);
        e.params().set(P_GA_ON, 1.0f);
        e.params().set(P_GA_CLOCK, (float)CK_MANUAL);
        e.params().set(P_GA_AUTOCAP, 1.0f);
        runEngine(e, 2, 256, nullptr, nullptr, 0, 48000.0);
        for (int k = 0; k < 16; ++k) { e.geneticCommand(0, GC_STEP); runEngine(e, 2, 256, nullptr, nullptr, 0, 48000.0); }
        CHECK(e.geneticInfo(0).captured == 16, "auto capture (%d)", e.geneticInfo(0).captured);
        const std::string path = "/tmp/mutatorx_capture.wav";
        std::string err;
        CHECK(e.exportGeneticCapture(0, path, &err), "export: %s", err.c_str());
        WavData wd;
        CHECK(readWavFile(path, wd, &err) && wd.frames() == (size_t)16 * kCycle, "exported %zu samples", wd.frames());
        std::remove(path.c_str());
    }

    // ---------------------------------------------------------------- sample rates
    for (double sr : {44100.0, 48000.0, 88200.0, 96000.0})
    {
        Engine e;
        e.prepare(sr, 512);
        e.setRealtime(false);
        e.params().set(P_GA_ON, 1.0f);
        e.params().set(P_GB_ON, 1.0f);
        e.params().set(P_B_ON, 1.0f);
        e.params().set(P_GA_CLOCK, (float)CK_FREE);
        e.params().set(P_GA_RATE, 20.0f);
        e.params().set(P_GA_EVOLVE, 1.0f);
        e.params().set(P_GA_STAB, 0.0f);
        e.params().set(P_GA_MORPH, 5.0f);
        e.params().set(P_GB_CLOCK, (float)CK_FREE);
        e.params().set(P_GB_RATE, 13.0f);
        e.params().set(P_GB_TYPE, (float)MU_CORRUPT);
        MidiMsg ev[3] = {MidiMsg::make(0, 0x90, 36, 127), MidiMsg::make(0, 0x90, 60, 100), MidiMsg::make(0, 0x90, 96, 90)};
        std::vector<float> out;
        runEngine(e, (int)(sr * 3 / 512), 512, &out, ev, 3, sr);
        bool ok = true;
        for (float v : out) if (!std::isfinite(v) || std::fabs(v) > 8.0f) ok = false;
        CHECK(ok, "%.0f Hz: output out of bounds (peak %g)", sr, peak(out));
        CHECK(e.geneticInfo(0).generation > 20 && e.geneticInfo(1).generation > 15, "%.0f Hz: evolving (%d, %d)", sr,
              e.geneticInfo(0).generation, e.geneticInfo(1).generation);
    }

    // ---------------------------------------------------------------- threads: audio vs service / loader / UI
    {
        Engine e;
        e.prepare(44100.0, 128);
        e.setRealtime(false);
        e.params().set(P_GA_ON, 1.0f);
        e.params().set(P_GA_CLOCK, (float)CK_FREE);
        e.params().set(P_GA_RATE, 20.0f);
        e.params().set(P_GA_MORPH, 5.0f);
        std::atomic<bool> stop{false};
        std::atomic<long> blocks{0};
        std::thread audio([&] {
            std::vector<float> l(128), r(128);
            Transport tr;
            MidiMsg on = MidiMsg::make(0, 0x90, 48, 100);
            bool first = true;
            while (!stop.load()) { e.process(l.data(), r.data(), 128, first ? &on : nullptr, first ? 1 : 0, tr); first = false; blocks.fetch_add(1); }
        });
        auto t1 = makeBuiltinTable(BuiltinTable::Vowels), t2 = makeBuiltinTable(BuiltinTable::Growl);
        for (int k = 0; k < 300; ++k)
        {
            e.collectGarbage();
            if (k % 37 == 0) e.setTable(0, (k / 37) % 2 ? t1 : t2);
            if (k % 53 == 0) e.params().set(P_GA_ON, (k / 53) % 3 == 2 ? 0.0f : 1.0f);
            if (k % 11 == 0) e.params().set(P_A_POS, (float)(k % 7) / 7.0f);
            if (k % 29 == 0) e.geneticCommand(0, GC_BACK | GC_CAPTURE);
            (void)e.uiTable(0); (void)e.geneticInfo(0);
            std::this_thread::sleep_for(std::chrono::microseconds(300));
        }
        stop.store(true);
        audio.join();
        CHECK(blocks.load() > 100, "audio thread ran (%ld blocks)", blocks.load());
    }

    TEST_MAIN_END();
}
