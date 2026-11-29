// MUTATOR X 0.2.0: the mutator clocks, the SPLICE mutator's service and the REPLAY recorder (MUTATOR v1).
//
//  * mutClockTicks() runs on the audio thread once per control block for each mutator (Genetic A, Genetic B,
//    Splice): it turns the chosen clock (Free, Tempo, Note On, Manual, Note Off, New Note, LFO, Perf Step,
//    Perf Loop, Random) into generation ticks, with Every (only each Nth event) and Chance (each event breeds with
//    that probability). The global Mutations setting speeds the Free / Random rates up and shortens Every.
//  * serviceSplice() runs with the genetic service (non-real-time, under nrt_): it steps the Splicer on ticks and
//    hands the pattern over through a triple buffer.
//  * serviceReplay() records what each mutator does during a note (always, for the last-note Lock, and on demand
//    for Record) and, while Replay is on, plays it back on every key press instead of mutating live.
#include "helix/Engine.h"
#include "MutatorUtil.h"
#include <algorithm>
#include <cmath>

namespace helix {

namespace {
const double kRpSyncBeats[8] = {0.0, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0};
constexpr int kMaxReplayEvents = 256;
constexpr double kMaxReplaySeconds = 60.0;
} // namespace

// ------------------------------------------------------------------------------------- clocks (audio thread)

int Engine::mutClockTicks(int m, int clock, float rate, int div, int every, float chance, float dt)
{
    MutClock& c = mclk_[m];
    const gen::Intensity k = gen::intensity((int)ctx_.p[P_MUT_INT]);
    const float hz = rate * k.q;
    every = std::max(0, std::min(gen::kNumEvery - 1, every - (k.q >= 4.0f ? 2 : k.q >= 2.0f ? 1 : 0)));
    if (clock == gen::CK_FREE)
    {
        c.acc += (double)hz * (double)dt;
        int n = 0;
        while (c.acc >= 1.0 && n < 4) { c.acc -= 1.0; ++n; }
        if (c.acc > 4.0) c.acc = 0.0;
        if (n && chance < 1.0f && c.rng.next() > chance) n = 0;
        return n;
    }
    int events = 0;
    switch (clock)
    {
        case gen::CK_TEMPO:
        {
            const double d = syncDivBeats(div);
            const long long kk = d > 0.0 ? (long long)std::floor(ownBeats_ / d) : 0;
            if (c.lastDiv >= 0 && kk != c.lastDiv) events = 1;
            c.lastDiv = kk;
            break;
        }
        case gen::CK_NOTE:      events = evNoteOn_; break;
        case gen::CK_NOTE_OFF:  events = evNoteOff_; break;
        case gen::CK_NEW_NOTE:  events = evNewNote_; break;
        case gen::CK_LFO:       events = evLfo_ ? 1 : 0; break;
        case gen::CK_PERF_STEP: events = evPerfStep_ ? 1 : 0; break;
        case gen::CK_PERF_LOOP: events = evPerfLoop_ ? 1 : 0; break;
        case gen::CK_RANDOM:    events = c.rng.next() < dt * hz ? 1 : 0; break;
        default: break;         // Manual
    }
    if (clock != gen::CK_TEMPO) c.lastDiv = -1;
    int n = 0;
    for (int e = 0; e < events && e < 8; ++e)
    {
        if (++c.evN >= gen::kEvery[every]) { c.evN = 0; if (chance >= 1.0f || c.rng.next() < chance) ++n; }
    }
    return n;
}

// ----------------------------------------------------------------------------------------------- splice

void Engine::spliceCommand(int commands) { spCmd_.fetch_or(commands, std::memory_order_acq_rel); }

SpliceInfo Engine::spliceInfo() const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    SpliceInfo i;
    i.active = spActive_;
    i.generation = splicer_.generation();
    i.slices = splicer_.slices();
    i.changed = splicer_.changed();
    i.lastStyle = splicer_.lastStyle();
    i.pattern = splicer_.pattern();
    return i;
}

