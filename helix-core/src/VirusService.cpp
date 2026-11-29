// MUTATOR X: the Virus's service (non-real-time, run by Engine::collectGarbage under nrt_).
//
//  serviceVirus()  - clock ticks -> a new CASE (Variation), key presses restart the note clock, and the COURSE of the
//                    infection (Each Note: spreads over Incubation, recovers over Recovery or never; Steady; Waves at
//                    Pace; Relapse: comes back weaker each time), times Infect.
//  infectGenome()  - called by serviceGenetics for the target slot: the host (the slot's Genetic organism, or the
//                    loaded table at its position) and the virus DNA (the other oscillator, or a built-in spectrum)
//                    -> virus::Infection -> the infected genome (the Subharmonic mode doubles it: two cycles).
//  pushGenome()    - [the playing generation, the new one] as a 2-frame table, crossfaded in by the audio thread.
#include "helix/Engine.h"
#include "MutatorUtil.h"
#include <algorithm>
#include <cmath>

namespace helix {

using namespace mutil;

VirusInfo Engine::virusInfo() const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    VirusInfo i;
    i.active = viActive_;
    i.generation = virus_.generation();
    i.lastStyle = virus_.lastMode();
    i.infection = viHeard_;
    i.stage = viStage_;
    for (int h = 0; h <= virus::kH; ++h) { i.hostA[h] = viLastHost_[h]; i.infectedA[h] = viLastOut_[h]; }
    return i;
}

void Engine::serviceVirus()
{
    const bool on = params_.getBool(P_VI_ON);
    const uint32_t seed = (uint32_t)std::max(1, params_.getInt(P_VI_SEED));
    const uint32_t ticks = mutTicks_[MUT_VIRUS].load(std::memory_order_relaxed);
    const double now = nowSec();
    const float dt = (float)std::max(0.0, std::min(0.25, now - viLastT_));
    viLastT_ = now;
    if (!on)
    {
        viActive_ = false;
        viTarget_ = -1;
        viTicksSeen_ = ticks;
        viI_ = 0.0f; viHeard_ = 0.0f; viStage_ = 0;
        mutCmd_[MUT_VIRUS].store(0, std::memory_order_relaxed);
        return;
    }
    bool newCase = false;
    if (!viActive_ || seed != viSeedSeen_)
    {
        virus_.setSeed(seed);
        virus_.reset();
        infection_.reset();
        viSeedSeen_ = seed;
        if (!viActive_) viTicksSeen_ = ticks;
        viActive_ = true;
        viI_ = 0.0f;
        viStage_ = 1; viRl_ = 1.0f;
    }
    viTarget_ = params_.getInt(P_VI_TARGET);
    const gen::Intensity k = gen::intensity(params_.getInt(P_MUT_INT));
    const int mode = params_.getInt(P_VI_MODE);
    const float var = std::min(1.0f, params_.get(P_VI_VAR) * k.d);
    const int cmd = mutCmd_[MUT_VIRUS].exchange(0, std::memory_order_acq_rel);
    if (cmd & MCMD_RESET) { virus_.reset(); infection_.reset(); viI_ = 0.0f; newCase = true; }
    if (cmd & MCMD_BACK) { if (virus_.back()) newCase = true; }
    if (cmd & MCMD_STEP) { virus_.step(mode, var, k.w); newCase = true; mutatorStepped(MUT_VIRUS); }
    if (ticks != viTicksSeen_)
    {
        viTicksSeen_ = ticks;
        if (replayOwns(MUT_VIRUS))
        {
            if (params_.getInt(P_RP_TIMING) == 1 && gateHeldA_.load(std::memory_order_relaxed) > 0) { replayAdvance(MUT_VIRUS); newCase = true; }
        }
        else if (!params_.getBool(P_VI_FREEZE)) { virus_.step(mode, var, k.w); newCase = true; mutatorStepped(MUT_VIRUS); }
    }
    if (rpVirusDirty_) { newCase = true; rpVirusDirty_ = false; }
    // a key press restarts the note clock, the cluster motion and the Random DNA (repeatable per case)
    const uint32_t serial = noteOnSerial_.load(std::memory_order_relaxed);
    if (serial != viSerialSeen_) { viSerialSeen_ = serial; infection_.noteOn(virus_.current()); }
    if (newCase) { viStage_ = 1; viRl_ = 1.0f; }

    // ---- the COURSE of the infection ----
    const float inc = virus::incubationSeconds(params_.get(P_VI_INC)), rec = virus::recoverySeconds(params_.get(P_VI_REC));
    const bool chronic = rec >= 30.0f;
    const float ka = 1.0f - std::exp(-dt / std::max(0.005f, inc * 0.3f)), kr = 1.0f - std::exp(-dt / std::max(0.02f, rec * 0.3f));
    switch (params_.getInt(P_VI_COURSE))
    {
        case virus::CO_STEADY: viI_ += (1.0f - viI_) * ka; viStage_ = 4; break;
        case virus::CO_WAVES:
        {
            const float hz = 0.05f * std::pow(2.0f, params_.get(P_VI_PACE) * 8.0f);
            viWp_ += hz * dt;
            viWp_ -= std::floor(viWp_);
            viI_ += (0.5f - 0.5f * std::cos(6.283185307f * viWp_) - viI_) * std::min(1.0f, ka * 4.0f);
            viStage_ = 4;
            break;
        }
        default:   // Each Note, Relapse (it comes back, weaker each time)
        {
            const float tg = viRl_;
            if (viStage_ == 1) { viI_ += (tg - viI_) * ka; if (std::fabs(tg - viI_) < tg * 0.03f + 1e-4f) viStage_ = chronic ? 3 : 2; }
            else if (viStage_ == 2)
            {
                viI_ += (0.0f - viI_) * kr;
                if (params_.getInt(P_VI_COURSE) == virus::CO_RELAPSE && viRl_ > 0.15f && viI_ < tg * 0.2f) { viRl_ *= 0.7f; viStage_ = 1; }
            }
            break;
        }
    }
    if (!std::isfinite(viI_)) viI_ = 0.0f;
    viHeard_ = std::max(0.0f, std::min(1.0f, viI_ * params_.get(P_VI_INFECT)));
    if (viStage_ == 2 && viI_ < 0.02f) viStage_ = 0;
}

