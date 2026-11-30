// The HELIX synth engine: voices, tables, parameters, modulation. Host-agnostic.
//
// Thread rules:
//  * process() runs on the audio thread: no allocation, no locks, no I/O.
//  * params() and lfoShapes() may be written from any thread.
//  * setTable() is called from a non-audio thread; the table is handed over through a lock-free queue and the
//    audio thread swaps the pointer at the next block. Old tables come back the same way and are released by
//    collectGarbage() (also non-audio).
//  * MUTATOR X: collectGarbage() also runs the genetic service (Genetics.h): it watches the genetic parameters,
//    breeds and evolves each oscillator's organism and hands the result over as a two-frame table
//    [previous generation, current generation]; the audio thread crossfades between the two (Gen Morph) and counts
//    the evolution clock (Free / Tempo / Note On). Every non-audio entry point takes one mutex (never the audio
//    thread), so a loader thread, the UI and the host's timer can all call in.
#pragma once
#include "helix/Config.h"
#include "helix/Effects.h"
#include "helix/FxLibrary.h"
#include "helix/Genetics.h"
#include "helix/MasterOtt.h"
#include "helix/Midi.h"
#include "helix/ModSystem.h"
#include "helix/Params.h"
#include "helix/SpscQueue.h"
#include "helix/Splice.h"
#include "helix/Mitosis.h"
#include "helix/MutatorKit.h"
#include "helix/Swarm.h"
#include "helix/Spores.h"
#include "helix/Virus.h"
#include "helix/Voice.h"
#include "helix/Wavetable.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace helix {

enum TableSlot : int { kSlotA = 0, kSlotB = 1, kNumTableSlots = 2 };

struct EngineContext
{
    float p[kNumParams];                         // snapshot of plain values for this block
    const Wavetable* table[kNumTableSlots] = {nullptr, nullptr};
    const LfoShapes* lfoShapes = nullptr;
    float sampleRate = 44100.0f;
    bool mipCrossfade = true;
    bool oversample = false;                     // 2x oscillators (Quality: High)
    int unisonCap = kMaxUnison;
    float pitchBend = 0.0f;                      // -1..1
    float pitchBendSemis = 0.0f;
    float modWheel = 0.0f, channelPressure = 0.0f;
    double bpm = 120.0;
    double songBeats = 0.0;                      // transport position (or the engine's own clock), quarter notes
    float lfoFreePhase[kNumLfos] = {};           // shared phase of free-running LFOs
    // Genetic oscillator (MUTATOR X): the slot plays a genetic table; frame position ramps 0 -> 1 per generation
    bool genOn[kNumTableSlots] = {false, false};
    float genMorph0[kNumTableSlots] = {1.0f, 1.0f}, genMorph1[kNumTableSlots] = {1.0f, 1.0f};
    float genActivity[kNumTableSlots] = {0.0f, 0.0f}, genDrift[kNumTableSlots] = {0.0f, 0.0f};
    // Splice mutator (MUTATOR X 0.2.0): which oscillator (-1 = off), current / previous pattern and the
    // crossfade between them over this block
    int spTarget = -1;
    const splice::Pattern* spCur = nullptr;
    const splice::Pattern* spPrev = nullptr;
    float spXf0 = 1.0f, spXf1 = 1.0f;
    // Mitosis (MUTATOR X 0.3.0): which oscillator is a colony (-1 = none), its cells as they glide
    int mtTarget = -1;
    mitosis::Colony mtCells;
    // Swarm (MUTATOR X 0.4.0): which oscillator is a swarm (-1 = none), its voices as they glide
    int swTarget = -1;
    swarm::Voices swVoices;
    // Spores: which oscillator feeds the cloud (-1 = none / whole voice), its mix, and the bus the voices send it on
    int soSource = -1;
    float soMix = 0.0f;
    float* soBus = nullptr;
    // Virus: its Subharmonic mode plays the infected slot an octave down (its table holds two cycles)
    bool virOctDown[kNumTableSlots] = {false, false};
};

