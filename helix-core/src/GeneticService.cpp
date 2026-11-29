// MUTATOR X: the genetic oscillator's service, run by Engine::collectGarbage() on a non-audio thread.
//
// Per oscillator slot, when "Genetic" is on:
//   1. Parents. Parent A is the loaded table at the oscillator's WT position (two frames interpolated); Parent B is
//      the other oscillator's table, the table's last frame, a built-in spectrum or nothing. Their DNA is crossed
//      (Crossover / Cross Amt / Split, seeded) into the ancestor. When the parents change, the organism keeps its
//      evolution but is now pulled towards the new ancestor (generation 0 simply restarts from it, so with no
//      evolution the genetic oscillator plays the crossover child directly). A new Seed restarts the evolution.
//   2. Evolution. The audio thread counts clock ticks (Free rate, Tempo division, Note On); each tick here is one
//      generation (Evolve depth, Mutation type, Stability, Bass Lock), once the previous generation's crossfade has
//      finished (so ticks that arrive faster than Gen Morph merge into one). Freeze and Max Gens stop it.
//   3. Hand-over. The playing table becomes [previous generation, current generation], rebuilt with the usual
//      band-limited mip levels (Wavetable::fromFrames) and passed through the lock-free queue; the voices
//      crossfade from frame 0 to frame 1 over Gen Morph, phase-continuously (the oscillators keep their phase).
// Level: every generation has the ancestor's energy (gen::sanitise) and the slot's fixed gain (from the ancestor's
// peak), so a new generation never jumps in level.
#include "helix/Engine.h"
#include "helix/Genetics.h"
#include "helix/ModSystem.h"
#include "helix/WavIO.h"
#include "MutatorUtil.h"
#include <algorithm>
#include <cmath>

namespace helix {

using namespace mutil;

// --------------------------------------------------------------------------------- non-real-time entry points

WavetablePtr Engine::sourceTable(int slot) const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    return (slot >= 0 && slot < kNumTableSlots) ? source_[slot] : nullptr;
}

void Engine::geneticCommand(int slot, int commands)
{
    if (slot < 0 || slot >= kNumTableSlots) return;
    genCmd_[slot].fetch_or(commands, std::memory_order_acq_rel);
}

GeneticInfo Engine::geneticInfo(int slot) const
{
    GeneticInfo g;
    if (slot < 0 || slot >= kNumTableSlots) return g;
    g.active = genActive_[slot].load(std::memory_order_relaxed);
    g.generation = genGeneration_[slot].load(std::memory_order_relaxed);
    g.activity = genStepDist_[slot].load(std::memory_order_relaxed);
    g.drift = genDriftNow_[slot].load(std::memory_order_relaxed);
    g.lastType = genLastType_[slot].load(std::memory_order_relaxed);
    g.captured = genCaptured_[slot].load(std::memory_order_relaxed);
    return g;
}

bool Engine::geneticState(int slot, gen::Genome& ancestor, gen::Genome& current, uint32_t& rngState) const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    if (slot < 0 || slot >= kNumTableSlots || !gen_[slot]->active) return false;
    ancestor = gen_[slot]->org.ancestor();
    current = gen_[slot]->org.current();
    rngState = gen_[slot]->org.rngState();
    return true;
}

void Engine::restoreGeneticState(int slot, const gen::Genome& ancestor, const gen::Genome& current, uint32_t rngState)
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    if (slot < 0 || slot >= kNumTableSlots) return;
    GenSlot& g = *gen_[slot];
    g.rAnc = ancestor; g.rCur = current; g.rRng = rngState;
    g.pendingRestore = true;
    g.key = 0;   // re-derive the parents at the next service, then apply the saved state
}

std::vector<float> Engine::geneticCapture(int slot) const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    if (slot < 0 || slot >= kNumTableSlots) return {};
    return gen_[slot]->capture;
}

bool Engine::exportGeneticCapture(int slot, const std::string& path, std::string* error) const
{
    std::vector<float> frames = geneticCapture(slot);
    if (frames.empty()) { if (error) *error = "nothing captured"; return false; }
    // Each frame without DC, the whole table normalised to a peak of 0.99: a standalone wavetable for any synth.
    const size_t nf = frames.size() / gen::kCycle;
    for (size_t f = 0; f < nf; ++f)
    {
        float* c = frames.data() + f * gen::kCycle;
        double dc = 0.0;
        for (int i = 0; i < gen::kCycle; ++i) dc += c[i];
        dc /= gen::kCycle;
        for (int i = 0; i < gen::kCycle; ++i) c[i] -= (float)dc;
    }
    const float pk = peakOf(frames.data(), (int)frames.size());
    if (pk > 1e-9f) for (float& v : frames) v *= 0.99f / pk;
    if (!writeWavFile(path, frames.data(), frames.size(), 1, 44100, true)) { if (error) *error = "could not write " + path; return false; }
    return true;
}