void Engine::serviceSplice()
{
    const bool on = params_.getBool(P_SP_ON);
    const int slices = splice::kSlices[std::max(0, std::min(splice::kNumSliceChoices - 1, params_.getInt(P_SP_SLICES)))];
    const uint32_t seed = (uint32_t)std::max(1, params_.getInt(P_SP_SEED));
    const uint32_t ticks = mutTicks_[MUT_SPLICE].load(std::memory_order_relaxed);
    if (!on)
    {
        spActive_ = false;
        spTicksSeen_ = ticks;
        spCmd_.store(0, std::memory_order_relaxed);
        return;
    }
    bool dirty = !spActive_;
    if (!spActive_ || slices != spSlicesSeen_ || seed != spSeedSeen_)
    {
        splicer_.setSeed(seed);
        if (slices != splicer_.slices()) splicer_.setSlices(slices); else splicer_.reset();
        spSlicesSeen_ = slices;
        spSeedSeen_ = seed;
        dirty = true;
        if (!spActive_) spTicksSeen_ = ticks;
        spActive_ = true;
    }
    const gen::Intensity k = gen::intensity(params_.getInt(P_MUT_INT));
    splice::Options o;
    o.chop = std::min(2.5f, params_.get(P_SP_CHOP) * k.c);
    o.style = params_.getInt(P_SP_STYLE);
    o.ret = params_.get(P_SP_RETURN) * k.r;
    o.lock1 = params_.getBool(P_SP_LOCK1) && params_.getInt(P_MUT_INT) < 2;
    o.wild = k.w;
    const int cmd = spCmd_.exchange(0, std::memory_order_acq_rel);
    if (cmd & SC_RESET) { splicer_.reset(); dirty = true; }
    if (cmd & SC_BACK) { if (splicer_.back()) dirty = true; }
    if (cmd & SC_STEP) { splicer_.step(o); dirty = true; mutatorStepped(MUT_SPLICE); }
    if (ticks != spTicksSeen_)
    {
        const uint32_t n = std::min<uint32_t>(4, ticks - spTicksSeen_);
        spTicksSeen_ = ticks;
        if (replayOwns(MUT_SPLICE))
        {
            if (params_.getInt(P_RP_TIMING) == 1 && gateHeldA_.load(std::memory_order_relaxed) > 0) { replayAdvance(MUT_SPLICE); dirty = true; }
        }
        else if (!params_.getBool(P_SP_FREEZE))
        {
            for (uint32_t i = 0; i < n; ++i) { splicer_.step(o); mutatorStepped(MUT_SPLICE); }
            dirty = true;
        }
    }
    if (dirty || rpSpliceDirty_) { spHand_.publish(splicer_.pattern()); rpSpliceDirty_ = false; }
}

// ---------------------------------------------------------------------------------------------- mitosis

void Engine::mitosisCommand(int commands) { mtCmd_.fetch_or(commands, std::memory_order_acq_rel); }

MitosisInfo Engine::mitosisInfo() const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    MitosisInfo i;
    i.active = mtActive_;
    i.generation = cells_.generation();
    i.cells = cells_.cells();
    i.lastStyle = cells_.lastStyle();
    i.target = cells_.colony();
    for (int k = 0; k < mitosis::kMaxCells; ++k)
    {
        i.now.det[k] = mtShown_[k].load(std::memory_order_relaxed);
        i.now.pan[k] = mtShown_[mitosis::kMaxCells + k].load(std::memory_order_relaxed);
        i.now.lvl[k] = mtShown_[2 * mitosis::kMaxCells + k].load(std::memory_order_relaxed);
    }
    return i;
}