// Commands for the genetic oscillator (any thread; carried out by the next genetic service).
enum GeneticCommand : int { GC_STEP = 1, GC_BACK = 2, GC_RESET = 4, GC_CAPTURE = 8, GC_CLEAR_CAPTURE = 16 };

// Splice mutator commands (any thread)
enum SpliceCommand : int { SC_STEP = 1, SC_BACK = 2, SC_RESET = 4 };
struct SpliceInfo
{
    bool active = false;
    int generation = 0, slices = 8, changed = 0, lastStyle = 0;
    splice::Pattern pattern;    // for displays
};

// The 0.4.0 mutators (Virus, Spores, Swarm) share one command set (any thread) and one summary
enum MutatorCommand : int { MCMD_STEP = 1, MCMD_BACK = 2, MCMD_RESET = 4 };
struct MutatorInfo { bool active = false; int generation = 0, lastStyle = 0; };
struct SwarmInfo : MutatorInfo { swarm::Voices target, now; };
struct SporesInfo : MutatorInfo { spores::Grains grains; int liveGrains = 0; };
struct VirusInfo : MutatorInfo
{
    float infection = 0.0f;              // 0..1, as heard (Infect included)
    int stage = 0;                       // 0 healthy, 1 spreading, 2 recovering, 3 chronic, 4 steady / waves
    float hostA[virus::kH + 1] = {}, infectedA[virus::kH + 1] = {};   // the last update's harmonics (1..64)
};

// Mitosis commands (any thread) and state (for displays)
enum MitosisCommand : int { MC_STEP = 1, MC_BACK = 2, MC_RESET = 4 };
struct MitosisInfo
{
    bool active = false;
    int generation = 0, cells = 1, lastStyle = 0;
    mitosis::Colony target;     // where the cells are going
    mitosis::Colony now;        // where they are (gliding), read from the audio thread's last block
};

// REPLAY (MUTATOR X 0.2.0): record the mutations of one note, then play them back the same on every key press.
enum ReplayCommand : int { RC_RECORD = 1, RC_LOCK = 2, RC_OFF = 4, RC_CLEAR = 8 };
struct ReplayInfo
{
    bool on = false, armed = false, recording = false, playing = false, haveLastNote = false;
    int events = 0;
    float length = 0.0f, position = 0.0f;   // seconds
};

// What the desktop's backlit MUTATOR word follows (any thread; the newest voice and the output)
struct LightMonitor
{
    float env = 0.0f, lfo = 0.0f, perf = 0.0f;   // newest voice: Env 1 0..1, LFO 1 / Performer 1 -1..1
    float level = 0.0f, low = 0.0f, high = 0.0f; // output RMS: full band, bass (< ~180 Hz), treble (> ~2.5 kHz)
    bool voice = false;
    float bpm = 120.0f;
};

struct GeneticInfo
{
    bool active = false;        // the slot is playing its organism
    int generation = 0;
    float activity = 0.0f;      // how far the last generation moved, 0..1
    float drift = 0.0f;         // distance from the ancestor, 0..1
    int lastType = 0;           // mutation applied last (choices::genMutation)
    int captured = 0;           // frames in the evolution recorder
};

class Engine
{
public:
    Engine();
    ~Engine();

    // Not real-time safe. Call before processing and whenever the sample rate changes.
    void prepare(double sampleRate, int maxBlockSize);
    void reset();

    // Real-time. Renders n frames into l / r (overwrites). Events must be sorted by offset.
    void process(float* l, float* r, int n, const MidiMsg* events, int numEvents, const Transport& transport);

    ParamStore& params() { return params_; }
    const ParamStore& params() const { return params_; }
    LfoShapes& lfoShapes() { return lfoShapes_; }
    const LfoShapes& lfoShapes() const { return lfoShapes_; }