bool Engine::infectGenome(int s, const gen::Genome& host, gen::Genome& out)
{
    if (!viActive_ || viTarget_ != s) return false;
    // about 50 updates a second (MUTATOR: every 512 samples), each crossfaded in over 20 ms
    const double now = nowSec();
    if (viLastUpd_[s] >= 0.0 && now - viLastUpd_[s] < 0.02) return false;
    const float dtU = viLastUpd_[s] < 0.0 ? 0.02f : (float)std::min(0.25, now - viLastUpd_[s]);
    viLastUpd_[s] = now;
    // the virus DNA
    float hA[virus::kH + 2] = {}, hP[virus::kH + 2] = {}, vA[virus::kH + 2] = {}, vP[virus::kH + 2] = {}, oA[virus::kH + 2] = {}, oP[virus::kH + 2] = {}, sub[17] = {};
    for (int h = 1; h <= virus::kH; ++h) { hA[h] = host.amp[h]; hP[h] = host.ph[h]; }
    const int dna = params_.getInt(P_VI_DNA);
    if (dna == virus::DNA_OTHER)
    {
        const int o = 1 - s;
        const float pos = params_.get(P_A_POS + (o == 0 ? 0 : (P_B_ON - P_A_ON)));
        if (source_[o])
        {
            uint64_t key = fnv(fnv(14695981039346656037ull, (uint64_t)(uintptr_t)source_[o].get()), (uint64_t)std::lround(pos * 512.0f));
            if (key != viDnaKey_)
            {
                std::vector<float> cyc((size_t)gen::kCycle);
                cycleAt(*source_[o], pos, cyc.data());
                gen::analyse(cyc.data(), viDna_);
                viDnaKey_ = key;
            }
            for (int h = 1; h <= virus::kH; ++h) { vA[h] = viDna_.amp[h]; vP[h] = viDna_.ph[h]; }
        }
    }
    else if (dna == virus::DNA_RANDOM) { const float* r = infection_.randomDna(); for (int h = 1; h <= virus::kH; ++h) vA[h] = r[h]; }
    else virus::Infection::builtinDna(dna, vA);

    virus::Settings st;
    st.mode = params_.getInt(P_VI_MODE);
    st.dna = dna;
    st.pos = params_.get(P_VI_POS); st.width = params_.get(P_VI_WIDTH); st.res = params_.get(P_VI_RES);
    st.motion = params_.get(P_VI_MOTION); st.protect = params_.get(P_VI_PROTECT); st.smooth = params_.get(P_VI_SMOOTH);
    st.damp = params_.get(P_VI_DAMP); st.spread = params_.get(P_VI_SPREAD); st.coherence = params_.get(P_VI_COHERENCE);
    st.memory = params_.get(P_VI_MEMORY); st.mix = params_.get(P_VI_MIX); st.incubation = params_.get(P_VI_INC);
    st.bpm = mon_[7].load(std::memory_order_relaxed);
    st.noteHz = newestHz_.load(std::memory_order_relaxed);
    infection_.update(hA, hP, vA, vP, viHeard_, virus_.current(), st, std::max(1e-3f, dtU), oA, oP, sub);
    for (int h = 0; h <= virus::kH; ++h) { viLastHost_[h] = hA[h]; viLastOut_[h] = oA[h]; }

    out = host;
    for (int h = 1; h <= virus::kH; ++h) { out.amp[h] = oA[h]; out.ph[h] = oP[h]; }
    if (st.mode == virus::MD_SUBHARMONIC)
    {
        // two cycles in one frame: harmonic h of the note -> 2h of the frame, the half-harmonics on the odd ones
        gen::Genome two;
        for (int h = 0; h <= gen::kHarmonics; ++h) { two.amp[h] = 0.0f; two.ph[h] = 0.0f; }
        for (int h = 1; 2 * h <= gen::kHarmonics; ++h) { two.amp[2 * h] = out.amp[h]; two.ph[2 * h] = out.ph[h]; }
        for (int k = 1; k <= 15; k += 2) two.amp[k] = sub[k];
        out = two;
    }
    return true;
}