void Engine::serviceMitosis()
{
    const bool on = params_.getBool(P_MT_ON);
    const uint32_t seed = (uint32_t)std::max(1, params_.getInt(P_MT_SEED));
    const uint32_t ticks = mutTicks_[MUT_MITOSIS].load(std::memory_order_relaxed);
    if (!on)
    {
        if (mtActive_) { cells_.reset(); mtHand_.publish(cells_.colony()); }
        mtActive_ = false;
        mtTicksSeen_ = ticks;
        mtCmd_.store(0, std::memory_order_relaxed);
        return;
    }
    bool dirty = false;
    if (!mtActive_ || seed != mtSeedSeen_)
    {
        cells_.setSeed(seed);
        cells_.reset();
        mtSeedSeen_ = seed;
        dirty = true;
        if (!mtActive_) mtTicksSeen_ = ticks;
        mtActive_ = true;
    }
    const gen::Intensity k = gen::intensity(params_.getInt(P_MUT_INT));
    mitosis::Options o;
    o.max = mitosis::kCells[std::max(0, std::min(mitosis::kNumCellChoices - 1, params_.getInt(P_MT_CELLS)))];
    o.spread = mitosis::spreadSemis(params_.get(P_MT_SPREAD)) * k.d;
    o.width = params_.get(P_MT_WIDTH);
    o.merge = params_.get(P_MT_MERGE) * k.s;
    o.style = params_.getInt(P_MT_STYLE);
    o.oct = params_.getBool(P_MT_OCT);
    o.wild = k.w;
    const int cmd = mtCmd_.exchange(0, std::memory_order_acq_rel);
    if (cmd & MC_RESET) { cells_.reset(); dirty = true; }
    if (cmd & MC_BACK) { if (cells_.back()) dirty = true; }
    if (cmd & MC_STEP) { cells_.step(o); dirty = true; mutatorStepped(MUT_MITOSIS); }
    if (ticks != mtTicksSeen_)
    {
        const uint32_t n = std::min<uint32_t>(4, ticks - mtTicksSeen_);
        mtTicksSeen_ = ticks;
        if (replayOwns(MUT_MITOSIS))
        {
            if (params_.getInt(P_RP_TIMING) == 1 && gateHeldA_.load(std::memory_order_relaxed) > 0) { replayAdvance(MUT_MITOSIS); dirty = true; }
        }
        else if (!params_.getBool(P_MT_FREEZE))
        {
            for (uint32_t i = 0; i < n; ++i) { cells_.step(o); mutatorStepped(MUT_MITOSIS); }
            dirty = true;
        }
    }
    if (dirty || rpMitosisDirty_) { mtHand_.publish(cells_.colony()); rpMitosisDirty_ = false; }
}

// ------------------------------------------------------------------------------------------------ swarm

void Engine::mutatorCommand(int m, int commands)
{
    if (m >= 0 && m < kNumMutators) mutCmd_[m].fetch_or(commands, std::memory_order_acq_rel);
}

void Engine::mutateAll()
{
    for (int s = 0; s < kNumTableSlots; ++s) if (params_.getBool(mutil::gp(s, P_GA_ON))) geneticCommand(s, GC_STEP);
    if (params_.getBool(P_SP_ON)) spliceCommand(SC_STEP);
    if (params_.getBool(P_MT_ON)) mitosisCommand(MC_STEP);
    for (int m : {MUT_VIRUS, MUT_SPORES, MUT_SWARM}) if (params_.getBool(mutClockParams(m).on)) mutatorCommand(m, MCMD_STEP);
}

MutatorInfo Engine::mutatorInfo(int m) const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    MutatorInfo i;
    switch (m)
    {
        case MUT_SWARM: i.active = swActive_; i.generation = swarm_.generation(); i.lastStyle = swarm_.lastStyle(); break;
        case MUT_SPORES: i.active = soActive_; i.generation = spores_.generation(); i.lastStyle = spores_.lastStyle(); break;
        case MUT_VIRUS: i.active = viActive_; i.generation = virus_.generation(); i.lastStyle = virus_.lastMode(); break;
        default: break;
    }
    return i;
}