// ------------------------------------------------------------------------------------------ table hand-over

void Engine::retireLocked()
{
    TableHandle h;
    while (retired_.pop(h)) h.ptr.reset();
}

bool Engine::pushTableLocked(int slot, WavetablePtr table, bool genetic, bool octDown)
{
    retireLocked();
    TableHandle h{table, slot, genetic, octDown};
    if (!pending_.push(std::move(h))) return false;
    uiTables_[slot] = std::move(table);
    return true;
}

// --------------------------------------------------------------------------------------- audio-thread clock

// Called once per control block (audio thread): counts evolution ticks, ramps the generation crossfade and
// fills the context's genetic fields.
void Engine::geneticClock(int n)
{
    const float sr = (float)sampleRate_;
    const float dt = (float)n / sr;
    {
        // LFO 1 cycle and Performer 1 step / loop events for the mutator clocks
        const float ph = ctx_.lfoFreePhase[0];
        evLfo_ = ph < lastLfoPh_;
        lastLfoPh_ = ph;
        const long long pn = (long long)std::floor(performerSteps(ctx_.p, 0, ownBeats_));
        evPerfStep_ = lastPerfN_ >= 0 && pn != lastPerfN_;
        const int step = performerStepAt(ctx_.p, 0, pn);
        evPerfLoop_ = evPerfStep_ && step <= lastPerfStep_;
        lastPerfStep_ = step;
        lastPerfN_ = pn;
    }
    for (int s = 0; s < kNumTableSlots; ++s)
    {
        const float* p = ctx_.p;
        const bool on = p[gp(s, P_GA_ON)] >= 0.5f;
        // crossfade previous -> current generation
        const float vm = slotMorphMs_[s].load(std::memory_order_relaxed);
        const float morphMs = vm > 0.0f ? vm : std::max(1.0f, p[gp(s, P_GA_MORPH)]);
        ctx_.genOn[s] = genPlaying_[s];
        ctx_.genMorph0[s] = genMorph_[s];
        if (genPlaying_[s] && genMorph_[s] < 1.0f)
        {
            genMorph_[s] = std::min(1.0f, genMorph_[s] + (float)n / (morphMs * 0.001f * sr));
            if (genMorph_[s] >= 1.0f) genSettled_[s].store(true, std::memory_order_release);
        }
        ctx_.genMorph1[s] = genMorph_[s];
        // mutation activity: a spike on each new generation, decaying over about half a second
        const int g = genGeneration_[s].load(std::memory_order_relaxed);
        genAct_[s] *= std::exp(-dt / 0.5f);
        if (g != genSeenGeneration_[s])
        {
            genSeenGeneration_[s] = g;
            genAct_[s] = std::min(1.0f, genAct_[s] * 0.5f + 4.0f * genStepDist_[s].load(std::memory_order_relaxed));
        }
        ctx_.genActivity[s] = on ? genAct_[s] : 0.0f;
        ctx_.genDrift[s] = on ? genDriftNow_[s].load(std::memory_order_relaxed) : 0.0f;
        // evolution clock (Every / Chance: MUTATOR X 0.2.0)
        if (!on || p[gp(s, P_GA_FREEZE)] >= 0.5f) { mclk_[s].lastDiv = -1; continue; }
        const int every = (int)p[s == 0 ? P_GA_EVERY : P_GB_EVERY];
        const float chance = p[s == 0 ? P_GA_CHANCE : P_GB_CHANCE];
        const int t = mutClockTicks(s, (int)p[gp(s, P_GA_CLOCK)], p[gp(s, P_GA_RATE)], (int)p[gp(s, P_GA_DIV)], every, chance, dt);
        if (t > 0) genTicks_[s].fetch_add((uint32_t)t, std::memory_order_relaxed);
    }

    // ---- the other mutators' clocks: one routine for all of them (MutatorKit's table) ----
    const float* p = ctx_.p;
    for (int m = MUT_SPLICE; m < kNumMutators; ++m)
    {
        const MutClockParams& c = mutClockParams(m);
        if (p[c.on] >= 0.5f && p[c.freeze] < 0.5f)
        {
            const int t = mutClockTicks(m, (int)p[c.clock], p[c.rate], (int)p[c.div], (int)p[c.every], p[c.chance], dt);
            if (t > 0) mutTicks_[m].fetch_add((uint32_t)t, std::memory_order_relaxed);
        }
        else mclk_[m].lastDiv = -1;
    }

    // ---- splice: the pattern hand-over with a glide from the previous pattern ----
    splice::Pattern fresh;
    if (spHand_.take(fresh))
    {
        if (spHave_)
        {
            spPrev_ = spCur_;   // (mid-glide the new glide starts from the newer pattern, as on the module)
            spXf_ = 0.0f;
        }
        else { spPrev_ = fresh; spXf_ = 1.0f; }
        spCur_ = fresh;
        spHave_ = true;
    }
    const bool spOn = p[P_SP_ON] >= 0.5f && spHave_;
    ctx_.spTarget = spOn ? (int)p[P_SP_TARGET] : -1;
    ctx_.spCur = &spCur_;
    ctx_.spPrev = &spPrev_;
    ctx_.spXf0 = spXf_;
    if (spXf_ < 1.0f) spXf_ = std::min(1.0f, spXf_ + (float)n / (std::max(1.0f, p[P_SP_GLIDE]) * 0.001f * sr));
    ctx_.spXf1 = spXf_;
    if (!spOn) spHave_ = spHave_ && p[P_SP_ON] >= 0.5f;

    // ---- mitosis: the new colony, and every cell gliding to its new place ----
    mtHand_.take(mtGoal_);
    {
        mitosis::Colony& c = ctx_.mtCells;
        // MUTATOR: per sample k = 1 - exp(-1 / (glide * sr * 0.33)); here once per block
        const float k = 1.0f - std::exp(-(float)n / (std::max(0.005f, p[P_MT_GLIDE] * 0.001f) * sr * 0.33f));
        for (int i = 0; i < mitosis::kMaxCells; ++i)
        {
            c.det[i] += (mtGoal_.det[i] - c.det[i]) * k;
            c.pan[i] += (mtGoal_.pan[i] - c.pan[i]) * k;
            c.lvl[i] += (mtGoal_.lvl[i] - c.lvl[i]) * k;
            mtShown_[i].store(c.det[i], std::memory_order_relaxed);
            mtShown_[mitosis::kMaxCells + i].store(c.pan[i], std::memory_order_relaxed);
            mtShown_[2 * mitosis::kMaxCells + i].store(c.lvl[i], std::memory_order_relaxed);
        }
        ctx_.mtTarget = p[P_MT_ON] >= 0.5f ? (int)p[P_MT_TARGET] : -1;
    }

    // ---- swarm: the new voices, and every voice gliding to its new place (MUTATOR: once per sample) ----
    swHand_.take(swGoal_);
    {
        swarm::Voices& v = ctx_.swVoices;
        const float k = 1.0f - std::exp(-(float)n / (std::max(0.005f, p[P_SW_GLIDE] * 0.001f) * sr * 0.33f));
        for (int i = 0; i < swarm::kMaxVoices; ++i)
        {
            v.ratio[i] += (swGoal_.ratio[i] - v.ratio[i]) * k;
            v.level[i] += (swGoal_.level[i] - v.level[i]) * k;
            v.pan[i] += (swGoal_.pan[i] - v.pan[i]) * k;
            v.wave[i] += (swGoal_.wave[i] - v.wave[i]) * k;
            v.src[i] = swGoal_.src[i];
            swShown_[i].store(v.ratio[i], std::memory_order_relaxed);
            swShown_[swarm::kMaxVoices + i].store(v.level[i], std::memory_order_relaxed);
            swShown_[2 * swarm::kMaxVoices + i].store(v.pan[i], std::memory_order_relaxed);
            swShown_[3 * swarm::kMaxVoices + i].store(v.wave[i], std::memory_order_relaxed);
        }
        ctx_.swTarget = p[P_SW_ON] >= 0.5f ? (int)p[P_SW_TARGET] : -1;
    }

    // ---- clock events are consumed once per block ----
    evNoteOn_ = evNoteOff_ = evNewNote_ = 0;
    samplesDone_.fetch_add((uint64_t)n, std::memory_order_relaxed);
}