void Engine::pushGenome(int s, const gen::Genome& cur, float gain, const char* name)
{
    GenSlot& g = *gen_[s];
    const bool oct = viActive_ && viTarget_ == s && params_.getInt(P_VI_MODE) == virus::MD_SUBHARMONIC;
    std::vector<float> frames((size_t)(2 * gen::kCycle));
    // crossfade from what is playing, unless it was the other cycle length (Subharmonic on / off)
    gen::reconstruct(g.havePushed && g.pushedOct == oct ? g.pushed : cur, frames.data());
    gen::reconstruct(cur, frames.data() + gen::kCycle);
    for (int f = 0; f < 2; ++f)
    {
        float* c = frames.data() + f * gen::kCycle;
        const float pk = peakOf(c, gen::kCycle) * gain;   // a generation whose phases pile up is limited
        const float k = pk > 1.5f ? gain * 1.5f / pk : gain;
        for (int i = 0; i < gen::kCycle; ++i) c[i] *= k;
    }
    auto table = Wavetable::fromFrames(frames.data(), 2, gen::kCycle, name, false);
    if (table && pushTableLocked(s, table, true, oct))
    {
        g.pushed = cur;
        g.pushedOct = oct;
        g.havePushed = true;
        g.dirty = false;
        genSettled_[s].store(false, std::memory_order_release);
    }
}

} // namespace helix