SwarmInfo Engine::swarmInfo() const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    SwarmInfo i;
    static_cast<MutatorInfo&>(i) = mutatorInfo(MUT_SWARM);
    swarm::Knobs kn;
    kn.voices = swarm::kVoices[std::max(0, std::min(swarm::kNumVoiceChoices - 1, params_.getInt(P_SW_VOICES)))];
    kn.span = params_.get(P_SW_SPAN); kn.scale = params_.getInt(P_SW_SCALE); kn.wave = params_.get(P_SW_WAVE);
    i.target = swarm_.voices(kn);
    for (int k = 0; k < swarm::kMaxVoices; ++k)
    {
        i.now.ratio[k] = swShown_[k].load(std::memory_order_relaxed);
        i.now.level[k] = swShown_[swarm::kMaxVoices + k].load(std::memory_order_relaxed);
        i.now.pan[k] = swShown_[2 * swarm::kMaxVoices + k].load(std::memory_order_relaxed);
        i.now.wave[k] = swShown_[3 * swarm::kMaxVoices + k].load(std::memory_order_relaxed);
    }
    return i;
}

void Engine::serviceSwarm()
{
    const bool on = params_.getBool(P_SW_ON);
    const uint32_t seed = (uint32_t)std::max(1, params_.getInt(P_SW_SEED));
    const uint32_t ticks = mutTicks_[MUT_SWARM].load(std::memory_order_relaxed);
    if (!on)
    {
        swActive_ = false;
        swTicksSeen_ = ticks;
        mutCmd_[MUT_SWARM].store(0, std::memory_order_relaxed);
        return;
    }
    bool dirty = false;
    if (!swActive_ || seed != swSeedSeen_)
    {
        swarm_.setSeed(seed);
        swarm_.reset();
        swSeedSeen_ = seed;
        dirty = true;
        if (!swActive_) swTicksSeen_ = ticks;
        swActive_ = true;
    }
    const gen::Intensity k = gen::intensity(params_.getInt(P_MUT_INT));
    swarm::Options o;
    o.style = params_.getInt(P_SW_STYLE);
    o.var = std::min(1.0f, params_.get(P_SW_VAR) * k.d);
    o.wild = k.w;
    const int cmd = mutCmd_[MUT_SWARM].exchange(0, std::memory_order_acq_rel);
    if (cmd & MCMD_RESET) { swarm_.reset(); dirty = true; }
    if (cmd & MCMD_BACK) { if (swarm_.back()) dirty = true; }
    if (cmd & MCMD_STEP) { swarm_.step(o); dirty = true; mutatorStepped(MUT_SWARM); }
    if (ticks != swTicksSeen_)
    {
        const uint32_t n = std::min<uint32_t>(4, ticks - swTicksSeen_);
        swTicksSeen_ = ticks;
        if (replayOwns(MUT_SWARM))
        {
            if (params_.getInt(P_RP_TIMING) == 1 && gateHeldA_.load(std::memory_order_relaxed) > 0) { replayAdvance(MUT_SWARM); dirty = true; }
        }
        else if (!params_.getBool(P_SW_FREEZE))
        {
            for (uint32_t i = 0; i < n; ++i) { swarm_.step(o); mutatorStepped(MUT_SWARM); }
            dirty = true;
        }
    }
    // the knobs that place the voices (Voices, Span, Scale, Wave) re-place them without a new generation
    swarm::Knobs kn;
    kn.voices = swarm::kVoices[std::max(0, std::min(swarm::kNumVoiceChoices - 1, params_.getInt(P_SW_VOICES)))];
    kn.span = params_.get(P_SW_SPAN); kn.scale = params_.getInt(P_SW_SCALE); kn.wave = params_.get(P_SW_WAVE);
    const uint64_t key = ((uint64_t)kn.voices << 40) ^ ((uint64_t)std::lround(kn.span * 1000.0f) << 24) ^
                         ((uint64_t)kn.scale << 20) ^ (uint64_t)std::lround(kn.wave * 1000.0f);
    if (key != swKnobKey_) { swKnobKey_ = key; dirty = true; }
    if (dirty || rpSwarmDirty_) { swHand_.publish(swarm_.voices(kn)); rpSwarmDirty_ = false; }
}

// ----------------------------------------------------------------------------------------------- spores

static spores::Knobs sporeKnobs(const ParamStore& p)
{
    spores::Knobs k;
    k.size = p.get(P_SO_SIZE); k.density = p.get(P_SO_DENSITY); k.scatter = p.get(P_SO_SCATTER);
    k.pitch = p.get(P_SO_PITCH); k.width = p.get(P_SO_WIDTH); k.reverse = p.get(P_SO_REVERSE);
    return k;
}

