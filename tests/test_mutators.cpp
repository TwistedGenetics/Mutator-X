// MUTATOR X 0.2.0 mutators: genetics v0.2 (Formant, Wild moves, Mutations intensity), the new evolution clocks
// (Every, Chance, Note Off, New Note, Random), the SPLICE mutator (pattern rules, phase-math playback, engine
// integration, glide, determinism) and the REPLAY recorder (last-note Lock, Record, replay on every key press).
#include "TestUtil.h"
#include "helix/Engine.h"
#include "helix/Genetics.h"
#include "helix/Splice.h"
#include <cmath>
#include <atomic>
#include <thread>
#include <vector>

using namespace helix;

static Transport transport()
{
    Transport tr;
    tr.valid = true; tr.playing = true; tr.bpm = 170.0;
    return tr;
}

// renders blocks, calling the non-real-time service after each one (as the offline renderer does)
static void run(Engine& e, int blocks, std::vector<float>* out = nullptr, std::vector<MidiMsg> first = {}, int n = 256)
{
    std::vector<float> l((size_t)n), r((size_t)n);
    Transport tr = transport();
    for (int b = 0; b < blocks; ++b)
    {
        e.process(l.data(), r.data(), n, b == 0 && !first.empty() ? first.data() : nullptr, b == 0 ? (int)first.size() : 0, tr);
        e.collectGarbage();
        if (out) out->insert(out->end(), l.begin(), l.end());
    }
}
static MidiMsg on(int note) { MidiMsg m; m.offset = 0; m.data[0] = 0x90; m.data[1] = (uint8_t)note; m.data[2] = 100; return m; }
static MidiMsg off(int note) { MidiMsg m; m.offset = 0; m.data[0] = 0x80; m.data[1] = (uint8_t)note; m.data[2] = 0; return m; }
static double rms(const std::vector<float>& x, size_t a = 0)
{
    double s = 0; size_t k = 0;
    for (size_t i = a; i < x.size(); ++i) { s += (double)x[i] * x[i]; ++k; }
    return k ? std::sqrt(s / (double)k) : 0.0;
}