    // Pad scenes (any thread): recall morphs the 8 macros to scene s over Scene Morph (the macro parameters take
    // the scene's values when the morph ends); store copies the macros' current values into scene s.
    const MasterOtt& masterOtt() const { return ott_; }
    MacroScenes& scenes() { return scenes_; }
    const MacroScenes& scenes() const { return scenes_; }
    void recallScene(int s) { if (s >= 0 && s < kNumScenes) sceneRequest_.store(s, std::memory_order_release); }
    void storeScene(int s);
    int lastScene() const { return lastScene_.load(std::memory_order_relaxed); }   // -1 before the first recall

    // Non-real-time: hand a table to the engine. Returns false if the hand-over queue is full (try again later).
    bool setTable(int slot, WavetablePtr table);
    WavetablePtr uiTable(int slot) const;      // what the slot plays (the genetic table while the organism plays)
    void collectGarbage();                     // + the genetic service (call it regularly from a non-audio thread)

    // ---- Genetic oscillator (MUTATOR X) ----
    WavetablePtr sourceTable(int slot) const;  // the loaded table (Parent A comes from it)
    void geneticCommand(int slot, int commands);   // GeneticCommand bits, any thread
    GeneticInfo geneticInfo(int slot) const;       // any thread
    // The organism's state, for presets and displays (non-real-time). False when the slot isn't genetic.
    bool geneticState(int slot, gen::Genome& ancestor, gen::Genome& current, uint32_t& rngState) const;
    // Frozen recall: the state is applied when the organism next (re)starts (non-real-time).
    void restoreGeneticState(int slot, const gen::Genome& ancestor, const gen::Genome& current, uint32_t rngState);
    // The evolution recorder: captured cycles (frames x 2048) and a WAV export (Serum-style 2048-sample frames).
    std::vector<float> geneticCapture(int slot) const;
    bool exportGeneticCapture(int slot, const std::string& path, std::string* error = nullptr) const;

    // ---- Splice and Replay mutators (MUTATOR X 0.2.0) ----
    void spliceCommand(int commands);              // SpliceCommand bits, any thread
    SpliceInfo spliceInfo() const;                 // non-real-time
    void mutatorCommand(int mutator, int commands);  // MutatorCommand bits for Virus / Spores / Swarm, any thread
    void mutateAll();                              // MUTATOR's Mutate All: every mutator that is on makes one move now
    MutatorInfo mutatorInfo(int mutator) const;    // non-real-time
    SwarmInfo swarmInfo() const;                   // non-real-time
    SporesInfo sporesInfo() const;                 // non-real-time
    VirusInfo virusInfo() const;                   // non-real-time
    void mitosisCommand(int commands);             // MitosisCommand bits, any thread
    MitosisInfo mitosisInfo() const;               // non-real-time
    void replayCommand(int commands);              // ReplayCommand bits, any thread
    ReplayInfo replayInfo() const;                 // non-real-time

    // ---- Monitoring (any thread) ----
    // Live (modulated) value of a parameter, normalised 0..1, from the most recently started voice.
    float liveNormalised(int index) const { return live_[index].load(std::memory_order_relaxed); }
    int activeVoices() const { return activeVoices_.load(std::memory_order_relaxed); }
    // Engine CPU time as a fraction of real time on this core (smoothed). 0.35 = 35% of one core.
    float cpuLoad() const { return cpuLoad_.load(std::memory_order_relaxed); }
    // Per-voice share of the last second's render time (0..1 of real time).
    float voiceLoad(int v) const { return voiceLoad_[v].load(std::memory_order_relaxed); }
    // CPU guard: 0 = full quality; each level trades quality for CPU (see docs/PERF.md).
    int guardLevel() const { return guardLevel_.load(std::memory_order_relaxed); }
    // The CPU guard's target, fraction of one core (default 0.35, the HELIX budget).
    void setCpuBudget(float fraction) { cpuBudget_.store(fraction, std::memory_order_relaxed); }
    // Offline rendering (tests, helix-render, bounces): the CPU guard is off, so the output never depends on
    // how fast the machine is. Real-time hosts leave this on (the default).
    void setRealtime(bool rt) { realtime_.store(rt, std::memory_order_relaxed); if (!rt) guardLevel_.store(0); }