SporesInfo Engine::sporesInfo() const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    SporesInfo i;
    static_cast<MutatorInfo&>(i) = mutatorInfo(MUT_SPORES);
    i.grains = spores_.grains(sporeKnobs(params_));
    return i;
}

void Engine::serviceSpores()
{
    const bool on = params_.getBool(P_SO_ON);
    const uint32_t seed = (uint32_t)std::max(1, params_.getInt(P_SO_SEED));
    const uint32_t ticks = mutTicks_[MUT_SPORES].load(std::memory_order_relaxed);
    if (!on)
    {
        soActive_ = false;
        soTicksSeen_ = ticks;
        mutCmd_[MUT_SPORES].store(0, std::memory_order_relaxed);
        return;
    }
    bool dirty = false;
    if (!soActive_ || seed != soSeedSeen_)
    {
        spores_.setSeed(seed);
        spores_.reset();
        soSeedSeen_ = seed;
        dirty = true;
        if (!soActive_) soTicksSeen_ = ticks;
        soActive_ = true;
    }
    const gen::Intensity k = gen::intensity(params_.getInt(P_MUT_INT));
    spores::Options o;
    o.style = params_.getInt(P_SO_STYLE);
    o.pitch = params_.get(P_SO_PITCH);
    o.var = std::min(1.0f, params_.get(P_SO_VAR) * k.d);
    o.wild = k.w;
    const int cmd = mutCmd_[MUT_SPORES].exchange(0, std::memory_order_acq_rel);
    if (cmd & MCMD_RESET) { spores_.reset(); dirty = true; }
    if (cmd & MCMD_BACK) { if (spores_.back()) dirty = true; }
    if (cmd & MCMD_STEP) { spores_.step(o); dirty = true; mutatorStepped(MUT_SPORES); }
    if (ticks != soTicksSeen_)
    {
        const uint32_t n = std::min<uint32_t>(4, ticks - soTicksSeen_);
        soTicksSeen_ = ticks;
        if (replayOwns(MUT_SPORES))
        {
            if (params_.getInt(P_RP_TIMING) == 1 && gateHeldA_.load(std::memory_order_relaxed) > 0) { replayAdvance(MUT_SPORES); dirty = true; }
        }
        else if (!params_.getBool(P_SO_FREEZE))
        {
            for (uint32_t i = 0; i < n; ++i) { spores_.step(o); mutatorStepped(MUT_SPORES); }
            dirty = true;
        }
    }
    const spores::Knobs kn = sporeKnobs(params_);
    uint64_t key = 1469598103934665603ull;
    for (float v : {kn.size, kn.density, kn.scatter, kn.pitch, kn.width, kn.reverse}) key = (key ^ (uint64_t)std::lround(v * 4096.0f)) * 1099511628211ull;
    if (key != soKnobKey_) { soKnobKey_ = key; dirty = true; }
    if (dirty || rpSporesDirty_) { soHand_.publish(spores_.grains(kn)); rpSporesDirty_ = false; }
}

