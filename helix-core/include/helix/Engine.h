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
};

// Commands for the genetic oscillator (any thread; carried out by the next genetic service).
enum GeneticCommand : int { GC_STEP = 1, GC_BACK = 2, GC_RESET = 4, GC_CAPTURE = 8, GC_CLEAR_CAPTURE = 16 };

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

    struct TableHandle { WavetablePtr ptr; int slot = 0; bool genetic = false; };
    SpscQueue<TableHandle, 16> pending_;
    SpscQueue<TableHandle, 64> retired_;
    WavetablePtr active_[kNumTableSlots];
    WavetablePtr uiTables_[kNumTableSlots];

    // ---- genetic oscillator ----
    // non-real-time side (under nrt_)
    mutable std::recursive_mutex nrt_;
    bool pushTableLocked(int slot, WavetablePtr table, bool genetic);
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
    double genFreeAcc_[kNumTableSlots] = {0.0, 0.0};
    long long genLastDiv_[kNumTableSlots] = {-1, -1};
    void geneticClock(int n);

    std::atomic<float> live_[kNumParams];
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