    // True while the heavy effect (OTT) is on, for the CPU meter.
    bool heavyFxActive() const { return heavyFx_.load(std::memory_order_relaxed); }

    double sampleRate() const { return sampleRate_; }
    LightMonitor lightMonitor() const;

private:
    void handleMidi(const MidiMsg& m);
    void noteOn(int note, int vel);
    void noteOff(int note);
    void chordOn(int note, int vel);
    void chordOff(int note);
    uint8_t chordUsed_[128] = {};
    void allNotesOff(bool hard);
    void renderBlock(float* l, float* r, int n);
    void snapshotParams(const Transport& tr, int n);
    void swapTables();
    void publishLive();
    void runFx(float* l, float* r, int n);
    void updateGuard(double seconds, int n);
    NoteStart makeStart(int note, int vel, bool glide);
    Voice* findVoiceFor(int note);
    int monoVoice() const { return 0; }

    ParamStore params_;
    LfoShapes lfoShapes_;
    MacroScenes scenes_;
    std::atomic<int> sceneRequest_{-1}, lastScene_{-1};
    float morphFrom_[kNumMacros] = {}, morphTo_[kNumMacros] = {}, morphNow_[kNumMacros] = {};
    double morphPos_ = 0.0, morphLen_ = 0.0;
    bool morphing_ = false;
    void updateSceneMorph(int n);
    EngineContext ctx_;
    BlepTable blep_;   // the band-limited step at this rate, shared by the voices' sub and character oscillators
    Voice voices_[kMaxVoices];
    FxChain fx_;
    fxlib::Slot lib_[fxlib::kNumSlots];
    // Sub guardian: Linkwitz-Riley 24 dB crossover (two Butterworth stages each way); the bands sum flat
    Biquad sgLp_[2], sgHp_[2];
    MasterOtt ott_;
    float sgKey_[1] = {-1.0f};
    float sgLow_[kCtrlBlock];   // Insert 1, Insert 2 (before fx_), FX 1, FX 2 (after)
    float fxp_[kNumParams];
    std::atomic<bool> heavyFx_{false};
    uint32_t ageCounter_ = 0;
    double sampleRate_ = 44100.0;
    int maxBlock_ = 512;
    float pitchBend_ = 0.0f, modWheel_ = 0.0f, chanPressure_ = 0.0f;
    bool sustain_ = false;
    float lastPitch_ = -1.0f;           // for portamento into a new voice
    int noteStack_[16];
    int noteStackSize_ = 0;
    double ownBeats_ = 0.0;
    float freePhase_[kNumLfos] = {};

    struct TableHandle { WavetablePtr ptr; int slot = 0; bool genetic = false; bool octDown = false; };
    SpscQueue<TableHandle, 16> pending_;
    SpscQueue<TableHandle, 64> retired_;
    WavetablePtr active_[kNumTableSlots];
    WavetablePtr uiTables_[kNumTableSlots];

    // ---- genetic oscillator ----
    // non-real-time side (under nrt_)
    mutable std::recursive_mutex nrt_;
    bool pushTableLocked(int slot, WavetablePtr table, bool genetic, bool octDown = false);
    void retireLocked();
    void serviceGenetics();
    struct GenSlot
    {
        gen::Organism org;
        bool active = false, havePushed = false, pendingRestore = false, dirty = false;
        uint64_t key = 0;
        uint32_t seed = 0, ticksSeen = 0;
        gen::Genome pushed;                    // the generation in the playing table's second frame
        gen::Genome rAnc, rCur;                // pending frozen recall
        uint32_t rRng = 1;
        float gain = 1.0f;                     // fixed per ancestor, so a generation's level never jumps
        bool infected = false;                 // the Virus is (or was last pass) playing this slot's table
        bool pushedOct = false;                // the pushed table holds two cycles (Virus Subharmonic)
        std::vector<float> capture;            // evolution recorder, frames x 2048
    };
    std::unique_ptr<GenSlot> gen_[kNumTableSlots];
    WavetablePtr source_[kNumTableSlots];
    std::atomic<uint32_t> genTicks_[kNumTableSlots];
    std::atomic<int> genCmd_[kNumTableSlots];
    std::atomic<bool> genSettled_[kNumTableSlots];
    std::atomic<bool> genActive_[kNumTableSlots];
    std::atomic<int> genGeneration_[kNumTableSlots], genLastType_[kNumTableSlots], genCaptured_[kNumTableSlots];
    std::atomic<float> genStepDist_[kNumTableSlots], genDriftNow_[kNumTableSlots];
    // audio side
    bool genPlaying_[kNumTableSlots] = {false, false};
    float genMorph_[kNumTableSlots] = {1.0f, 1.0f};
    float genAct_[kNumTableSlots] = {0.0f, 0.0f};
    int genSeenGeneration_[kNumTableSlots] = {0, 0};
    void geneticClock(int n);