int main()
{
    // ---------------------------------------------------------------- genetics v0.2
    {
        gen::Genome anc;
        for (int h = 1; h <= gen::kHarmonics; ++h) anc.amp[h] = 0.5f / (float)h;
        // Formant raises a band of harmonics
        gen::Rng r(9);
        gen::MutateOptions o;
        o.type = gen::MU_FORMANT; o.depth = 1.0f; o.stability = 0.0f; o.lock = 1;
        gen::Genome out;
        CHECK(gen::mutate(anc, anc, o, r, out) == gen::MU_FORMANT, "formant type");
        int raised = 0;
        for (int h = 2; h <= 30; ++h) if (out.amp[h] > anc.amp[h] * 1.3f) ++raised;
        CHECK(raised >= 1, "formant raised no harmonics");
        CHECK(out.amp[1] == anc.amp[1], "bass lock held under Formant");
        // Wild (Crazy) moves further than Normal on average, and stays finite / locked
        double dn = 0, dc = 0;
        for (int t = 0; t < 40; ++t)
        {
            gen::Rng ra(100 + t), rb(100 + t);
            gen::MutateOptions n1; n1.type = gen::MU_DRIFT; n1.depth = 0.4f; n1.stability = 0.35f; n1.lock = 1;
            const gen::Intensity k = gen::intensity(2);
            gen::MutateOptions c1 = n1; c1.depth *= k.d; c1.stability *= k.s; c1.lock = std::min(c1.lock, k.l); c1.wild = k.w;
            gen::Genome a, b;
            gen::mutate(anc, anc, n1, ra, a);
            gen::mutate(anc, anc, c1, rb, b);
            dn += gen::Genome::distance(a, anc);
            dc += gen::Genome::distance(b, anc);
            for (int h = 1; h <= gen::kHarmonics; ++h) CHECK(std::isfinite(b.amp[h]) && b.amp[h] >= 0.0f, "crazy genome not finite");
        }
        CHECK(dc > dn * 1.5, "Crazy should move further than Normal (%g vs %g)", dc, dn);
        CHECK(gen::intensity(0).w == 0.0f && gen::intensity(1).l == 2 && gen::intensity(2).l == 0, "intensity table");
    }

    // ---------------------------------------------------------------- splicer rules
    {
        splice::Splicer s(5);
        s.setSlices(8);
        splice::Pattern p = s.pattern();
        CHECK(p.straight(), "fresh pattern is straight");
        for (int k = 0; k < 8; ++k) CHECK(!p.fadeIn[k] && !p.fadeOut[k], "straight pattern has no fades");
        // straight pattern plays the plain wave exactly
        auto saw = [](float q) { return 2.0f * q - 1.0f; };
        for (int i = 0; i < 100; ++i) { const float q = (float)i / 100.0f; CHECK(std::fabs(p.play(q, 0.3f, saw) - saw(q)) < 1e-5f, "straight != plain"); }
        splice::Options o; o.chop = 0.5f; o.ret = 0.0f;
        for (int g = 0; g < 10; ++g) s.step(o);
        CHECK(s.generation() == 10 && s.changed() > 0, "splicer moved (%d changed)", s.changed());
        // same seed -> same pattern; back / step replays history
        splice::Splicer t(5); t.setSlices(8);
        for (int g = 0; g < 10; ++g) t.step(o);
        const splice::State a = s.state(), b = t.state();
        bool same = true;
        for (int k = 0; k < splice::kMaxSlices; ++k) same = same && a.src[k] == b.src[k] && a.op[k] == b.op[k];
        CHECK(same, "splicer not deterministic");
        CHECK(s.back() && s.generation() == 9, "back");
        s.step(o);
        const splice::State c = s.state();
        for (int k = 0; k < splice::kMaxSlices; ++k) CHECK(c.src[k] == a.src[k] && c.op[k] == a.op[k], "history replay");
        // Lock 1st keeps slice 0 straight; Gate drops slices to silence
        splice::Splicer u(3); u.setSlices(4);
        splice::Options g; g.style = splice::ST_GATE; g.chop = 2.5f; g.ret = 0.0f; g.lock1 = true;
        for (int k = 0; k < 20; ++k) u.step(g);
        const splice::Pattern up = u.pattern();
        CHECK(up.src[0] == 0 && up.op[0] == 0, "lock 1st");
        for (int k = 0; k < 4; ++k) if (up.op[k] == splice::OP_DROP) CHECK(up.play(((float)k + 0.5f) / 4.0f, 0.3f, saw) == 0.0f, "dropped slice not silent");
        // values stay bounded through every op
        splice::Splicer w(11); w.setSlices(32);
        splice::Options m; m.chop = 2.5f; m.wild = 0.7f;
        for (int k = 0; k < 50; ++k) w.step(m);
        const splice::Pattern wp = w.pattern();
        for (int i = 0; i < 1000; ++i) { const float y = wp.play((float)i / 1000.0f, 0.5f, saw); CHECK(std::isfinite(y) && std::fabs(y) <= 1.0001f, "splice out of range"); }
    }

    // ---------------------------------------------------------------- splice in the engine
    {
        auto render = [](bool spliceOn, int seed) {
            Engine e;
            e.prepare(44100.0, 256);
            e.setRealtime(false);
            e.params().set(P_SP_ON, spliceOn ? 1.0f : 0.0f);
            e.params().set(P_SP_CLOCK, (float)gen::CK_FREE);
            e.params().set(P_SP_RATE, 8.0f);
            e.params().set(P_SP_CHOP, 0.8f);
            e.params().set(P_SP_SEED, (float)seed);
            std::vector<float> out;
            run(e, 2);
            run(e, 120, &out, {on(48)});
            return std::make_pair(out, e.spliceInfo());
        };
        auto [dry, i0] = render(false, 1);
        auto [wet, i1] = render(true, 1);
        auto [wet2, i2] = render(true, 1);
        CHECK(!i0.active && i1.active, "splice active flag");
        CHECK(i1.generation >= 4, "splice clock ran (%d)", i1.generation);
        double diff = 0;
        for (size_t i = 0; i < dry.size(); ++i) diff += std::fabs(dry[i] - wet[i]);
        CHECK(diff / (double)dry.size() > 1e-3, "splice changed nothing");
        bool same = wet.size() == wet2.size();
        for (size_t i = 0; same && i < wet.size(); ++i) same = wet[i] == wet2[i];
        CHECK(same, "splice render not deterministic");
        for (float v : wet) CHECK(std::isfinite(v) && std::fabs(v) < 4.0f, "splice output bad");
        CHECK(rms(wet) > 0.02, "splice silent");
    }

    // ---------------------------------------------------------------- clocks: Every, Chance, Note Off, New Note
    {
        auto gens = [](int clock, int every, float chance, int notes, bool legato) {
            Engine e;
            e.prepare(44100.0, 256);
            e.setRealtime(false);
            e.params().set(P_GA_ON, 1.0f);
            e.params().set(P_GA_CLOCK, (float)clock);
            e.params().set(P_GA_EVERY, (float)every);
            e.params().set(P_GA_CHANCE, chance);
            e.params().set(P_GA_MORPH, 5.0f);
            run(e, 3);
            for (int k = 0; k < notes; ++k)
            {
                if (legato) { run(e, 6, nullptr, {on(48 + k)}); }
                else { run(e, 6, nullptr, {on(48)}); run(e, 6, nullptr, {off(48)}); }
            }
            return e.geneticInfo(0).generation;
        };
        CHECK(gens(gen::CK_NOTE, 0, 1.0f, 8, false) == 8, "note on each (%d)", gens(gen::CK_NOTE, 0, 1.0f, 8, false));
        CHECK(gens(gen::CK_NOTE, 1, 1.0f, 8, false) == 4, "every 2 (%d)", gens(gen::CK_NOTE, 1, 1.0f, 8, false));
        CHECK(gens(gen::CK_NOTE, 3, 1.0f, 8, false) == 2, "every 4");
        CHECK(gens(gen::CK_NOTE, 0, 0.0f, 8, false) == 0, "chance 0");
        const int half = gens(gen::CK_NOTE, 0, 0.5f, 40, false);
        CHECK(half > 8 && half < 32, "chance 50%% gave %d of 40", half);
        CHECK(gens(gen::CK_NOTE_OFF, 0, 1.0f, 6, false) == 6, "note off clock");
        // legato: first note isn't a new note, the 5 after it are (keys stay down)
        CHECK(gens(gen::CK_NEW_NOTE, 0, 1.0f, 6, true) == 5, "new note clock (%d)", gens(gen::CK_NEW_NOTE, 0, 1.0f, 6, true));
        CHECK(gens(gen::CK_MANUAL, 0, 1.0f, 6, false) == 0, "manual stays put");
        // Random clock at a fast rate breeds; Mutations Crazy makes Free faster
        Engine e;
        e.prepare(44100.0, 256); e.setRealtime(false);
        e.params().set(P_GA_ON, 1.0f);
        e.params().set(P_GA_CLOCK, (float)gen::CK_RANDOM);
        e.params().set(P_GA_RATE, 10.0f);
        e.params().set(P_GA_MORPH, 5.0f);
        run(e, 400);
        CHECK(e.geneticInfo(0).generation > 5, "random clock (%d)", e.geneticInfo(0).generation);
        auto freeGens = [](int mi) {
            Engine f; f.prepare(44100.0, 256); f.setRealtime(false);
            f.params().set(P_GA_ON, 1.0f); f.params().set(P_GA_CLOCK, (float)gen::CK_FREE); f.params().set(P_GA_RATE, 2.0f);
            f.params().set(P_GA_MORPH, 5.0f); f.params().set(P_MUT_INT, (float)mi);
            run(f, 345);   // 2 s
            return f.geneticInfo(0).generation;
        };
        const int g0 = freeGens(0), g2 = freeGens(2);
        CHECK(g0 >= 3 && g0 <= 5 && g2 >= 12, "Mutations speed: normal %d crazy %d", g0, g2);
    }

    // ---------------------------------------------------------------- replay
    {
        Engine e;
        e.prepare(44100.0, 256);
        e.setRealtime(false);
        e.params().set(P_GA_ON, 1.0f);
        e.params().set(P_GA_CLOCK, (float)gen::CK_FREE);
        e.params().set(P_GA_RATE, 12.0f);
        e.params().set(P_GA_MORPH, 5.0f);
        run(e, 4);
        // play a note: the always-on buffer records it
        run(e, 1, nullptr, {on(48)});
        run(e, 80);
        run(e, 2, nullptr, {off(48)});
        const int genAfterNote = e.geneticInfo(0).generation;
        CHECK(genAfterNote > 4, "evolved during the note (%d)", genAfterNote);
        CHECK(e.replayInfo().haveLastNote, "last note stored");
        e.replayCommand(RC_LOCK);
        run(e, 2);
        ReplayInfo ri = e.replayInfo();
        CHECK(ri.on && ri.events > 3, "lock: on %d events %d", ri.on, ri.events);
        // live clock no longer mutates while locked and no key is held
        const int g1 = e.geneticInfo(0).generation;
        run(e, 60);
        CHECK(e.geneticInfo(0).generation == g1, "locked replay mutated with no key held (%d -> %d)", g1, e.geneticInfo(0).generation);
        // each key press plays the same evolution again
        auto pass = [&]() {
            std::vector<int> g;
            run(e, 1, nullptr, {on(50)});
            for (int k = 0; k < 40; ++k) { run(e, 2); g.push_back(e.geneticInfo(0).generation); }
            run(e, 2, nullptr, {off(50)});
            return g;
        };
        const std::vector<int> a = pass(), b = pass();
        if (a != b) { for (size_t i = 0; i < a.size(); ++i) std::printf("%d/%d ", a[i], b[i]); std::printf("\n"); }
        CHECK(a == b, "replay differs between key presses");
        CHECK(a.back() > a.front(), "replay didn't move");
        e.replayCommand(RC_OFF);
        run(e, 2);
        CHECK(!e.replayInfo().on, "replay off");
        run(e, 40);
        // Record: armed, the next note records, key up stops and switches replay on
        e.replayCommand(RC_RECORD);
        run(e, 2);
        CHECK(e.replayInfo().armed, "armed");
        run(e, 1, nullptr, {on(48)});
        run(e, 40);
        CHECK(e.replayInfo().recording, "recording");
        run(e, 3, nullptr, {off(48)});
        ri = e.replayInfo();
        CHECK(ri.on && !ri.recording && ri.events > 0, "record finished: on %d events %d", ri.on, ri.events);
        e.replayCommand(RC_CLEAR);
        run(e, 2);
        CHECK(!e.replayInfo().on && e.replayInfo().events == 0, "cleared");
    }
    // ---------------------------------------------------------------- threads: audio + a UI / worker thread
    {
        Engine e;
        e.prepare(44100.0, 256);
        e.setRealtime(false);
        e.params().set(P_GA_ON, 1.0f);
        e.params().set(P_GA_CLOCK, (float)gen::CK_FREE);
        e.params().set(P_GA_RATE, 20.0f);
        e.params().set(P_GA_MORPH, 5.0f);
        e.params().set(P_SP_ON, 1.0f);
        e.params().set(P_SP_CLOCK, (float)gen::CK_FREE);
        e.params().set(P_SP_RATE, 20.0f);
        std::atomic<bool> stop{false};
        std::thread ui([&] {
            int k = 0;
            while (!stop.load())
            {
                e.collectGarbage();
                (void)e.spliceInfo(); (void)e.replayInfo(); (void)e.lightMonitor();
                if (++k % 7 == 0) e.spliceCommand(SC_STEP);
                if (k % 50 == 0) e.replayCommand(RC_LOCK);
                if (k % 13 == 0) e.params().set(P_SP_SLICES, (float)(k % 5));
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
        std::vector<float> l(256), r(256);
        Transport tr = transport();
        double peak = 0;
        for (int b = 0; b < 1500; ++b)
        {
            MidiMsg m = (b % 100 == 0) ? on(48) : off(48);
            const bool ev = b % 50 == 0;
            e.process(l.data(), r.data(), 256, ev ? &m : nullptr, ev ? 1 : 0, tr);
            for (float v : l) peak = std::max(peak, (double)std::fabs(v));
        }
        stop = true;
        ui.join();
        CHECK(std::isfinite(peak) && peak < 8.0, "threaded run peak %g", peak);
    }
    TEST_MAIN_END();
}
