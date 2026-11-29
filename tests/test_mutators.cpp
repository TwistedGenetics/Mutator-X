// MUTATOR X 0.2.0 mutators: genetics v0.2 (Formant, Wild moves, Mutations intensity), the new evolution clocks
// (Every, Chance, Note Off, New Note, Random), the SPLICE mutator (pattern rules, phase-math playback, engine
// integration, glide, determinism) and the REPLAY recorder (last-note Lock, Record, replay on every key press).
#include "TestUtil.h"
#include "helix/Engine.h"
#include "helix/Genetics.h"
#include "helix/Splice.h"
#include "helix/Mitosis.h"
#include "helix/Swarm.h"
#include "helix/Spores.h"
#include "helix/Virus.h"
#include <cmath>
#include <atomic>
#include <thread>
#include <tuple>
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
    // ---------------------------------------------------------------- mitosis rules
    {
        mitosis::Cells c(4);
        CHECK(c.cells() == 1 && c.colony().lvl[0] == 1.0f && c.colony().lvl[1] == 0.0f, "starts as one cell");
        mitosis::Options o; o.max = 8; o.style = mitosis::ST_DIVIDE; o.merge = 0.0f; o.spread = 0.5f;
        std::vector<int> n;
        for (int k = 0; k < 7; ++k) { c.step(o); n.push_back(c.cells()); }
        CHECK(n[0] == 2 && n[1] == 4 && n[2] == 8 && n[3] == 4 && n[4] == 2 && n[5] == 1 && n[6] == 2,
              "divide cycle %d %d %d %d %d %d %d", n[0], n[1], n[2], n[3], n[4], n[5], n[6]);
        // determinism and history
        mitosis::Cells a(9), b(9);
        mitosis::Options m; m.max = 8; m.oct = true; m.wild = 0.7f;
        for (int k = 0; k < 30; ++k) { a.step(m); b.step(m); }
        const mitosis::State sa = a.state(), sb = b.state();
        bool same = sa.n == sb.n;
        for (int k = 0; k < mitosis::kMaxCells; ++k) same = same && sa.det[k] == sb.det[k] && sa.pan[k] == sb.pan[k];
        CHECK(same, "mitosis not deterministic");
        for (int k = 0; k < mitosis::kMaxCells; ++k)
            CHECK(std::fabs(sa.det[k]) <= 24.0f && std::fabs(sa.pan[k]) <= 1.0f, "cell out of range %g %g", sa.det[k], sa.pan[k]);
        CHECK(a.back() && a.generation() == 29, "mitosis back");
        a.step(m);
        CHECK(a.state().n == sa.n && a.state().det[3] == sa.det[3], "mitosis history replay");
        // Pulse: one, then many, then one
        mitosis::Cells p(2); mitosis::Options q; q.max = 4; q.style = mitosis::ST_PULSE; q.merge = 0.0f;
        p.step(q); const int p1 = p.cells(); p.step(q); const int p2 = p.cells();
        CHECK(p1 == 4 && p2 == 1, "pulse %d %d", p1, p2);
    }

    // ---------------------------------------------------------------- mitosis in the engine
    {
        auto render = [](bool mt) {
            Engine e;
            e.prepare(44100.0, 256);
            e.setRealtime(false);
            e.params().set(P_MT_ON, mt ? 1.0f : 0.0f);
            e.params().set(P_MT_STYLE, (float)mitosis::ST_SCATTER);
            e.params().set(P_MT_CLOCK, (float)gen::CK_NOTE);
            e.params().set(P_MT_SPREAD, 0.6f);
            e.params().set(P_MT_GLIDE, 20.0f);
            std::vector<float> L, R;
            std::vector<float> l(256), r(256);
            Transport tr = transport();
            MidiMsg m = on(48);
            for (int b = 0; b < 160; ++b)
            {
                e.process(l.data(), r.data(), 256, b == 2 ? &m : nullptr, b == 2 ? 1 : 0, tr);
                e.collectGarbage();
                L.insert(L.end(), l.begin(), l.end()); R.insert(R.end(), r.begin(), r.end());
            }
            return std::make_tuple(L, R, e.mitosisInfo());
        };
        auto [l0, r0, i0] = render(false);
        auto [l1, r1, i1] = render(true);
        auto [l2, r2, i2] = render(true);
        CHECK(!i0.active && i1.active && i1.cells == 8 && i1.generation == 1, "mitosis engine: active %d cells %d gen %d", i1.active, i1.cells, i1.generation);
        int live = 0;
        for (int k = 0; k < mitosis::kMaxCells; ++k) if (i1.now.lvl[k] > 0.9f) ++live;
        CHECK(live == 8, "cells glided in (%d)", live);
        // the colony is wide (L and R differ) where the plain oscillator is centred, and about as loud
        double side0 = 0, side1 = 0;
        for (size_t i = 0; i < l0.size(); ++i) { side0 += std::fabs(l0[i] - r0[i]); side1 += std::fabs(l1[i] - r1[i]); }
        CHECK(side1 > side0 * 4.0 + 1.0, "colony not wide (%g vs %g)", side1, side0);
        const double a = rms(l0, l0.size() / 2), b = rms(l1, l1.size() / 2);
        CHECK(b > a * 0.4 && b < a * 2.5, "colony level %g vs %g", b, a);
        bool same = l1.size() == l2.size();
        for (size_t i = 0; same && i < l1.size(); ++i) same = l1[i] == l2[i];
        CHECK(same, "mitosis render not deterministic");
    }

    // ---------------------------------------------------------------- swarm rules
    {
        swarm::Swarm w(3);
        swarm::Knobs kn; kn.voices = 4; kn.span = 1.0f; kn.scale = swarm::SC_MAJOR; kn.wave = 0.3f;
        swarm::Voices v = w.voices(kn);
        CHECK(v.ratio[0] == 1.0f && v.level[0] == 1.0f, "voice 1 is the root");
        CHECK(v.level[4] == 0.0f && v.level[7] == 0.0f, "only 4 voices sound");
        for (int k = 1; k < 4; ++k)
        {
            const float semi = 12.0f * std::log2(v.ratio[k]);
            const float rr = semi - 12.0f * std::floor(semi / 12.0f);
            bool onScale = false;
            for (float d : {0.0f, 2.0f, 4.0f, 5.0f, 7.0f, 9.0f, 11.0f, 12.0f}) if (std::fabs(rr - d) < 1e-3f) onScale = true;
            CHECK(onScale, "voice %d off the major scale (%g)", k, rr);
            CHECK(v.src[k] >= 0 && v.src[k] < 4, "source out of range");
        }
        swarm::Swarm a(5), b(5);
        swarm::Options o; o.wild = 0.7f;
        for (int k = 0; k < 20; ++k) { a.step(o); b.step(o); }
        swarm::Knobs k8; k8.voices = 8;
        const swarm::Voices va = a.voices(k8), vb = b.voices(k8);
        bool same = true;
        for (int k = 0; k < 8; ++k) same = same && va.ratio[k] == vb.ratio[k] && va.src[k] == vb.src[k] && va.pan[k] == vb.pan[k];
        CHECK(same, "swarm not deterministic");
        for (int k = 0; k < 8; ++k) CHECK(std::isfinite(va.ratio[k]) && va.ratio[k] > 0.0f && va.ratio[k] < 16.0f && std::fabs(va.pan[k]) <= 1.0f, "swarm voice out of range");
        CHECK(a.back() && a.generation() == 19, "swarm back");
    }

    // ---------------------------------------------------------------- swarm in the engine
    {
        auto render = [](bool sw) {
            Engine e;
            e.prepare(44100.0, 256);
            e.setRealtime(false);
            e.params().set(P_SW_ON, sw ? 1.0f : 0.0f);
            e.params().set(P_SW_CLOCK, (float)gen::CK_NOTE);
            e.params().set(P_SW_GLIDE, 20.0f);
            std::vector<float> L, R, l(256), r(256);
            Transport tr = transport();
            MidiMsg m = on(48);
            for (int b = 0; b < 160; ++b)
            {
                e.process(l.data(), r.data(), 256, b == 2 ? &m : nullptr, b == 2 ? 1 : 0, tr);
                e.collectGarbage();
                L.insert(L.end(), l.begin(), l.end()); R.insert(R.end(), r.begin(), r.end());
            }
            return std::make_tuple(L, R, e.swarmInfo());
        };
        auto [l0, r0, i0] = render(false);
        auto [l1, r1, i1] = render(true);
        auto [l2, r2, i2] = render(true);
        CHECK(!i0.active && i1.active && i1.generation == 1, "swarm engine: active %d gen %d", i1.active, i1.generation);
        double side = 0, diff = 0;
        for (size_t i = 0; i < l1.size(); ++i) { side += std::fabs(l1[i] - r1[i]); diff += std::fabs(l1[i] - l0[i]); }
        CHECK(side > 1.0 && diff > 1.0, "swarm changed nothing (side %g diff %g)", side, diff);
        for (float x : l1) CHECK(std::isfinite(x) && std::fabs(x) < 4.0f, "swarm output bad");
        const double a = rms(l0, l0.size() / 2), b = rms(l1, l1.size() / 2);
        CHECK(b > a * 0.3 && b < a * 3.0, "swarm level %g vs %g", b, a);
        bool same = l1 == l2;
        CHECK(same, "swarm render not deterministic");
    }

    // ---------------------------------------------------------------- spores rules
    {
        spores::Spores sp(4);
        spores::Knobs kn;
        const spores::Grains g0 = sp.grains(kn);
        CHECK(g0.size > 0.01f && g0.size < 0.9f && g0.density > 1.0f && g0.density <= 120.0f, "grains out of range");
        spores::Options o; o.style = spores::ST_SHIMMER;
        sp.step(o);
        CHECK(sp.grains(kn).pitchSet == spores::PS_SHIMMER && sp.lastStyle() == spores::ST_SHIMMER, "shimmer genes");
        kn.pitch = 0.0f;
        CHECK(sp.grains(kn).pitchSet == 0, "Pitch 0 = no pitched grains");
        spores::Spores a(8), b(8);
        spores::Options m; m.wild = 0.7f;
        for (int k = 0; k < 15; ++k) { a.step(m); b.step(m); }
        CHECK(a.state().g.ks == b.state().g.ks && a.state().g.ps == b.state().g.ps, "spores not deterministic");
        CHECK(a.back() && a.generation() == 14, "spores back");
    }

    // ---------------------------------------------------------------- spores in the engine (both sources)
    for (int src : {0, 2})
    {
        auto render = [src](bool so) {
            Engine e;
            e.prepare(44100.0, 256);
            e.setRealtime(false);
            e.params().set(P_SO_ON, so ? 1.0f : 0.0f);
            e.params().set(P_SO_SOURCE, (float)src);
            e.params().set(P_SO_TAIL, 0.6f);
            e.params().set(P_SO_FEEDBACK, 0.4f);
            std::vector<float> L, R, l(256), r(256);
            Transport tr = transport();
            MidiMsg mo = on(48), mf = off(48);
            for (int b = 0; b < 300; ++b)
            {
                const bool ev = b == 2 || b == 120;
                e.process(l.data(), r.data(), 256, b == 2 ? &mo : b == 120 ? &mf : nullptr, ev ? 1 : 0, tr);
                e.collectGarbage();
                L.insert(L.end(), l.begin(), l.end()); R.insert(R.end(), r.begin(), r.end());
            }
            return std::make_tuple(L, R, e.sporesInfo());
        };
        auto [l0, r0, i0] = render(false);
        auto [l1, r1, i1] = render(true);
        auto [l2, r2, i2] = render(true);
        CHECK(i1.active && i1.generation >= 1, "spores engine active %d gen %d", i1.active, i1.generation);
        double diff = 0, side = 0;
        for (size_t i = 0; i < l1.size(); ++i) { diff += std::fabs(l1[i] - l0[i]); side += std::fabs(l1[i] - r1[i]); }
        CHECK(diff > 1.0 && side > 0.5, "spores (source %d) changed nothing: diff %g side %g", src, diff, side);
        for (float x : l1) CHECK(std::isfinite(x) && std::fabs(x) < 4.0f, "spores output bad");
        CHECK(l1 == l2, "spores render not deterministic");
    }

    // ---------------------------------------------------------------- virus rules
    {
        virus::Virus v(2);
        v.step(0, 0.0f, 0.0f);
        for (float c : v.current().c) CHECK(std::fabs(c - 0.5f) < 1e-6f, "Variation 0 = the same case every time");
        virus::Virus a(6), b(6);
        for (int k = 0; k < 10; ++k) { a.step(3, 0.8f, 0.2f); b.step(3, 0.8f, 0.2f); }
        bool same = true;
        for (int k = 0; k < 11; ++k) same = same && a.current().c[k] == b.current().c[k];
        CHECK(same && a.generation() == 10, "virus cases not deterministic");
        CHECK(a.back() && a.generation() == 9, "virus back");
        // the spectral infection: none at zero infection, a change at full, level matched, finite in every mode
        float hA[virus::kH + 2] = {}, hP[virus::kH + 2] = {}, vA[virus::kH + 2] = {}, vP[virus::kH + 2] = {}, oA[virus::kH + 2], oP[virus::kH + 2], sub[17];
        for (int h = 1; h <= virus::kH; ++h) { hA[h] = 0.6f / (float)h; hP[h] = 0.3f * (float)h; }
        virus::Infection::builtinDna(virus::DNA_VOCAL, vA);
        double e0 = 0;
        for (int h = 1; h <= virus::kH; ++h) e0 += (double)hA[h] * hA[h];
        for (int mode = 0; mode < virus::kNumModes; ++mode)
        {
            virus::Infection inf;
            virus::Settings st; st.mode = mode;
            virus::Case cs;
            inf.update(hA, hP, vA, vP, 0.0f, cs, st, 0.02f, oA, oP, sub);
            double dz = 0;
            for (int h = 1; h <= virus::kH; ++h) dz += std::fabs(oA[h] - hA[h]);
            if (mode != virus::MD_DECAYING) CHECK(dz < 1e-3, "mode %d changes the host at zero infection (%g)", mode, dz);
            double d1 = 0, e1 = 0;
            for (int k = 0; k < 40; ++k) inf.update(hA, hP, vA, vP, 1.0f, cs, st, 0.02f, oA, oP, sub);
            for (int h = 1; h <= virus::kH; ++h) { CHECK(std::isfinite(oA[h]) && oA[h] >= 0.0f && std::isfinite(oP[h]), "mode %d not finite", mode); d1 += std::fabs(oA[h] - hA[h]); e1 += (double)oA[h] * oA[h]; }
            for (int k = 1; k <= 15; k += 2) e1 += (double)sub[k] * sub[k];
            CHECK(d1 > 0.02, "mode %d does nothing at full infection (%g)", mode, d1);
            CHECK(e1 > e0 * 0.05 && e1 < e0 * 8.0, "mode %d level %g vs %g", mode, e1, e0);
            if (mode == virus::MD_SUBHARMONIC) CHECK(sub[1] > 0.0f, "subharmonic has no sub");
        }
    }

    // ---------------------------------------------------------------- virus in the engine (alone, and on a Genetic organism)
    for (int withGen : {0, 1})
    {
        auto render = [withGen](bool vi, std::vector<float>* infection) {
            Engine e;
            e.prepare(44100.0, 256);
            e.setRealtime(false);
            e.params().set(P_GA_ON, withGen ? 1.0f : 0.0f);
            e.params().set(P_VI_ON, vi ? 1.0f : 0.0f);
            e.params().set(P_VI_MODE, (float)virus::MD_RESONANT);
            e.params().set(P_VI_INFECT, 1.0f);
            e.params().set(P_VI_INC, 0.3f);
            e.params().set(P_VI_REC, 0.5f);
            std::vector<float> L, l(256), r(256);
            Transport tr = transport();
            MidiMsg m = on(48);
            for (int b = 0; b < 260; ++b)
            {
                e.process(l.data(), r.data(), 256, b == 2 ? &m : nullptr, b == 2 ? 1 : 0, tr);
                e.collectGarbage();
                L.insert(L.end(), l.begin(), l.end());
                if (infection) infection->push_back(e.virusInfo().infection);
            }
            return std::make_pair(L, e.virusInfo());
        };
        std::vector<float> inf;
        auto [l0, i0] = render(false, nullptr);
        auto [l1, i1] = render(true, &inf);
        auto [l2, i2] = render(true, nullptr);
        CHECK(i1.active && i1.generation == 1, "virus engine (genetic %d): active %d gen %d", withGen, i1.active, i1.generation);
        float peak = 0;
        for (float x : inf) peak = std::max(peak, x);
        CHECK(peak > 0.8f && inf.back() < peak * 0.5f, "infection course (genetic %d): peak %g end %g", withGen, peak, inf.back());
        double diff = 0;
        for (size_t i = 0; i < l1.size(); ++i) diff += std::fabs(l1[i] - l0[i]);
        CHECK(diff / (double)l1.size() > 1e-3, "virus changed nothing (genetic %d)", withGen);
        for (float x : l1) CHECK(std::isfinite(x) && std::fabs(x) < 4.0f, "virus output bad");
        CHECK(l1 == l2, "virus render not deterministic (genetic %d)", withGen);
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
        e.params().set(P_MT_ON, 1.0f);
        e.params().set(P_MT_CLOCK, (float)gen::CK_FREE);
        e.params().set(P_MT_RATE, 20.0f);
        for (int m : {(int)P_SO_ON, (int)P_SW_ON, (int)P_VI_ON}) e.params().set(m, 1.0f);
        e.params().set(P_VI_CLOCK, (float)gen::CK_FREE); e.params().set(P_VI_RATE, 20.0f);
        e.params().set(P_SO_CLOCK, (float)gen::CK_FREE); e.params().set(P_SO_RATE, 20.0f);
        e.params().set(P_SW_CLOCK, (float)gen::CK_FREE); e.params().set(P_SW_RATE, 20.0f);
        std::atomic<bool> stop{false};
        std::thread ui([&] {
            int k = 0;
            while (!stop.load())
            {
                e.collectGarbage();
                (void)e.spliceInfo(); (void)e.replayInfo(); (void)e.lightMonitor(); (void)e.mitosisInfo();
                if (k % 11 == 0) e.mitosisCommand(MC_STEP);
                (void)e.swarmInfo(); (void)e.sporesInfo(); (void)e.virusInfo();
                if (k % 17 == 0) e.params().set(P_VI_MODE, (float)(k % 12));
                if (k % 9 == 0) e.mutatorCommand(MUT_SWARM, MCMD_STEP);
                if (k % 10 == 0) e.mutatorCommand(MUT_SPORES, MCMD_STEP);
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