    // ---- mutator clocks (audio thread): one per mutator, 0 = Genetic A, 1 = Genetic B, 2 = Splice ----
    struct MutClock { double acc = 0.0; long long lastDiv = -1; int evN = 0; gen::Rng rng{0x5EED}; };
    MutClock mclk_[kNumMutators];
    std::atomic<uint32_t> mutTicks_[kNumMutators] = {};   // generation ticks for the mutators after Genetic (MutatorId)
    int evNoteOn_ = 0, evNoteOff_ = 0, evNewNote_ = 0, keysDown_ = 0;
    bool keyDown_[128] = {};
    float lastLfoPh_ = 0.0f;
    long long lastPerfN_ = -1;
    int lastPerfStep_ = 0;
    bool evLfo_ = false, evPerfStep_ = false, evPerfLoop_ = false;
    int mutClockTicks(int m, int clock, float rate, int div, int every, float chance, float dt);
    std::atomic<int> gateHeldA_{0};                 // keys down, for Replay
    std::atomic<uint32_t> noteOnSerial_{0};
    std::atomic<uint64_t> samplesDone_{0};

    // ---- splice (non-real-time side under nrt_; audio side below) ----
    void serviceSplice();
    splice::Splicer splicer_;
    bool spActive_ = false;
    uint32_t spTicksSeen_ = 0;
    int spSlicesSeen_ = -1;
    uint32_t spSeedSeen_ = 0;
    std::atomic<int> spCmd_{0};
    Handover<splice::Pattern> spHand_;
    // audio side
    splice::Pattern spCur_, spPrev_;
    float spXf_ = 1.0f;
    bool spHave_ = false;

    // ---- mitosis (non-real-time side under nrt_; audio side below) ----
    void serviceMitosis();
    mitosis::Cells cells_;
    bool mtActive_ = false;
    uint32_t mtTicksSeen_ = 0, mtSeedSeen_ = 0;
    std::atomic<int> mtCmd_{0};
    Handover<mitosis::Colony> mtHand_;
    bool rpMitosisDirty_ = false;
    mitosis::Colony mtGoal_;                        // audio side: where the cells glide to
    std::atomic<float> mtShown_[3 * mitosis::kMaxCells];   // the gliding cells, for displays

    // ---- swarm (non-real-time side under nrt_; audio side below) ----
    void serviceSwarm();
    swarm::Swarm swarm_;
    bool swActive_ = false, rpSwarmDirty_ = false;
    uint32_t swTicksSeen_ = 0, swSeedSeen_ = 0;
    uint64_t swKnobKey_ = 0;
    Handover<swarm::Voices> swHand_;
    swarm::Voices swGoal_;                          // audio side: where the voices glide to
    std::atomic<float> swShown_[4 * swarm::kMaxVoices];   // the gliding voices (ratio, level, pan, wave) for displays
    std::atomic<int> mutCmd_[kNumMutators] = {};