// The cloud (audio thread, after the voices): fed by the voices' bus (Source = Osc A / B) or by the voices
// themselves (Whole Voice); added on top, it rings on after the note with Tail and Feedback.
void Engine::runSpores(float* l, float* r, int n)
{
    soHand_.take(soGrains_);
    const float* p = ctx_.p;
    if (p[P_SO_ON] < 0.5f || !cloud_.ready()) return;
    spores::CloudSettings s;
    s.mix = p[P_SO_MIX];
    s.sync = (int)p[P_SO_SYNC];
    s.dormant = p[P_SO_DORMANT] >= 0.5f;
    s.window = (int)p[P_SO_WINDOW];
    s.spray = p[P_SO_SPRAY]; s.position = p[P_SO_POSITION]; s.scan = p[P_SO_SCAN]; s.tone = p[P_SO_TONE];
    s.lofi = p[P_SO_LOFI]; s.duck = p[P_SO_DUCK]; s.feedback = p[P_SO_FEEDBACK]; s.smooth = p[P_SO_SMOOTH]; s.tail = p[P_SO_TAIL];
    s.chord = (int)p[P_SO_CHORD];
    s.fxPlace = (int)p[P_SO_SOURCE] == 2;
    s.bpm = (float)ctx_.bpm;
    // the newest voice: its pitch (pitch-synchronous grains) and the loudest amp envelope (the cloud's release)
    const Voice* newest = nullptr;
    float env = 0.0f;
    for (const Voice& v : voices_) if (v.active()) { env = std::max(env, v.level()); if (!newest || v.age() > newest->age()) newest = &v; }
    s.period = newest ? (float)sampleRate_ / std::max(20.0f, noteToHz((float)newest->note())) : 0.0f;
    const bool gate = keysDown_ > 0;
    const float m = std::max(0.0f, std::min(1.0f, s.mix));
    for (int i = 0; i < n; ++i)
    {
        float cl, cr;
        if (s.fxPlace)
        {
            cloud_.process((l[i] + r[i]) * 0.5f * 2.5f, gate, env, soGrains_, s, cl, cr);
            l[i] = l[i] * (1.0f - m * 0.35f) + cl * m * 0.4f;
            r[i] = r[i] * (1.0f - m * 0.35f) + cr * m * 0.4f;
        }
        else
        {
            cloud_.process(soBus_[(size_t)i], gate, env, soGrains_, s, cl, cr);
            l[i] += cl * m * 0.5f;
            r[i] += cr * m * 0.5f;
        }
    }
}

// ----------------------------------------------------------------------------------------------- replay

void Engine::replayCommand(int commands) { rpCmd_.fetch_or(commands, std::memory_order_acq_rel); }

ReplayInfo Engine::replayInfo() const
{
    std::lock_guard<std::recursive_mutex> lk(nrt_);
    ReplayInfo i;
    i.on = rpOn_;
    i.armed = rpArmed_;
    i.recording = rpRec_ != nullptr;
    i.playing = rpPlaying_;
    i.haveLastNote = rpLast_ != nullptr || (rpBuf_ && !rpBuf_->done);
    const ReplayTake* t = rpOn_ && rpData_ ? rpData_.get() : rpRec_ ? rpRec_.get() : nullptr;
    if (t) { i.events = (int)t->ev.size(); i.length = (float)(rpRec_ && t == rpRec_.get() ? nowSec() - t->t0 : t->len); }
    i.position = (float)rpPos_;
    return i;
}

bool Engine::mutatorOn(int m) const
{
    if (m < 2) return params_.getBool(mutil::gp(m, P_GA_ON)) && gen_[m]->active;
    if (m == MUT_SPLICE) return params_.getBool(P_SP_ON) && spActive_;
    if (m == MUT_MITOSIS) return params_.getBool(P_MT_ON) && mtActive_;
    if (m == MUT_SWARM) return params_.getBool(P_SW_ON) && swActive_;
    if (m == MUT_SPORES) return params_.getBool(P_SO_ON) && soActive_;
    if (m == MUT_VIRUS) return params_.getBool(P_VI_ON) && viActive_;
    return false;
}

Engine::MutSnap Engine::snapMutator(int m) const
{
    MutSnap s;
    s.used = true;
    if (m < 2)
    {
        const gen::Organism& o = gen_[m]->org;
        s.anc = o.ancestor();
        s.cur = o.current();
        s.rng = o.rngState();
    }
    else if (m == MUT_SPLICE) s.sp = splicer_.state();
    else if (m == MUT_MITOSIS) s.mt = cells_.state();
    else if (m == MUT_SWARM) s.sw = swarm_.state();
    else if (m == MUT_SPORES) s.so = spores_.state();
    else if (m == MUT_VIRUS) s.vi = virus_.state();
    return s;
}