// ------------------------------------------------------------------------------------------------- service

void Engine::serviceGenetics()
{
    for (int s = 0; s < kNumTableSlots; ++s)
    {
        GenSlot& g = *gen_[s];
        const bool on = params_.getBool(gp(s, P_GA_ON));
        const bool vir = viActive_ && viTarget_ == s;
        slotMorphMs_[s].store(vir ? 20.0f : 0.0f, std::memory_order_relaxed);
        if (!vir) viLastUpd_[s] = -1.0;
        if (!on && vir && source_[s])
        {
            // VIRUS without Genetic: the host is the loaded table at the oscillator's position
            if (g.active) { g.active = false; g.key = 0; }
            const float pos = params_.get(P_A_POS + (s == 0 ? 0 : (P_B_ON - P_A_ON)));
            const uint64_t key = fnv(fnv(1469598103934665603ull, (uint64_t)(uintptr_t)source_[s].get()), (uint64_t)std::lround(pos * 512.0f));
            if (key != viHostKey_[s])
            {
                std::vector<float> cyc((size_t)gen::kCycle);
                cycleAt(*source_[s], pos, cyc.data());
                gen::analyse(cyc.data(), viHost_[s]);
                g.gain = 1.0f / std::max(0.05f, peakOf(cyc.data(), gen::kCycle));
                viHostKey_[s] = key;
            }
            gen::Genome out;
            if (infectGenome(s, viHost_[s], out)) pushGenome(s, out, g.gain, s == 0 ? "Virus A" : "Virus B");
            g.infected = true;
            genActive_[s].store(false, std::memory_order_relaxed);
            g.ticksSeen = genTicks_[s].load(std::memory_order_relaxed);
            genCmd_[s].store(0, std::memory_order_relaxed);
            continue;
        }
        if (!on)
        {
            if (g.active || g.infected)
            {
                if (!source_[s] || pushTableLocked(s, source_[s], false))
                {
                    g.active = false; g.infected = false; g.havePushed = false; g.key = 0; viHostKey_[s] = 0;
                }
            }
            genActive_[s].store(false, std::memory_order_relaxed);
            g.ticksSeen = genTicks_[s].load(std::memory_order_relaxed);
            genCmd_[s].store(0, std::memory_order_relaxed);
            continue;
        }
        if (!source_[s]) continue;

        // ---- settings (the modulatable ones as the newest voice hears them) ----
        auto live = [&](int idx) { return paramDef(idx).toPlain(liveNormalised(idx)); };
        const int o = s == 0 ? 0 : (P_B_ON - P_A_ON);
        const float posA = params_.get(P_A_POS + o);
        const int parentB = params_.getInt(gp(s, P_GA_PARENT));
        const int xmode = params_.getInt(gp(s, P_GA_XMODE));
        const float xamt = live(gp(s, P_GA_XAMT));
        const int split = params_.getInt(gp(s, P_GA_SPLIT));
        const uint32_t seed = (uint32_t)std::max(1, params_.getInt(gp(s, P_GA_SEED)));
        const int other = 1 - s;
        const float posOther = params_.get(P_A_POS + (other == 0 ? 0 : (P_B_ON - P_A_ON)));

        // ---- parents -> ancestor (only when something they depend on changed) ----
        uint64_t key = 14695981039346656037ull;
        key = fnv(key, (uint64_t)(uintptr_t)source_[s].get());
        key = fnv(key, (uint64_t)std::lround(posA * 512.0f));
        key = fnv(key, (uint64_t)parentB);
        if (parentB == gen::PB_OTHER_OSC)
        {
            key = fnv(key, (uint64_t)(uintptr_t)source_[other].get());
            key = fnv(key, (uint64_t)std::lround(posOther * 512.0f));
        }
        key = fnv(key, (uint64_t)xmode);
        key = fnv(key, (uint64_t)std::lround(xamt * 200.0f));
        key = fnv(key, (uint64_t)split);
        key = fnv(key, (uint64_t)seed);
        const bool first = !g.active;
        if (key != g.key || first)
        {
            std::vector<float> cyc((size_t)gen::kCycle);
            gen::Genome A, B, child;
            cycleAt(*source_[s], posA, cyc.data());
            gen::analyse(cyc.data(), A);
            bool haveB = true;
            switch (parentB)
            {
                case gen::PB_NONE: haveB = false; break;
                case gen::PB_OTHER_OSC:
                    if (source_[other]) { cycleAt(*source_[other], posOther, cyc.data()); gen::analyse(cyc.data(), B); }
                    else haveB = false;
                    break;
                case gen::PB_TABLE_END: cycleAt(*source_[s], 1.0f, cyc.data()); gen::analyse(cyc.data(), B); break;
                default: gen::builtinParent(parentB, B); break;
            }
            if (haveB)
            {
                gen::Rng xr(seed * 7919u + 11u);
                gen::crossover(A, B, xmode, xamt, split, xr, child);
            }
            else child = A;
            // fixed gain for this ancestor: its cycle peaks where a loaded table would (1.0)
            gen::reconstruct(child, cyc.data());
            g.gain = 1.0f / std::max(0.05f, peakOf(cyc.data(), gen::kCycle));

            if (g.pendingRestore)
            {
                g.org.setSeed(seed);
                g.org.setAncestor(child, false);
                g.org.restore(g.rAnc, g.rCur, g.rRng);
                g.pendingRestore = false;
            }
            else if (first || seed != g.seed)
            {
                g.org.setSeed(seed);
                g.org.setAncestor(child, false);
            }
            else
            {
                g.org.setAncestor(child, true);
                if (g.org.generation() == 0) g.org.reset();   // nothing evolved yet: follow the parents directly
            }
            g.seed = seed;
            g.key = key;
            g.dirty = true;
            if (first)
            {
                g.active = true;
                g.havePushed = false;
                g.ticksSeen = genTicks_[s].load(std::memory_order_relaxed);
                genSettled_[s].store(true, std::memory_order_release);
            }
        }

        // ---- commands and evolution ----
        gen::MutateOptions mo;
        const gen::Intensity mi = gen::intensity(params_.getInt(P_MUT_INT));
        mo.depth = live(gp(s, P_GA_EVOLVE)) * mi.d;
        mo.type = params_.getInt(gp(s, P_GA_TYPE));
        mo.stability = live(gp(s, P_GA_STAB)) * mi.s;
        mo.lock = std::min(gen::lockHarmonics(params_.getInt(gp(s, P_GA_LOCK))), mi.l);
        mo.wild = mi.w;
        const bool autoCap = params_.getBool(gp(s, P_GA_AUTOCAP));
        auto capture = [&]() {
            if ((int)(g.capture.size() / gen::kCycle) >= gen::kMaxCapture) return;
            const size_t at = g.capture.size();
            g.capture.resize(at + gen::kCycle);
            gen::reconstruct(g.org.current(), g.capture.data() + at);
            for (int i = 0; i < gen::kCycle; ++i) g.capture[at + (size_t)i] *= g.gain;
        };
        const int cmd = genCmd_[s].exchange(0, std::memory_order_acq_rel);
        if (cmd & GC_RESET) { g.org.reset(); g.dirty = true; }
        if (cmd & GC_BACK) { if (g.org.back()) g.dirty = true; }
        if (cmd & GC_STEP) { g.org.step(mo); g.dirty = true; mutatorStepped(s); if (autoCap) capture(); }
        if (cmd & GC_CLEAR_CAPTURE) g.capture.clear();
        if (cmd & GC_CAPTURE) capture();

        const uint32_t ticks = genTicks_[s].load(std::memory_order_relaxed);
        const bool frozen = params_.getBool(gp(s, P_GA_FREEZE));
        const int maxGen = params_.getInt(gp(s, P_GA_MAXGEN));
        if (ticks != g.ticksSeen && replayOwns(s))
        {
            g.ticksSeen = ticks;
            if (params_.getInt(P_RP_TIMING) == 1 && gateHeldA_.load(std::memory_order_relaxed) > 0) replayAdvance(s);
        }
        else if (ticks != g.ticksSeen)
        {
            if (frozen || (maxGen > 0 && g.org.generation() >= maxGen)) g.ticksSeen = ticks;
            else if (!g.dirty && (vir || genSettled_[s].load(std::memory_order_acquire)))
            {
                g.org.step(mo);
                g.ticksSeen = ticks;   // ticks that came in during the crossfade merge into this generation
                g.dirty = true;
                mutatorStepped(s);
                if (autoCap) capture();
            }
        }

        // ---- hand the new generation (infected, when the Virus is on this slot) to the audio thread ----
        if (vir)
        {
            gen::Genome out;
            if (infectGenome(s, g.org.current(), out)) pushGenome(s, out, g.gain, s == 0 ? "Genetic A" : "Genetic B");
            g.infected = true;
        }
        else
        {
            if (g.infected) { g.infected = false; g.dirty = true; }   // the virus has gone: the plain organism again
            if (g.dirty) pushGenome(s, g.org.current(), g.gain, s == 0 ? "Genetic A" : "Genetic B");
        }
        genActive_[s].store(true, std::memory_order_relaxed);
        genGeneration_[s].store(g.org.generation(), std::memory_order_relaxed);
        genStepDist_[s].store(g.org.lastDistance(), std::memory_order_relaxed);
        genDriftNow_[s].store(g.org.drift(), std::memory_order_relaxed);
        genLastType_[s].store(g.org.lastType(), std::memory_order_relaxed);
        genCaptured_[s].store((int)(g.capture.size() / gen::kCycle), std::memory_order_relaxed);
    }
}

} // namespace helix