    // ---- virus (non-real-time, under nrt_): the case and the course here, the infection in serviceGenetics ----
    void serviceVirus();
    bool infectGenome(int slot, const gen::Genome& host, gen::Genome& out);
    void pushGenome(int slot, const gen::Genome& cur, float gain, const char* name);
    virus::Virus virus_;
    virus::Infection infection_;
    bool viActive_ = false, rpVirusDirty_ = false;
    int viTarget_ = -1, viStage_ = 0;
    uint32_t viTicksSeen_ = 0, viSeedSeen_ = 0, viSerialSeen_ = 0;
    float viI_ = 0.0f, viRl_ = 1.0f, viWp_ = 0.0f, viHeard_ = 0.0f;
    double viLastT_ = 0.0;
    uint64_t viHostKey_[kNumTableSlots] = {0, 0}, viDnaKey_ = 0;
    gen::Genome viHost_[kNumTableSlots], viDna_;
    float viLastHost_[virus::kH + 1] = {}, viLastOut_[virus::kH + 1] = {};
    std::atomic<float> newestHz_{130.0f};
    double viLastUpd_[kNumTableSlots] = {-1.0, -1.0};
    std::atomic<float> slotMorphMs_[kNumTableSlots];   // > 0: the infected slot crossfades its updates this fast

    // ---- spores (genes non-real-time under nrt_; the cloud on the audio thread) ----
    void serviceSpores();
    void runSpores(float* l, float* r, int n);
    spores::Spores spores_;
    spores::Cloud cloud_;
    bool soActive_ = false, rpSporesDirty_ = false;
    uint32_t soTicksSeen_ = 0, soSeedSeen_ = 0;
    uint64_t soKnobKey_ = 0;
    Handover<spores::Grains> soHand_;
    spores::Grains soGrains_;
    std::vector<float> soBus_;

    // ---- replay (non-real-time side under nrt_) ----
    struct MutSnap { bool used = false; gen::Genome anc, cur; uint32_t rng = 1; splice::State sp; mitosis::State mt; swarm::State sw; spores::State so; virus::State vi; };
    struct ReplayEvent { double t; int m; MutSnap s; };
    struct ReplayTake { MutSnap start[kNumMutators]; std::vector<ReplayEvent> ev; double len = 0.0; bool done = false; double t0 = 0.0; };
    void serviceReplay();
    bool mutatorOn(int m) const;
    MutSnap snapMutator(int m) const;
    void loadMutator(int m, const MutSnap& s);
    void mutatorStepped(int m);                    // log a mutation into the recordings
    bool replayOwns(int m) const;
    void replayStart(const ReplayTake& t);
    void replaySet(bool on);
    double replayLoopLen() const;
    double replayPosAt(double pt) const;
    void replayApplyAt(double pos);
    void replayAdvance(int m);
    double nowSec() const { return (double)samplesDone_.load(std::memory_order_relaxed) / sampleRate_; }
    std::atomic<int> rpCmd_{0};
    bool rpOn_ = false, rpArmed_ = false, rpPlaying_ = false;
    std::unique_ptr<ReplayTake> rpRec_, rpData_, rpBuf_, rpLast_;
    MutSnap rpLive_[kNumMutators];
    int rpCi_[kNumMutators] = {}, rpIx_[kNumMutators] = {};
    double rpPt_ = 0.0, rpPos_ = 0.0, rpLastNow_ = 0.0;
    uint32_t rpSerialSeen_ = 0;
    bool rpHeldSeen_ = false;
    bool rpSpliceDirty_ = false;

    std::atomic<float> live_[kNumParams];
    std::atomic<float> mon_[8];
    float monLp_ = 0.0f, monHpLp_ = 0.0f;
    std::atomic<int> activeVoices_{0};
    std::atomic<float> cpuLoad_{0.0f};
    std::atomic<float> voiceLoad_[kMaxVoices];
    std::atomic<int> guardLevel_{0};
    std::atomic<float> cpuBudget_{0.35f};
    std::atomic<bool> realtime_{true};
    double voiceTime_[kMaxVoices] = {};
    double voiceWindow_ = 0.0;
    double guardTimer_ = 0.0;
};

} // namespace helix