void Engine::loadMutator(int m, const MutSnap& s)
{
    if (!s.used) return;
    if (m < 2)
    {
        GenSlot& g = *gen_[m];
        g.org.restore(s.anc, s.cur, s.rng);
        g.dirty = true;
    }
    else if (m == MUT_SPLICE) { splicer_.load(s.sp); rpSpliceDirty_ = true; }
    else if (m == MUT_MITOSIS) { cells_.load(s.mt); rpMitosisDirty_ = true; }
    else if (m == MUT_SWARM) { swarm_.load(s.sw); rpSwarmDirty_ = true; }
    else if (m == MUT_SPORES) { spores_.load(s.so); rpSporesDirty_ = true; }
    else if (m == MUT_VIRUS) { virus_.load(s.vi); rpVirusDirty_ = true; }
}

void Engine::mutatorStepped(int m)
{
    ReplayTake* takes[2] = {rpRec_.get(), rpBuf_ && !rpBuf_->done ? rpBuf_.get() : nullptr};
    const double now = nowSec();
    MutSnap s;
    bool have = false;
    for (ReplayTake* t : takes)
    {
        if (!t || (int)t->ev.size() >= kMaxReplayEvents) continue;
        if (!have) { s = snapMutator(m); have = true; }
        t->ev.push_back({now - t->t0, m, s});
    }
}

bool Engine::replayOwns(int m) const { return rpOn_ && rpData_ && rpData_->start[m].used; }

double Engine::replayLoopLen() const
{
    const double b = kRpSyncBeats[std::max(0, std::min(7, params_.getInt(P_RP_SYNC)))];
    const double bpm = std::max(20.0, (double)mon_[7].load(std::memory_order_relaxed));   // the audio thread's tempo
    return b > 0.0 ? b * 60.0 / bpm : (rpData_ ? rpData_->len : 1.0);
}

double Engine::replayPosAt(double pt) const
{
    const double L = std::max(0.01, replayLoopLen());
    const int mode = params_.getInt(P_RP_PLAY);
    if (mode == 0) return std::min(pt, rpData_->len);
    if (mode == 1) return std::fmod(pt, L);
    const double c = std::fmod(pt, 2.0 * L);
    return c < L ? c : 2.0 * L - c;
}

void Engine::replayApplyAt(double pos)
{
    const auto& E = rpData_->ev;
    for (int m = 0; m < kNumMutators; ++m)
    {
        if (!rpData_->start[m].used) continue;
        int k = -1;
        for (int j = 0; j < (int)E.size(); ++j) { if (E[(size_t)j].t > pos + 5e-4) break; if (E[(size_t)j].m == m) k = j; }
        if (k != rpCi_[m]) { rpCi_[m] = k; loadMutator(m, k < 0 ? rpData_->start[m] : E[(size_t)k].s); }
    }
}

void Engine::replayAdvance(int m)
{
    if (!rpData_) return;
    std::vector<const ReplayEvent*> E;
    for (const auto& e : rpData_->ev) if (e.m == m) E.push_back(&e);
    if (E.empty()) return;
    int k = rpIx_[m];
    if (k >= (int)E.size())
    {
        if (params_.getInt(P_RP_PLAY) == 0) return;
        k = 0;
        loadMutator(m, rpData_->start[m]);
    }
    else { loadMutator(m, E[(size_t)k]->s); ++k; }
    rpIx_[m] = k;
}

void Engine::replayStart(const ReplayTake& t)
{
    for (int m = 0; m < kNumMutators; ++m) loadMutator(m, t.start[m]);
    for (int m = 0; m < kNumMutators; ++m) { rpCi_[m] = -1; rpIx_[m] = 0; }
    rpPt_ = 0.0;
    rpPos_ = 0.0;
}

void Engine::replaySet(bool on)
{
    if (on == rpOn_) return;
    if (on)
    {
        if (!rpData_) return;
        for (int m = 0; m < kNumMutators; ++m) rpLive_[m] = rpData_->start[m].used ? snapMutator(m) : MutSnap{};
        rpOn_ = true;
        replayStart(*rpData_);
        rpPlaying_ = false;
    }
    else
    {
        rpOn_ = false;
        rpPlaying_ = false;
        for (int m = 0; m < kNumMutators; ++m) if (rpLive_[m].used) loadMutator(m, rpLive_[m]);
        for (auto& l : rpLive_) l = MutSnap{};
    }
}

void Engine::serviceReplay()
{
    const double now = nowSec();
    const double dt = std::max(0.0, std::min(0.25, now - rpLastNow_));
    rpLastNow_ = now;
    const bool held = gateHeldA_.load(std::memory_order_relaxed) > 0;
    const uint32_t serial = noteOnSerial_.load(std::memory_order_relaxed);
    const bool gateEdge = serial != rpSerialSeen_;
    rpSerialSeen_ = serial;
    auto startStates = [&](ReplayTake& t) {
        for (int m = 0; m < kNumMutators; ++m) t.start[m] = mutatorOn(m) ? snapMutator(m) : MutSnap{};
    };
    auto anyOn = [&]() { for (int m = 0; m < kNumMutators; ++m) if (mutatorOn(m)) return true; return false; };
    auto stopRec = [&]() {
        std::unique_ptr<ReplayTake> r = std::move(rpRec_);
        if (!r || r->ev.empty()) return;
        r->len = std::max(0.05, now - r->t0);
        r->done = true;
        if (rpOn_) replaySet(false);
        rpData_ = std::move(r);
        replaySet(true);
    };

    // ---- commands ----
    const int cmd = rpCmd_.exchange(0, std::memory_order_acq_rel);
    if (cmd & RC_CLEAR) { replaySet(false); rpData_.reset(); rpRec_.reset(); rpArmed_ = false; }
    if (cmd & RC_OFF) replaySet(false);
    if (cmd & RC_RECORD)
    {
        if (rpRec_) stopRec();
        else if (rpArmed_) rpArmed_ = false;
        else { if (rpOn_) replaySet(false); if (anyOn()) rpArmed_ = true; }
    }
    if (cmd & RC_LOCK)
    {
        if (rpOn_) replaySet(false);
        else
        {
            const ReplayTake* src = rpBuf_ && !rpBuf_->done ? rpBuf_.get() : rpLast_.get();
            if (src)
            {
                auto d = std::make_unique<ReplayTake>(*src);
                if (!src->done) d->len = std::max(0.05, now - src->t0);
                d->done = true;
                rpArmed_ = false;
                rpRec_.reset();
                rpData_ = std::move(d);
                replaySet(true);
            }
        }
    }

    // ---- key press: the always-on note buffer, armed recording, replay restart ----
    if (gateEdge)
    {
        if (!rpOn_) { rpBuf_ = std::make_unique<ReplayTake>(); rpBuf_->t0 = now; startStates(*rpBuf_); }
        if (rpArmed_) { rpArmed_ = false; rpRec_ = std::make_unique<ReplayTake>(); rpRec_->t0 = now; startStates(*rpRec_); }
        if (rpOn_ && rpData_) { replayStart(*rpData_); rpPlaying_ = true; }
    }
    // ---- key up: the note buffer becomes the last note; Record (Until = Key Up) stops ----
    if (rpBuf_ && !rpBuf_->done && !held && !gateEdge)
    {
        rpBuf_->done = true;
        rpBuf_->len = std::max(0.05, now - rpBuf_->t0);
        rpLast_ = std::make_unique<ReplayTake>(*rpBuf_);
    }
    if (rpRec_)
    {
        const double age = now - rpRec_->t0;
        if ((params_.getInt(P_RP_UNTIL) == 0 && !held && age > 0.05) || age > kMaxReplaySeconds || (int)rpRec_->ev.size() >= kMaxReplayEvents)
            stopRec();
    }
    // ---- playback: time only moves while a key is held ----
    if (rpOn_ && rpData_)
    {
        if (rpPlaying_ && held && !gateEdge) rpPt_ += dt;
        rpPos_ = replayPosAt(rpPt_);
        if (params_.getInt(P_RP_PLAY) == 0 && rpPt_ >= rpData_->len) rpPlaying_ = false;
        if (params_.getInt(P_RP_TIMING) == 0) replayApplyAt(rpPos_);
    }
    rpHeldSeen_ = held;
}

} // namespace helix
