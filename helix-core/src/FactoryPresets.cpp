#include <cmath>
#include "helix/FxLibrary.h"
// The 24 HELIX factory presets: jungle, drum & bass and dark music. Built in code so every target (desktop,
// MPC, render CLI) has them without files; tools write them out as JSON into Presets/<Category>/.
#include "helix/Filter.h"
#include "helix/ModSystem.h"
#include "helix/Oscillator.h"
#include "helix/Preset.h"
#include "helix/Genetics.h"
#include "helix/WavetableGen.h"
#include "helix/CharOsc.h"
#include <string>

namespace helix {

namespace {

// Basic Shapes positions
constexpr float kSine = 0.0f, kTri = 1.0f / 3.0f, kSaw = 2.0f / 3.0f, kSquare = 1.0f;

int destOf(int param)
{
    for (int d = 0; d < numModDests(); ++d) if (modDestParam(d) == param) return d;
    return 0;
}

struct B
{
    Preset p;
    int slot = 0;
    B(const char* name, const char* cat, const char* comment)
    {
        p.name = name; p.category = cat; p.comment = comment; p.author = "Twisted Genetics";
    }
    B& set(int param, float v) { p.params[param] = paramDef(param).clampPlain(v); return *this; }
    B& table(int s, BuiltinTable t)
    {
        p.tables[s] = "builtin:" + builtinTableNames()[(size_t)t];
        p.params[s == 0 ? P_A_TABLE : P_B_TABLE] = (float)(int)t;
        return *this;
    }
    // dst: a parameter id, or -DST_* for the special destinations
    B& mod(int src, int dst, float amt, int aux = SRC_NONE, float curve = 0.0f)
    {
        const int b = P_M1_SRC + slot * (P_M2_SRC - P_M1_SRC);
        p.params[b] = (float)src;
        p.params[b + 1] = (float)(dst < 0 ? -dst : destOf(dst));
        p.params[b + 2] = amt;
        p.params[b + 3] = (float)aux;
        p.params[b + 4] = curve;
        ++slot;
        return *this;
    }
    B& env(int n, float a, float d, float s, float r, float dc = 0.5f)
    {
        const int b = P_E1_A + (n - 1) * (P_E2_A - P_E1_A);
        return set(b, a).set(b + 1, d).set(b + 2, s).set(b + 3, r).set(b + 5, dc);
    }
    B& lfo(int n, int shape, bool sync, float rateOrDiv, int mode = 0)
    {
        const int b = P_L1_SHAPE + (n - 1) * (P_L2_SHAPE - P_L1_SHAPE);
        set(b, (float)shape).set(b + 1, (float)mode).set(b + 2, sync ? 1.0f : 0.0f);
        return sync ? set(b + 4, rateOrDiv) : set(b + 3, rateOrDiv);
    }
    B& perf(int n, int div, std::initializer_list<float> steps, std::initializer_list<int> shapes = {})
    {
        const int b = n == 1 ? P_P1_DIV : P_P2_DIV;
        set(b, (float)div).set(b + 1, (float)steps.size()).set(b + 2, 1.0f);
        int k = 0; for (float v : steps) set(b + 3 + k++, v);
        k = 0; for (int s : shapes) set(b + 19 + k++, (float)s);
        return *this;
    }
    B& mono(float glideMs, bool legato = true) { return set(P_POLY_MODE, legato ? 2.0f : 1.0f).set(P_GLIDE, glideMs).set(P_GLIDE_MODE, 1.0f); }
    B& unison(int osc, int n, float detune, float blend, float spread)
    {
        const int o = osc == 0 ? 0 : P_B_ON - P_A_ON;
        return set(P_A_UNISON + o, (float)n).set(P_A_DETUNE + o, detune).set(P_A_BLEND + o, blend).set(P_A_SPREAD + o, spread);
    }
    B& filter(int f, FilterType t, float cutoff, float res, float drive = 0.0f, float keytrk = 0.0f)
    {
        const int o = f == 1 ? 0 : P_F2_ON - P_F1_ON;
        return set(P_F1_ON + o, 1).set(P_F1_TYPE + o, (float)t).set(P_F1_CUTOFF + o, cutoff).set(P_F1_RES + o, res)
               .set(P_F1_DRIVE + o, drive).set(P_F1_KEYTRK + o, keytrk);
    }
    B& subOsc(int shape, float level, bool direct = true, int oct = 0)
    {
        return set(P_SUB_ON, 1).set(P_SUB_SHAPE, (float)shape).set(P_SUB_LEVEL, level).set(P_SUB_DIRECT, direct ? 1.0f : 0.0f).set(P_SUB_OCT, (float)oct);
    }
    B& reverb(int type, float mix, float decay, float size = 0.6f) { return set(P_REV_ON, 1).set(P_REV_TYPE, (float)type).set(P_REV_MIX, mix).set(P_REV_DECAY, decay).set(P_REV_SIZE, size); }
    B& delay(int div, float fb, float mix, bool ping = true, float tone = 6000.0f) { return set(P_DLY_ON, 1).set(P_DLY_SYNC, 1).set(P_DLY_DIV, (float)div).set(P_DLY_FEEDBACK, fb).set(P_DLY_MIX, mix).set(P_DLY_MODE, ping ? 1.0f : 0.0f).set(P_DLY_TONE, tone); }
    B& dist(int type, float drive, float mix, float tone = 12000.0f) { return set(P_DIST_ON, 1).set(P_DIST_TYPE, (float)type).set(P_DIST_DRIVE, drive).set(P_DIST_MIX, mix).set(P_DIST_TONE, tone); }
    B& chorus(int mode, float mix, float depth = 0.5f, float rate = 0.4f) { return set(P_CHO_ON, 1).set(P_CHO_MODE, (float)mode).set(P_CHO_MIX, mix).set(P_CHO_DEPTH, depth).set(P_CHO_RATE, rate); }
    B& ott(float depth) { return set(P_OTT_ON, 1).set(P_OTT_DEPTH, depth); }
    B& macros(std::initializer_list<float> v) { int k = 0; for (float x : v) set(P_MACRO1 + k++, x); return *this; }

    // ---- 0.4.6 pack helpers
    B& co(int type, float level, float timbre, float chr, float drive, float sub, float env = 0.0f, float time = 0.35f,
          float toF1 = 1.0f)
    {
        return set(P_CO_TYPE, (float)type).set(P_CO_LEVEL, level).set(P_CO_TIMBRE, timbre).set(P_CO_CHAR, chr)
              .set(P_CO_DRIVE, drive).set(P_CO_SUB, sub).set(P_CO_ENV, env).set(P_CO_TIME, time).set(P_CO_TO_F1, toF1);
    }
    B& guard(float freq = 120.0f, float level = 0.0f, float warmth = 0.2f)
    {
        return set(P_SG_ON, 1).set(P_SG_FREQ, freq).set(P_SG_LEVEL, level).set(P_SG_WARMTH, warmth);
    }
    B& chord(int c) { return set(P_CHORD, (float)c); }
    // effect library slot 0..3 (Insert 1, Insert 2, FX 1, FX 2) by type name; knobs A.. (0..1), the rest default
    B& fx(int sl, const char* type, float mix, std::initializer_list<float> knobs = {})
    {
        int t = 0;
        for (int i = 1; i < fxlib::numTypes(); ++i) if (std::string(fxlib::typeName(i)) == type) t = i;
        const int b = P_I1_TYPE + sl * (P_I2_TYPE - P_I1_TYPE);
        set(b, (float)t).set(b + 1, mix);
        for (int k = 0; k < fxlib::kNumKnobs; ++k) set(b + 2 + k, fxlib::knobDefault(t, k));
        int k = 0; for (float v : knobs) set(b + 2 + k++, v);
        return *this;
    }
    B& model(int f, int mdl, int kind, int slope = 0)
    {
        const int o = f == 1 ? 0 : P_F2_MODEL - P_F1_MODEL;
        const int fo = f == 1 ? 0 : P_F2_ON - P_F1_ON;
        return set(P_F1_ON + fo, 1).set(P_F1_MODEL + o, (float)mdl).set(P_F1_KIND + o, (float)kind).set(P_F1_SLOPE + o, (float)slope);
    }
    B& reese(float drift, float rate, float growl, bool lock = true)
    {
        return set(P_RS_DRIFT, drift).set(P_RS_DRIFT_RATE, rate).set(P_RS_GROWL, growl).set(P_RS_LOCK, lock ? 1.0f : 0.0f);
    }
    B& groove(int n, float swing, int feel = 0, int fill = 0)
    {
        return set(n == 1 ? P_P1_SWING : P_P2_SWING, swing).set(n == 1 ? P_P1_FEEL : P_P2_FEEL, (float)feel)
              .set(n == 1 ? P_P1_FILL : P_P2_FILL, (float)fill);
    }
    B& oscOff(int s) { return set(s == 0 ? P_A_ON : P_B_ON, 0.0f); }
    // MUTATOR X genetic oscillator on slot s: parents, crossover, clock (rate in Hz for Free, a division for Tempo),
    // evolution and bass lock, generation crossfade (ms)
    B& genetic(int s, int parentB, int xmode, float xamt, int clock, float rateOrDiv, float evolve, int type, float stab,
               int lock, float morphMs, int split = 8, int seed = 1)
    {
        const int o = s == 0 ? 0 : P_GB_ON - P_GA_ON;
        set(P_GA_ON + o, 1).set(P_GA_PARENT + o, (float)parentB).set(P_GA_XMODE + o, (float)xmode).set(P_GA_XAMT + o, xamt)
            .set(P_GA_CLOCK + o, (float)clock).set(P_GA_EVOLVE + o, evolve).set(P_GA_TYPE + o, (float)type)
            .set(P_GA_STAB + o, stab).set(P_GA_LOCK + o, (float)lock).set(P_GA_MORPH + o, morphMs)
            .set(P_GA_SPLIT + o, (float)split).set(P_GA_SEED + o, (float)seed);
        return clock == gen::CK_TEMPO ? set(P_GA_DIV + o, rateOrDiv) : set(P_GA_RATE + o, rateOrDiv);
    }
    // MUTATOR X 0.2.0 splice mutator: target osc, slices (index into 2/4/8/16/32), style, chop, edge smoothing,
    // return, clock (rate in Hz for Free / Random, a division for Tempo), seed
    // MUTATOR X 0.3.0 mitosis mutator: target osc, cells (index into 2/4/8), style, spread, width, merge, clock (rate
    // in Hz for Free / Random, a division for Tempo), cell glide (ms), seed
    B& mitosis(int target, int cellsIdx, int style, float spread, float width, float merge, int clock, float rateOrDiv,
               float glideMs, int seed = 1)
    {
        set(P_MT_ON, 1).set(P_MT_TARGET, (float)target).set(P_MT_CELLS, (float)cellsIdx).set(P_MT_STYLE, (float)style)
            .set(P_MT_SPREAD, spread).set(P_MT_WIDTH, width).set(P_MT_MERGE, merge).set(P_MT_CLOCK, (float)clock)
            .set(P_MT_GLIDE, glideMs).set(P_MT_SEED, (float)seed).set(P_A_UNISON, 1).set(P_B_UNISON, 1);
        return clock == gen::CK_TEMPO ? set(P_MT_DIV, rateOrDiv) : set(P_MT_RATE, rateOrDiv);
    }
    B& splice(int target, int slicesIdx, int style, float chop, float smooth, float ret, int clock, float rateOrDiv, int seed = 1)
    {
        set(P_SP_ON, 1).set(P_SP_TARGET, (float)target).set(P_SP_SLICES, (float)slicesIdx).set(P_SP_STYLE, (float)style)
            .set(P_SP_CHOP, chop).set(P_SP_SMOOTH, smooth).set(P_SP_RETURN, ret).set(P_SP_CLOCK, (float)clock).set(P_SP_SEED, (float)seed);
        return clock == gen::CK_TEMPO ? set(P_SP_DIV, rateOrDiv) : set(P_SP_RATE, rateOrDiv);
    }

    // ---- MUTATOR X 0.4.0: virus / spores / swarm (values as in the MUTATOR presets, 0..1 unless noted)
    struct Vir { float inf, var, pos, wid, res, mot, prot, smo, damp, spr, coh, mem, inc, rec; };
    B& virus(int target, int mode, int dna, const Vir& v, int seed, int course = 0)
    {
        return set(P_VI_ON, 1).set(P_VI_TARGET, (float)target).set(P_VI_MODE, (float)mode).set(P_VI_DNA, (float)dna)
              .set(P_VI_INFECT, v.inf).set(P_VI_VAR, v.var).set(P_VI_POS, v.pos).set(P_VI_WIDTH, v.wid).set(P_VI_RES, v.res)
              .set(P_VI_MOTION, v.mot).set(P_VI_PROTECT, v.prot).set(P_VI_SMOOTH, v.smo).set(P_VI_DAMP, v.damp)
              .set(P_VI_SPREAD, v.spr).set(P_VI_COHERENCE, v.coh).set(P_VI_MEMORY, v.mem).set(P_VI_INC, v.inc)
              .set(P_VI_REC, v.rec).set(P_VI_COURSE, (float)course).set(P_VI_CLOCK, (float)gen::CK_NOTE).set(P_VI_SEED, (float)seed);
    }
    struct Spo { float mix, size, den, scat, pit, rate, wid, var; };
    // clock: CK_FREE (rate, Hz) or CK_NOTE
    B& spores(int source, int style, const Spo& o, int clock, int seed, int window = 0)
    {
        return set(P_SO_ON, 1).set(P_SO_SOURCE, (float)source).set(P_SO_STYLE, (float)style).set(P_SO_MIX, o.mix)
              .set(P_SO_SIZE, o.size).set(P_SO_DENSITY, o.den).set(P_SO_SCATTER, o.scat).set(P_SO_PITCH, o.pit)
              .set(P_SO_RATE, 0.05f * std::pow(400.0f, o.rate)).set(P_SO_WIDTH, o.wid).set(P_SO_VAR, o.var)
              .set(P_SO_CLOCK, (float)clock).set(P_SO_SEED, (float)seed).set(P_SO_WINDOW, (float)window);
    }
    struct Swm { float mix, span, wave, warp, chaos, ring, glide, rate, var; };
    B& swarm(int target, int style, int voicesIdx, int scale, const Swm& w, int clock, int seed)
    {
        return set(P_SW_ON, 1).set(P_SW_TARGET, (float)target).set(P_SW_STYLE, (float)style).set(P_SW_VOICES, (float)voicesIdx)
              .set(P_SW_SCALE, (float)scale).set(P_SW_MIX, w.mix).set(P_SW_SPAN, w.span).set(P_SW_WAVE, w.wave)
              .set(P_SW_WARP, w.warp).set(P_SW_CHAOS, w.chaos).set(P_SW_RING, w.ring)
              .set(P_SW_GLIDE, 5.0f * std::pow(800.0f, w.glide)).set(P_SW_RATE, 0.05f * std::pow(400.0f, w.rate))
              .set(P_SW_VAR, w.var).set(P_SW_CLOCK, (float)clock).set(P_SW_SEED, (float)seed);
    }
};

// Divisions (choices::syncDiv)
enum { D1BAR = 3, D1_2 = 4, D1_4D = 6, D1_4 = 7, D1_8D = 9, D1_8 = 10, D1_8T = 11, D1_16 = 13 };
// Sources shorthand
enum { E2 = SRC_ENV2, E3 = SRC_ENV3, L1 = SRC_LFO1, L2 = SRC_LFO2, L3 = SRC_LFO3, P1 = SRC_PERF1, VEL = SRC_VELOCITY,
       PRS = SRC_PRESSURE, MW = SRC_MODWHEEL, M1 = SRC_MACRO1, M2 = SRC_MACRO2, M3 = SRC_MACRO3, M4 = SRC_MACRO4 };

// Shared Reese core: two detuned saws, clean sine sub direct-out, mono legato.
B reeseCore(const char* name, const char* comment)
{
    B b(name, "Bass", comment);
    b.table(0, BuiltinTable::BasicShapes).set(P_A_POS, kSaw).unison(0, 3, 0.16f, 0.8f, 0.35f).set(P_A_LEVEL, 0.7f)
     .table(1, BuiltinTable::BasicShapes).set(P_B_ON, 1).set(P_B_POS, kSaw).set(P_B_FINE, -9.0f).set(P_B_LEVEL, 0.6f)
     .set(P_B_TO_F1, 1.0f).set(P_B_TO_F2, 0.0f)
     .subOsc(0, 0.55f).filter(1, FilterType::LP24, 900.0f, 0.15f, 0.25f, 0.3f)
     .env(1, 2.0f, 300.0f, 1.0f, 120.0f).mono(35.0f)
     .mod(M1, P_F1_CUTOFF, 0.35f).mod(M2, P_A_DETUNE, 0.4f)
     .macros({0.0f, 0.0f, 0.0f, 0.0f});
    return b;
}

// Mega filter models (choices::filterModel) and kinds, slopes
enum { M_LADDER = 3, M_STEINER = 4, M_SVF = 5, M_POLIVOKS = 7, M_MS20 = 10, M_SEM = 12, M_303 = 13 };
enum { K_LP = 0, K_HP = 1, K_BP = 2 };
enum { S_MODEL = 0, S_12 = 2, S_18 = 3, S_24 = 4 };
// Chords (choices::chordMemory)
enum { CH_OCT = 1, CH_MINOR = 4, CH_MIN7 = 6, CH_MIN9 = 9, CH_RAVE = 11, CH_DUB = 12, CH_HOOVER_OCT = 13 };

// MUTATOR X 0.1.0 starter set: the genetic oscillator (category "Genetic"). Generation counts depend on the clock:
// Tempo-clocked ones evolve in time with the track, Note On ones change with every hit, Free ones drift on their own.
void buildGenetic(std::vector<Preset>& v)
{
    using namespace gen;
    auto add = [&](B& b, float master) { b.p.params[P_MASTER] = master; v.push_back(b.p); };
    enum { LK_OFF = 0, LK_FUND = 1, LK_12 = 2, LK_13 = 3, LK_15 = 4 };
    { B b = reeseCore("Mutating Reese", "Reese whose saw is bred with osc B (bands) and mutates every beat; the low "
                       "harmonics are locked so the weight never moves. Macro 1 = filter.");
      b.p.category = "Genetic";
      b.unison(0, 5, 0.18f, 0.8f, 0.4f).genetic(0, PB_OTHER_OSC, XO_BANDS, 0.7f, CK_TEMPO, (float)D1_4, 0.35f, MU_DRIFT, 0.5f, LK_13, 250.0f, 6)
       .dist(0, 0.25f, 0.5f);
      add(b, -7.0f); }
    { B b("Neuro Organism", "Genetic", "Growl table given a vowel's spectral envelope, mutating every 1/8; mutation "
          "activity opens the formant filter, so each new generation barks.");
      b.table(0, BuiltinTable::Growl).set(P_A_POS, 0.3f).unison(0, 2, 0.1f, 0.8f, 0.2f).subOsc(0, 0.5f)
       .genetic(0, PB_VOWEL_O, XO_ENVELOPE, 0.7f, CK_TEMPO, (float)D1_8, 0.6f, MU_MIXED, 0.3f, LK_12, 40.0f)
       .filter(1, FilterType::Formant, 500.0f, 0.45f).mod(SRC_GEN_A_ACT, P_F1_CUTOFF, 0.45f)
       .mono(20.0f).env(1, 1.0f, 300.0f, 1.0f, 100.0f).dist(0, 0.4f, 0.7f).ott(0.6f);
      add(b, -4.0f); }
    { B b("Infected Sub", "Genetic", "A sine bred with a metallic spectrum above harmonic 4: every note corrupts the "
          "top a little more, the sub stays clean (bass lock 1-2, sub direct).");
      b.set(P_A_POS, kTri).set(P_A_LEVEL, 0.8f).genetic(0, PB_METAL, XO_BANDS, 0.8f, CK_NOTE, 0.0f, 0.5f, MU_CORRUPT, 0.35f, LK_12, 30.0f, 4)
       .subOsc(0, 0.6f).filter(1, FilterType::LP24, 1800.0f, 0.2f, 0.2f, 0.4f).env(1, 1.0f, 400.0f, 0.9f, 120.0f).mono(20.0f);
      add(b, -6.0f); }
    { B b("Talking Organism", "Genetic", "Vowel table with a vowel 'A' envelope, clustering its energy into moving "
          "formants three times a second; drift steers the formant filter.");
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.4f).unison(0, 3, 0.12f, 0.8f, 0.3f).subOsc(0, 0.5f)
       .genetic(0, PB_VOWEL_A, XO_ENVELOPE, 0.6f, CK_FREE, 3.0f, 0.7f, MU_CLUSTER, 0.4f, LK_FUND, 120.0f)
       .filter(1, FilterType::Formant, 700.0f, 0.4f).mod(SRC_GEN_A_DRIFT, P_F1_CUTOFF, 0.5f)
       .mono(25.0f).env(1, 2.0f, 300.0f, 1.0f, 120.0f).dist(0, 0.3f, 0.5f);
      add(b, -10.0f); }
    { B b("Bristol Mutant Roller", "Genetic", "Triangle bred with a saw's even harmonics, shifting bands every 1/16 at "
          "a high stability: a roller that never plays the same bar twice.");
      b.set(P_A_POS, kTri).genetic(0, PB_SAW, XO_ODDEVEN, 0.6f, CK_TEMPO, (float)D1_16, 0.25f, MU_SHIFT, 0.6f, LK_13, 20.0f)
       .subOsc(0, 0.6f).filter(1, FilterType::LP24, 700.0f, 0.3f, 0.3f, 0.4f)
       .perf(1, D1_16, {1.0f, 0.2f, 0.6f, 0.2f, 1.0f, 0.2f, 0.8f, 0.3f, 1.0f, 0.2f, 0.6f, 0.2f, 1.0f, 0.4f, 0.8f, 0.6f})
       .mod(P1, P_F1_CUTOFF, 0.35f).mono(15.0f).env(1, 1.0f, 300.0f, 1.0f, 80.0f).groove(1, 0.15f);
      add(b, -8.0f); }
    { B b("Evolving DNA Pad", "Genetic", "Both oscillators are organisms: A drifts slowly towards a vowel, B scatters its "
          "phases. Long generation crossfades (2.5 s) make the spectrum breathe.");
      b.table(0, BuiltinTable::HarmonicSweep).set(P_A_POS, 0.5f).unison(0, 7, 0.25f, 0.8f, 1.0f)
       .table(1, BuiltinTable::BasicShapes).set(P_B_ON, 1).set(P_B_POS, kSaw).set(P_B_OCT, 1).set(P_B_LEVEL, 0.4f).unison(1, 5, 0.2f, 0.8f, 1.0f)
       .genetic(0, PB_VOWEL_O, XO_BLEND, 0.5f, CK_FREE, 0.3f, 0.5f, MU_MIXED, 0.4f, LK_OFF, 2500.0f)
       .genetic(1, PB_NONE, XO_BLEND, 0.0f, CK_FREE, 0.4f, 0.5f, MU_FORMANT, 0.3f, LK_FUND, 2000.0f, 8, 7)
       .filter(1, FilterType::LP12, 3500.0f, 0.15f).env(1, 1500.0f, 1500.0f, 0.85f, 3000.0f).reverb(1, 0.4f, 0.75f).chorus(1, 0.3f);
      add(b, -6.0f); }
    { B b("Spectral Ghosts", "Genetic", "Phases from the table's last frame bleed into the first; each generation leaves "
          "a ghost of the last through 1.5 s crossfades, echoed and reverbed.");
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.1f).unison(0, 4, 0.15f, 0.8f, 0.8f)
       .genetic(0, PB_TABLE_END, XO_PHASE, 0.8f, CK_FREE, 0.5f, 0.4f, MU_FORMANT, 0.3f, LK_FUND, 1500.0f)
       .filter(1, FilterType::LP12, 2600.0f, 0.2f).env(1, 800.0f, 1200.0f, 0.8f, 2500.0f)
       .delay(D1_4D, 0.5f, 0.3f).reverb(1, 0.5f, 0.8f);
      add(b, -5.0f); }
    { B b("Eroding Machinery", "Genetic", "Saw crossed with a metallic spectrum (louder gene wins), thinned and corrupted "
          "six times a second at low stability: industrial grind that degrades as you hold it.");
      b.set(P_A_POS, kSaw).unison(0, 3, 0.1f, 0.8f, 0.3f)
       .genetic(0, PB_METAL, XO_DOMINANT, 0.8f, CK_FREE, 6.0f, 0.6f, MU_THIN, 0.1f, LK_12, 25.0f)
       .subOsc(2, 0.4f).filter(1, FilterType::BP24, 1200.0f, 0.4f, 0.4f).lfo(1, 0, true, D1_2).mod(L1, P_F1_CUTOFF, 0.3f)
       .env(1, 5.0f, 400.0f, 1.0f, 300.0f).dist(1, 0.45f, 0.6f);
      add(b, -8.0f); }
    { B b("Mutating Percussion", "Genetic", "A short pluck whose waveform mutates on every hit with no stability: a new "
          "metallic tone each time. Play a pattern on one note.");
      b.set(P_A_POS, kSquare).genetic(0, PB_METAL, XO_RANDOM, 0.5f, CK_NOTE, 0.0f, 0.9f, MU_MIXED, 0.0f, LK_FUND, 5.0f)
       .filter(1, FilterType::LP12, 5000.0f, 0.3f).env(1, 0.5f, 180.0f, 0.0f, 120.0f)
       .env(2, 0.5f, 60.0f, 0.0f, 60.0f, -0.6f).mod(E2, -DST_PITCH, 0.15f).reverb(0, 0.2f, 0.4f);
      add(b, -6.0f); }
}

// MUTATOR X 0.2.0: the splice mutator (category "Splice"), from the MUTATOR v1 update's preset ideas.
void buildSplice(std::vector<Preset>& v)
{
    using namespace splice;
    auto add = [&](B& b, float master) { b.p.params[P_MASTER] = master; v.push_back(b.p); };
    { B b = reeseCore("Chopped Reese", "Reese whose osc A cycle is cut into 8 slices that shuffle and reverse every 1/8: "
                                       "the detuned growl turns into a chopped, talking roll. Bass lock holds the sub.");
      b.p.category = "Splice";
      b.splice(0, 2, ST_MIXED, 0.35f, 0.35f, 0.35f, gen::CK_TEMPO, (float)D1_8).dist(0, 0.3f, 0.5f);
      add(b, -6.0f); }
    { B b("Amen Slice Bass", "Splice", "A square-saw bass sliced into 16 that stutters and gates on the 1/16s, two slices "
          "at a time, like a break chopped across one cycle. Every 2nd tick only, so the pattern breathes.");
      b.set(P_A_POS, 0.8f).unison(0, 2, 0.08f, 0.8f, 0.2f).subOsc(0, 0.6f)
       .splice(0, 3, ST_STUTTER, 0.25f, 0.15f, 0.4f, gen::CK_TEMPO, (float)D1_16, 3).set(P_SP_EVERY, 1.0f)
       .filter(1, FilterType::LP24, 1400.0f, 0.25f, 0.3f, 0.4f).mono(10.0f).env(1, 1.0f, 250.0f, 0.9f, 90.0f).dist(1, 0.35f, 0.4f);
      add(b, -7.0f); }
    { B b("Reverse Hoover", "Splice", "Hoover table played through 4 slices that flip backwards on every new note: the "
          "rave hoover inside out. Glide between keys for the bends.");
      b.table(0, BuiltinTable::Hoover).set(P_A_POS, 0.35f).unison(0, 5, 0.22f, 0.8f, 0.6f)
       .splice(0, 1, ST_REVERSE, 0.5f, 0.4f, 0.2f, gen::CK_NOTE, 0.0f, 2)
       .filter(1, FilterType::LP12, 4500.0f, 0.2f).mono(60.0f).env(1, 4.0f, 400.0f, 0.9f, 300.0f).reverb(1, 0.25f, 0.5f);
      add(b, -8.0f); }
    { B b("Gated Organ Stab", "Splice", "Organ-ish square slices dropping out at random about four times a second, chance "
          "60%: a gated, stuttering stab. Play chords.");
      b.set(P_A_POS, kSquare).table(1, BuiltinTable::BasicShapes).set(P_B_ON, 1).set(P_B_POS, kSine).set(P_B_OCT, 1).set(P_B_LEVEL, 0.5f)
       .splice(0, 2, ST_GATE, 0.4f, 0.25f, 0.5f, gen::CK_RANDOM, 4.0f, 5).set(P_SP_CHANCE, 0.6f)
       .filter(1, FilterType::LP12, 3000.0f, 0.2f).env(1, 1.0f, 350.0f, 0.4f, 250.0f).chord(CH_MIN7).reverb(1, 0.3f, 0.55f);
      add(b, -13.0f); }
    { B b("Spliced DNA", "Splice", "Both mutators at once: a genetic saw bred with a vowel drifts on the beat while its "
          "cycle is sliced in 8 and mixed in at 70%. Mutations: Mid, so now and then a wild move.");
      b.set(P_A_POS, kSaw).unison(0, 3, 0.14f, 0.8f, 0.4f).subOsc(0, 0.5f)
       .genetic(0, gen::PB_VOWEL_A, gen::XO_BLEND, 0.5f, gen::CK_TEMPO, (float)D1_4, 0.4f, gen::MU_MIXED, 0.4f, 2, 120.0f)
       .splice(0, 2, ST_MIXED, 0.3f, 0.3f, 0.4f, gen::CK_TEMPO, (float)D1_8, 7).set(P_SP_MIX, 0.7f).set(P_MUT_INT, 1.0f)
       .filter(1, FilterType::LP24, 1800.0f, 0.25f, 0.2f, 0.3f).mono(25.0f).env(1, 2.0f, 300.0f, 1.0f, 150.0f);
      add(b, -7.0f); }
}

// MUTATOR X 0.3.0: the mitosis mutator (category "Mitosis"), re-voiced from the MUTATOR proof's four Mitosis presets.
void buildMitosis(std::vector<Preset>& v)
{
    using namespace mitosis;
    auto add = [&](B& b, float master) { b.p.params[P_MASTER] = master; v.push_back(b.p); };
    { B b = reeseCore("Dividing Reese", "One saw that divides into 2, 4, 8 cells on successive notes, then merges back: the "
                                        "Reese grows wider and thicker note by note and then collapses to one.");
      b.p.category = "Mitosis";
      b.set(P_B_ON, 0).mitosis(0, 2, ST_DIVIDE, 0.45f, 0.75f, 0.15f, gen::CK_NOTE, 0.0f, 520.0f, 4);
      add(b, -7.0f); }
    { B b("Breathing Supersaw", "Mitosis", "A saw colony of 8 cells drifting slowly apart in pitch and across the stereo "
          "field about once every two seconds, gliding for 1.5 s: a supersaw that breathes. Long release and reverb.");
      b.set(P_A_POS, kSaw).mitosis(0, 2, ST_DRIFT, 0.5f, 0.9f, 0.3f, gen::CK_FREE, 0.55f, 1500.0f, 8)
       .subOsc(1, 0.2f).filter(1, FilterType::LP12, 5500.0f, 0.15f).env(1, 600.0f, 1200.0f, 0.9f, 1800.0f).reverb(1, 0.4f, 0.75f);
      add(b, -8.0f); }
    { B b("Cell Pulse Stab", "Mitosis", "Each hit flips between one cell and the whole colony: one stab thin, the next "
          "wide and chorused. A quick glide; a dotted echo.");
      b.set(P_A_POS, 0.85f).mitosis(0, 2, ST_PULSE, 0.35f, 0.8f, 0.2f, gen::CK_NOTE, 0.0f, 80.0f, 11)
       .filter(1, FilterType::BP12, 1800.0f, 0.35f).env(1, 2.0f, 300.0f, 0.0f, 300.0f).delay(D1_8D, 0.45f, 0.3f);
      add(b, -8.0f); }
    { B b("Scatter Hoover", "Mitosis", "Hoover table as 4 cells that scatter to new pitches and places on every cycle of "
          "LFO 1, sometimes an octave away: the rave hoover splitting apart.");
      b.table(0, BuiltinTable::Hoover).set(P_A_POS, 0.5f).mitosis(0, 1, ST_SCATTER, 0.55f, 0.8f, 0.2f, gen::CK_LFO, 0.0f, 290.0f, 2)
       .set(P_MT_OCT, 1).lfo(1, 0, true, D1_2).subOsc(0, 0.35f).filter(1, FilterType::LP24, 4200.0f, 0.25f)
       .mono(40.0f).env(1, 30.0f, 600.0f, 0.8f, 600.0f);
      add(b, -9.0f); }
}

// MUTATOR X 0.4.0: the virus, spores and swarm mutators (categories "Virus", "Spores", "Swarm"), re-voiced from the
// MUTATOR presets of the same names. Built-in DNA: upstream Osc 2 / Osc 3 -> Other Osc, the rest one step down.
namespace newmut {
using V = B::Vir; using S = B::Spo; using W = B::Swm;
// a mono bass on one basic-shape oscillator with the sub routed direct
B bass(const char* name, const char* cat, const char* comment, float pos, float cutoff, float res, float sub, float drive)
{
    B b(name, cat, comment);
    b.set(P_A_POS, pos).set(P_A_LEVEL, 0.8f).subOsc(0, sub).filter(1, FilterType::LP24, cutoff, res, drive, 0.3f)
     .env(1, 3.0f, 400.0f, 0.9f, 200.0f).mono(30.0f);
    return b;
}
B pad(const char* name, const char* cat, const char* comment, float pos, float cutoff, float atk, float rel, float verb)
{
    B b(name, cat, comment);
    b.set(P_A_POS, pos).set(P_A_LEVEL, 0.8f).filter(1, FilterType::LP12, cutoff, 0.1f)
     .env(1, atk, 1000.0f, 0.9f, rel).reverb(1, verb, 0.75f, 0.8f);
    return b;
}
} // namespace newmut

void buildVirus(std::vector<Preset>& v)
{
    using namespace newmut;
    auto add = [&](B& b, float master) { b.p.params[P_MASTER] = master; v.push_back(b.p); };
    { B b = pad("Velvet Pad", "Virus", "A soft pad whose tone catches a Vocal infection on each note: the symbiotic "
                "virus blends a warm formant into the mids. It never recovers, so the colour keeps settling in.",
                0.4f, 1500.0f, 450.0f, 1600.0f, 0.3f);
      b.virus(0, 0, 3, V{.8f, .4f, .4f, .5f, .3f, .3f, .8f, .85f, .7f, .4f, .9f, .05f, .6f, 1.0f}, 101); add(b, -3.5f); }
    { B b = bass("Analog Warmth Bass", "Virus", "Mono bass with a gentle Hollow infection blended into the mids, "
                 "thickening the saw like an old analogue.", 0.4f, 1500.0f, 0.2f, 0.5f, 0.1f);
      b.virus(0, 0, 1, V{.7f, .3f, .35f, .45f, .35f, .2f, .6f, .8f, .65f, .2f, .95f, .05f, .35f, 1.0f}, 102); add(b, -6.5f); }
    { B b = bass("Dark Reese Parasite", "Virus", "A parasitic Growl virus eats the low mids of the saw and sits on "
                 "a resonant cluster: a darker, hungrier Reese.", 0.4f, 1500.0f, 0.2f, 0.6f, 0.15f);
      b.unison(0, 3, 0.16f, 0.8f, 0.35f).virus(0, 1, 5, V{.85f, .4f, .3f, .5f, .55f, .32f, .55f, .75f, .6f, .3f, .9f, .1f, .3f, 1.0f}, 103);
      add(b, -7.0f); }
    { B b = bass("Liquid Pulse Roller", "Virus", "Pulse infection: the Vocal cluster throbs through the bass, a "
                 "rolling liquid movement on every note.", 0.4f, 2000.0f, 0.15f, 0.55f, 0.1f);
      b.virus(0, 7, 3, V{.85f, .3f, .3f, .35f, .6f, .55f, .55f, .6f, .55f, .1f, .9f, 0.0f, .1f, 1.0f}, 104); add(b, -6.5f); }
    { B b = bass("Bristol Roller", "Virus", "Fast-incubating Growl pulse: the roller bass of Bristol jungle, the "
                 "infection hitting almost as the note starts.", 0.4f, 1800.0f, 0.2f, 0.7f, 0.2f);
      b.virus(0, 7, 5, V{.9f, .5f, .25f, .3f, .7f, .4f, .55f, .55f, .6f, .1f, .9f, 0.0f, .05f, 1.0f}, 105); add(b, -8.0f); }
    { B b = bass("Organic Sub", "Virus", "A subharmonic Hollow infection: the virus adds a cycle an octave down, "
                 "fully protecting the fundamental. Organic weight under a plain tone.", 0.2f, 600.0f, 0.1f, 0.25f, 0.0f);
      b.virus(0, 4, 1, V{.85f, .2f, .3f, .4f, .3f, .2f, 1.0f, .8f, .75f, .2f, .95f, 0.0f, .25f, 1.0f}, 106); add(b, -4.5f); }
    { B b = bass("Neuro Cluster Growl", "Virus", "Resonant Growl cluster on a driven bass, with LFO 1 working the "
                 "filter on the beat for neuro talk.", 0.4f, 2700.0f, 0.25f, 0.55f, 0.3f);
      b.virus(0, 3, 5, V{1.0f, .5f, .3f, .3f, .8f, .5f, .5f, .6f, .45f, .15f, .85f, .1f, .1f, 1.0f}, 107).lfo(1, 0, true, 7).mod(L1, P_F1_CUTOFF, 0.25f);
      add(b, -7.5f); }
    { B b = bass("Formant Talker", "Virus", "Formant infection with a Vocal DNA: the bass speaks as each note is "
                 "infected.", 0.4f, 3600.0f, 0.15f, 0.5f, 0.15f);
      b.virus(0, 2, 3, V{.9f, .4f, .3f, .35f, .6f, .5f, .6f, .7f, .5f, .1f, .9f, 0.0f, .15f, 1.0f}, 108); add(b, -6.5f); }
    { B b("Vowel Lead", "Virus", "A lead that turns into a vowel as each note is infected by the Vocal DNA.");
      b.set(P_A_POS, 0.4f).set(P_A_LEVEL, 0.8f).filter(1, FilterType::LP12, 3600.0f, 0.1f).env(1, 20.0f, 600.0f, 0.85f, 500.0f)
       .mono(40.0f).virus(0, 2, 3, V{.85f, .3f, .5f, .3f, .55f, .15f, .8f, .75f, .45f, .2f, .9f, 0.0f, .3f, 1.0f}, 109)
       .chorus(0, 0.2f).reverb(0, 0.15f, 0.5f);
      add(b, 0.0f); }
    { B b = pad("Metallic Drift", "Virus", "Magnetic Bell infection: the partials are pulled toward the virus and the "
                "tone drifts metallic as it settles.", 0.4f, 2700.0f, 100.0f, 1200.0f, 0.35f);
      b.virus(0, 5, 2, V{.85f, .5f, .55f, .3f, .6f, .4f, .8f, .75f, .4f, .3f, .85f, .1f, .4f, 1.0f}, 110); add(b, -6.0f); }
    { B b = bass("Industrial Bass", "Virus", "Aggressive Growl infection on a driven bass: hard, clanking and dirty.",
                 0.4f, 2000.0f, 0.2f, 0.5f, 0.35f);
      b.virus(0, 11, 5, V{.9f, .4f, .4f, .4f, .7f, .3f, .5f, .6f, .45f, .1f, .85f, .1f, .05f, 1.0f}, 111); add(b, -7.5f); }
    { B b = pad("Alien Choir", "Virus", "Phase infection with a new random DNA on every note and low coherence: a "
                "choir that never sings the same vowel twice.", 0.4f, 2000.0f, 600.0f, 2000.0f, 0.4f);
      b.virus(0, 8, 6, V{.85f, .8f, .5f, .5f, .4f, .35f, .8f, .8f, .6f, .3f, .5f, .1f, .6f, 1.0f}, 112); add(b, -2.5f); }
    { B b("Dusty Keys", "Virus", "Keys whose Glass infection decays away as the note rings: bright at first, dusty after.");
      b.set(P_A_POS, 0.2f).set(P_A_LEVEL, 0.8f).filter(1, FilterType::LP12, 3600.0f, 0.1f).env(1, 2.0f, 1200.0f, 0.35f, 800.0f)
       .virus(0, 10, 4, V{.9f, .4f, .5f, .4f, .3f, .35f, .9f, .7f, .4f, .2f, .9f, 0.0f, .05f, 1.0f}, 113);
      add(b, -5.0f); }
    { B b = pad("Jungle Atmosphere", "Virus", "Dormant Vocal infection that wakes slowly under a long swell: the "
                "background haze of an atmospheric jungle tune.", 0.4f, 1500.0f, 900.0f, 2500.0f, 0.45f);
      b.virus(0, 6, 3, V{.85f, .5f, .45f, .5f, .35f, .3f, .85f, .85f, .65f, .6f, .85f, .1f, .7f, 1.0f}, 114); add(b, -0.5f); }
    { B b("Expressive Lead", "Virus", "Adaptive Glass infection that follows how hard and how high you play.");
      b.set(P_A_POS, 0.4f).set(P_A_LEVEL, 0.8f).filter(1, FilterType::LP12, 2700.0f, 0.15f).env(1, 10.0f, 600.0f, 0.85f, 400.0f)
       .mono(40.0f).virus(0, 9, 4, V{.9f, .3f, .35f, .35f, .5f, .25f, .85f, .75f, .5f, .2f, .9f, 0.0f, .45f, 1.0f}, 115)
       .chorus(0, 0.15f);
      add(b, 0.0f); }
    { B b = bass("Corrupted Reese", "Virus", "Aggressive random-DNA infection with heavy memory and little "
                 "protection: the Reese is eaten from the inside.", 0.4f, 1100.0f, 0.25f, 0.5f, 0.3f);
      b.unison(0, 3, 0.16f, 0.8f, 0.35f).virus(0, 11, 6, V{1.0f, .7f, .5f, .35f, .9f, .45f, .3f, .4f, .15f, 0.0f, .4f, .4f, .05f, 1.0f}, 116);
      add(b, -7.0f); }
}

void buildSpores(std::vector<Preset>& v)
{
    using namespace newmut;
    using gen::CK_FREE; using gen::CK_NOTE;
    auto add = [&](B& b, float master) { b.p.params[P_MASTER] = master; v.push_back(b.p); };
    auto reese = [](const char* name, const char* comment) {
        B b = reeseCore(name, comment); b.p.category = "Spores"; return b; };
    { B b = pad("Endless Cloud Pad", "Spores", "A pad that leaves a long cloud of grains behind it, fed back and "
                "sprayed: hold a chord and let go.", 0.5f, 1500.0f, 300.0f, 800.0f, 0.25f);
      b.table(0, BuiltinTable::HarmonicSweep).set(P_A_POS, 0.4f)
       .spores(2, 1, S{.75f, .7f, .55f, .45f, .35f, .3f, 1.0f, .4f}, CK_NOTE, 61)
       .set(P_SO_TAIL, .78f).set(P_SO_FEEDBACK, .35f).set(P_SO_SPRAY, .3f).set(P_SO_TONE, .42f); add(b, -2.0f); }
    { B b = reese("Frozen Reese Bloom", "A Reese whose grains scan slowly through the recent past and hang on after "
                  "the note: the bass blooms into a frozen cloud.");
      b.spores(2, 4, S{.65f, .55f, .55f, .4f, .2f, .4f, 1.0f, .5f}, CK_NOTE, 62)
       .set(P_SO_TAIL, .85f).set(P_SO_POSITION, .25f).set(P_SO_SCAN, .6f).set(P_SO_TONE, .45f); add(b, -6.5f); }
    { B b("Chord Spores Keys", "Spores", "Plucked keys whose grains play a major chord on the 1/8: one finger, a "
          "shimmering chord.");
      b.set(P_A_POS, 0.2f).set(P_A_LEVEL, 0.8f).filter(1, FilterType::LP12, 3600.0f, 0.1f).env(1, 2.0f, 800.0f, 0.4f, 500.0f)
       .spores(2, 2, S{.7f, .45f, .5f, .3f, .7f, .4f, 1.0f, .4f}, CK_NOTE, 63, 1)
       .set(P_SO_TAIL, .6f).set(P_SO_SPRAY, .15f).set(P_SO_TONE, .55f).set(P_SO_CHORD, 1).set(P_SO_SYNC, 2)
       .reverb(1, 0.25f, 0.7f); add(b, -1.5f); }
    { B b = pad("Feedback Garden", "Spores", "Vowels fed into a cloud with heavy feedback and spray, mutating freely: "
                "a garden that keeps growing.", 0.5f, 2000.0f, 400.0f, 1000.0f, 0.0f);
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.5f).set(P_REV_ON, 0)
       .spores(2, 1, S{.8f, .65f, .5f, .5f, .4f, .3f, 1.0f, .6f}, CK_FREE, 64, 2)
       .set(P_SO_TAIL, .9f).set(P_SO_FEEDBACK, .75f).set(P_SO_SPRAY, .5f).set(P_SO_TONE, .4f); add(b, -1.0f); }
    { B b("Lofi Grain Stab", "Spores", "A pulse-organ stab stuttered on the 1/16 through a lo-fi cloud.");
      b.table(0, BuiltinTable::PwmSweep).set(P_A_POS, 0.4f).set(P_A_LEVEL, 0.8f).filter(1, FilterType::LP24, 2700.0f, 0.2f, 0.1f)
       .env(1, 1.0f, 300.0f, 0.35f, 200.0f)
       .spores(2, 3, S{.7f, .35f, .6f, .25f, .5f, .4f, .8f, .5f}, CK_NOTE, 65, 1)
       .set(P_SO_TAIL, .5f).set(P_SO_LOFI, .5f).set(P_SO_POSITION, .12f).set(P_SO_TONE, .55f).set(P_SO_SYNC, 4);
      add(b, -1.0f); }
    { B b = bass("Ducking Spore Bass", "Spores", "A sub-style cloud under the bass that ducks while you play and "
                 "swells up in the gaps.", 0.4f, 800.0f, 0.2f, 0.6f, 0.1f);
      b.spores(2, 5, S{.6f, .5f, .5f, .3f, .6f, .4f, .9f, .4f}, CK_NOTE, 66, 3)
       .set(P_SO_TAIL, .55f).set(P_SO_DUCK, .8f).set(P_SO_TONE, .4f); add(b, -3.5f); }
    { B b = pad("Spore Cloud Pad", "Spores", "Soft strings in a slowly re-seeding grain cloud.", 0.4f, 1500.0f, 500.0f,
                2000.0f, 0.3f);
      b.table(0, BuiltinTable::HarmonicSweep).subOsc(1, 0.1f)
       .spores(0, 1, S{.65f, .65f, .5f, .45f, .3f, .35f, .9f, .5f}, CK_FREE, 3); add(b, -2.0f); }
    { B b = pad("Shimmer Spores", "Spores", "Shimmer grains pitched up over a bright tone; long tail.", 0.2f, 3600.0f,
                50.0f, 2000.0f, 0.35f);
      b.spores(0, 2, S{.6f, .7f, .45f, .5f, .8f, .3f, 1.0f, .4f}, CK_NOTE, 7); add(b, -4.0f); }
    { B b = reese("Stutter Roller", "Reese with narrow 1/16 stutter grains: the roller bass that skips.");
      b.spores(0, 3, S{.7f, .4f, .6f, .1f, .25f, .4f, .4f, .4f}, CK_NOTE, 11).set(P_SO_SYNC, 4); add(b, -7.5f); }
    { B b = reese("Scattered Reese", "Reese scattered across the stereo field in wide, slightly reversed grains.");
      b.spores(0, 4, S{.5f, .5f, .55f, .6f, .2f, .45f, 1.0f, .6f}, CK_FREE, 21).set(P_SO_REVERSE, .1f); add(b, -8.5f); }
    { B b = bass("Sub Spore Bass", "Spores", "Sub-style grains folded under a plain bass.", 0.4f, 800.0f, 0.2f, 0.4f, 0.1f);
      b.spores(0, 5, S{.45f, .55f, .45f, .2f, .7f, .4f, .3f, .3f}, CK_NOTE, 31); add(b, -1.0f); }
    { B b("Glitch Spores", "Spores", "Tiny, dense, reversed grains on the 1/16 triplet over a gritty digital table.");
      b.table(0, BuiltinTable::DigitalGrit).set(P_A_POS, 0.3f).set(P_A_LEVEL, 0.8f).subOsc(1, 0.2f)
       .filter(1, FilterType::LP12, 2700.0f, 0.2f).env(1, 2.0f, 500.0f, 0.7f, 300.0f)
       .spores(0, 6, S{.7f, .2f, .7f, .6f, .6f, .6f, 1.0f, .8f}, CK_FREE, 41).set(P_SO_REVERSE, .2f).set(P_SO_SYNC, 5);
      add(b, 2.0f); }
    { B b = pad("Dormant Choir", "Spores", "A vowel choir whose cloud lies dormant until the note has been held a "
                "while, then wakes.", 0.5f, 2000.0f, 800.0f, 2500.0f, 0.35f);
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.5f).set(P_E1_S, 1.0f).set(P_E1_A, 500.0f)
       .spores(0, 1, S{.5f, .75f, .55f, .7f, .35f, .3f, 1.0f, .5f}, CK_FREE, 51).set(P_SO_DORMANT, 1); add(b, 5.0f); }
}

void buildSwarm(std::vector<Preset>& v)
{
    using namespace newmut;
    using gen::CK_FREE; using gen::CK_NOTE;
    auto add = [&](B& b, float master) { b.p.params[P_MASTER] = master; v.push_back(b.p); };
    { B b = pad("Swarm Drone", "Swarm", "Six drone voices around one oscillator, drifting freely and slowly "
                "re-gathering.", 0.3f, 1500.0f, 600.0f, 1500.0f, 0.35f);
      b.subOsc(1, 0.3f).swarm(0, 6, 3, 0, W{.9f, .8f, .2f, .35f, .3f, 0.0f, .6f, .15f, .5f}, CK_FREE, 101); add(b, -1.0f); }
    { B b = reeseCore("Cluster Reese", "A tight four-voice cluster of saws around the Reese, re-clustering on each note.");
      b.p.category = "Swarm";
      b.swarm(0, 1, 2, 0, W{.85f, .58f, .9f, .5f, .15f, 0.0f, .35f, .3f, .4f}, CK_NOTE, 102); add(b, -7.5f); }
    { B b("Swarm Bells", "Swarm", "Six sine voices tuned to bell ratios: every note rings a new bell.");
      b.set(P_A_POS, kSine).set(P_A_LEVEL, 0.8f).filter(1, FilterType::LP12, 5000.0f, 0.1f).env(1, 2.0f, 1200.0f, 0.0f, 1200.0f)
       .swarm(0, 4, 3, 0, W{1.0f, .9f, 0.0f, .3f, .1f, 0.0f, .15f, .3f, .6f}, CK_NOTE, 103).reverb(1, 0.3f, 0.8f, 0.8f);
      add(b, -3.5f); }
    { B b = reeseCore("FM Swarm Growl", "Chaotic four-voice swarm with strong warp and a little ring: the voices "
                      "modulate each other into a growl.");
      b.p.category = "Swarm";
      b.set(P_F1_RES, 0.35f).swarm(0, 5, 2, 0, W{.85f, .62f, .4f, .85f, .3f, .2f, .2f, .35f, .6f}, CK_NOTE, 104);
      add(b, -7.0f); }
    { B b = pad("Minor Swarm Choir", "Swarm", "A vowel choir of four voices on a minor chord.", 0.4f, 2000.0f, 400.0f,
                1200.0f, 0.35f);
      b.table(0, BuiltinTable::Vowels).swarm(0, 2, 2, 2, W{.85f, .8f, .5f, .42f, .2f, 0.0f, .5f, .2f, .5f}, CK_NOTE, 105);
      add(b, 1.5f); }
    { B b("Harmonic Swarm Organ", "Swarm", "Six sine voices on harmonics: an organ drawbar set that changes each note.");
      b.set(P_A_POS, kSine).set(P_A_LEVEL, 0.8f).subOsc(1, 0.2f).filter(1, FilterType::LP12, 3600.0f, 0.1f)
       .env(1, 5.0f, 300.0f, 0.8f, 250.0f)
       .swarm(0, 3, 3, 0, W{1.0f, .9f, 0.0f, .5f, .05f, 0.0f, .1f, .3f, .5f}, CK_NOTE, 106);
      add(b, -6.0f); }
}

// 0.4.6 jungle / drum & bass pack: 10 reese, 6 sub, 6 hoover / stab, 4 pads, 4 FX. Uses the newer engine parts
// (character oscillator, Reese drift and growl, sub guardian, Mega filters, performer swing / feel / fills, LFO
// jump, chord memory, pad scenes, filth). Masters set in buildPack's table below.
void buildPack(std::vector<Preset>& v)
{
    std::vector<Preset> pk;
    auto add = [&](B& b) { pk.push_back(b.p); };
    auto rs = [](const char* name, const char* comment) {
        B b = reeseCore(name, comment);
        b.p.category = "Reese";
        return b;
    };

    // ------------------------------------------------------------------ REESE
    { B b = rs("Drift Reese", "Reese whose detune never sits still (Drift), sub guardian keeping the low end mono and "
                              "clean. Macro 1 filter, Macro 2 detune, mod wheel = filth.");
      b.reese(0.6f, 0.35f, 0.0f).guard(110.0f, 0.0f, 0.3f).set(P_FILTH, 0.7f).dist(0, 0.3f, 0.5f); add(b); }
    { B b = rs("Growl Reese", "Growl on a 1/8 LFO: cutoff, drive, positions and warps talk together. Macro 3 = growl depth.");
      b.table(0, BuiltinTable::Growl).set(P_A_POS, 0.3f).reese(0.3f, 0.3f, 0.0f).set(P_RS_G_CUT, 2.5f)
       .lfo(1, 0, true, D1_8, 1).mod(L1, P_RS_GROWL, 0.6f, M3).guard(120.0f).macros({0.0f, 0.0f, 0.8f}).ott(0.4f); add(b); }
    { B b = rs("Neuro Jump", "Formant neuro bass; the wobble LFO jumps x4 (1/4 to 1/16) while Macro 4 is up. Filth on the wheel.");
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.2f).filter(2, FilterType::Formant, 900.0f, 0.5f).set(P_FILTER_BLEND, 1.0f)
       .lfo(1, 0, true, D1_4, 1).set(P_L1_JUMP, 3.0f).set(P_LJ_MACRO, 3.0f).mod(L1, P_A_POS, 0.45f).mod(L1, P_F2_CUTOFF, 0.3f)
       .reese(0.3f, 0.4f, 0.3f).set(P_FILTH, 0.9f).guard(130.0f).ott(0.6f).dist(2, 0.25f, 0.4f); add(b); }
    { B b = rs("Hoover Reese Stack", "Wavetable Reese over the Hoover unit's two beating saws, drifting apart.");
      b.co(kCharHooverReese, 0.6f, 0.5f, 0.3f, 0.2f, 0.0f).reese(0.45f, 0.25f, 0.0f).guard(110.0f).chorus(1, 0.2f); add(b); }
    { B b = rs("Steppa Reese", "Performer 1 rolls the filter in 1/16s with swing and a fill at the end of every 4 bars.");
      b.perf(1, D1_16, {1, 0.3f, 0.7f, 0.2f, 1, 0.4f, 0.8f, 0.1f, 1, 0.3f, 0.7f, 0.2f, 1, 0.5f, 0.9f, 0.3f}, {5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5})
       .groove(1, 0.45f, 0, 2).mod(P1, P_F1_CUTOFF, 0.4f).reese(0.3f, 0.3f, 0.0f).guard(120.0f).dist(0, 0.3f, 0.5f); add(b); }
    { B b = rs("Half-time Reese", "The same roll at half time, with x3 roll curves on the off-beats: halftime / 85 BPM weight.");
      b.perf(1, D1_16, {1, 0.5f, 0.9f, 0.4f, 1, 0.5f, 0.9f, 0.4f}, {3, 25, 5, 25, 3, 25, 5, 25})
       .groove(1, 0.0f, 1, 0).mod(P1, P_F1_CUTOFF, 0.45f).reese(0.4f, 0.2f, 0.1f).guard(120.0f).dist(0, 0.35f, 0.5f); add(b); }
    { B b = rs("Ladder Reese", "Mega ladder filter driven hard, 24 dB. Macro 1 opens it.");
      b.model(1, M_LADDER, K_LP, S_24).set(P_F1_CUTOFF, 700.0f).set(P_F1_RES, 0.35f).set(P_F1_DRIVE, 0.6f)
       .reese(0.35f, 0.3f, 0.0f).guard(120.0f); add(b); }
    { B b = rs("303 Reese", "TB-303 model at 18 dB with an accenting performer: acid meets Reese.");
      b.model(1, M_303, K_LP, S_18).set(P_F1_CUTOFF, 500.0f).set(P_F1_RES, 0.6f)
       .perf(1, D1_16, {1, 0.2f, 0.6f, 0.2f, 0.9f, 0.2f, 0.5f, 1}, {5, 5, 5, 5, 5, 5, 5, 5}).mod(P1, P_F1_CUTOFF, 0.5f)
       .reese(0.25f, 0.3f, 0.0f).guard(120.0f).dist(1, 0.25f, 0.4f); add(b); }
    { B b("Rollers Reese", "Reese", "The Rollers unit alone: clean sub under drifting saws, drive only on the top.");
      b.oscOff(0).co(kCharRollSubReese, 0.9f, 0.45f, 0.6f, 0.35f, 0.0f).filter(1, FilterType::LP24, 2500.0f, 0.1f)
       .env(1, 2.0f, 300.0f, 1.0f, 120.0f).mono(30.0f).mod(M1, P_F1_CUTOFF, 0.35f).mod(M2, P_CO_TIMBRE, 0.4f).ott(0.3f); add(b); }
    { B b = rs("Dread Reese", "Reese with Dread Bass's backwards-303 sweep layered in, Amiga crunch on the wheel.");
      b.co(kCharDread, 0.55f, 0.6f, 0.55f, 0.3f, 0.0f, 0.0f, 0.4f).set(P_FILTH, 0.6f).reese(0.3f, 0.3f, 0.0f).guard(120.0f)
       .fx(0, "Amiga", 0.35f); add(b); }

    // ------------------------------------------------------------------ SUB
    { B b("Guardian Sub", "Sub", "Triangle and sine sub through a tube drive, with the sub guardian keeping the lowest octave pure.");
      b.table(0, BuiltinTable::BasicShapes).set(P_A_POS, kTri).subOsc(0, 0.7f).filter(1, FilterType::LP24, 1200.0f, 0.0f)
       .env(1, 2.0f, 200.0f, 1.0f, 90.0f).mono(25.0f).guard(100.0f, 0.0f, 0.35f).dist(0, 0.5f, 0.7f); add(b); }
    { B b("Rollers Sub", "Sub", "The Rollers sine sub with a short pitch drop on every note: steppers' weight.");
      b.oscOff(0).co(kCharRollSub, 1.0f, 0.3f, 0.2f, 0.15f, 0.0f, 0.25f, 0.2f).set(P_F1_ON, 0)
       .env(1, 1.0f, 300.0f, 1.0f, 100.0f).mono(20.0f); add(b); }
    { B b("808 Drop", "Sub", "Long sine boom with a fifth-down pitch drop, driven, guarded below 90 Hz.");
      b.set(P_A_POS, kSine).env(1, 0.5f, 1500.0f, 0.0f, 400.0f).env(2, 0.5f, 120.0f, 0.0f, 80.0f, -0.6f)
       .mod(E2, -DST_PITCH, 0.3f).mono(0.0f, false).set(P_F1_ON, 0).guard(90.0f, 0.0f, 0.4f).dist(0, 0.55f, 0.6f, 5000.0f); add(b); }
    { B b("Donk Sub", "Sub", "Dread Bass's donk: the resonance lands on the 5th harmonic and rings out.");
      b.oscOff(0).co(kCharDonk, 1.0f, 0.68f, 0.7f, 0.1f, 0.35f, 0.0f, 0.3f).set(P_F1_ON, 0)
       .env(1, 1.0f, 400.0f, 0.0f, 150.0f).mono(0.0f, false); add(b); }
    { B b("Pluck Sub", "Sub", "Short sine-triangle pluck for fast basslines; velocity opens it.");
      b.set(P_A_POS, 0.15f).subOsc(0, 0.5f).filter(1, FilterType::LP12, 600.0f, 0.1f, 0.2f, 0.5f)
       .env(1, 1.0f, 220.0f, 0.0f, 80.0f).env(2, 0.5f, 120.0f, 0.0f, 60.0f).mod(E2, P_F1_CUTOFF, 0.3f).mod(VEL, P_F1_CUTOFF, 0.2f)
       .mono(0.0f, false); add(b); }
    { B b("Tri Sub Drive", "Sub", "Triangle sub through the Drive insert; above 120 Hz it gets dirty, below stays clean.");
      b.set(P_A_POS, kTri).set(P_F1_ON, 0).env(1, 1.0f, 300.0f, 1.0f, 100.0f).mono(25.0f).guard(120.0f, 0.0f, 0.2f)
       .fx(0, "Drive", 1.0f, {0.7f}); add(b); }

    // ------------------------------------------------------------------ HOOVER / STAB
    { B b("Unit Hoover", "Hoover", "The Hoover unit: PWM-saw stack with a pitch dive on every note and ensemble.");
      b.oscOff(0).co(kCharHoover, 1.0f, 0.5f, 0.6f, 0.15f, 0.25f, 0.5f, 0.35f).filter(1, FilterType::LP24, 6000.0f, 0.1f)
       .env(1, 3.0f, 400.0f, 0.9f, 250.0f).mono(70.0f).chorus(1, 0.4f).reverb(0, 0.15f, 0.4f); add(b); }
    { B b("Mentasm Unit", "Hoover", "Mentasm mode: an octave-down PWM-saw growls under the stack. Macro 1 = PWM.");
      b.oscOff(0).co(kCharMentasm, 1.0f, 0.55f, 0.5f, 0.25f, 0.2f, 0.35f, 0.4f).filter(1, FilterType::LP24, 4500.0f, 0.15f)
       .env(1, 5.0f, 400.0f, 0.9f, 300.0f).mono(90.0f).mod(M1, P_CO_CHAR, 0.4f).chorus(1, 0.35f); add(b); }
    { B b("Rave Scream", "Hoover", "Rave mode: octave-up scream layer, driven, ping-pong 1/8.");
      b.oscOff(0).co(kCharRave, 1.0f, 0.6f, 0.7f, 0.45f, 0.1f, 0.4f, 0.3f).filter(1, FilterType::LP24, 8000.0f, 0.1f)
       .env(1, 2.0f, 300.0f, 0.9f, 200.0f).mono(50.0f).delay(D1_8, 0.35f, 0.2f); add(b); }
    { B b("Rave Stab Chord", "Stab", "One finger, a whole rave stab (Chord: Rave Stab). Snappy saws into a plate.");
      b.set(P_A_POS, kSaw).unison(0, 3, 0.12f, 0.7f, 0.5f).filter(1, FilterType::LP24, 2500.0f, 0.2f)
       .env(1, 1.0f, 300.0f, 0.0f, 200.0f).env(2, 0.5f, 200.0f, 0.0f, 100.0f).mod(E2, P_F1_CUTOFF, 0.35f).chord(CH_RAVE)
       .set(P_VOICES, 8.0f).reverb(0, 0.25f, 0.45f); add(b); }
    { B b("Dub Stab Chord", "Stab", "Dub Stab chord memory into the Dub Delay: one key, the whole skank.");
      b.set(P_A_POS, kSquare).filter(1, FilterType::BP12, 1200.0f, 0.3f).env(1, 0.5f, 180.0f, 0.0f, 120.0f).chord(CH_DUB)
       .set(P_VOICES, 8.0f).fx(2, "Dub Delay", 0.4f).reverb(1, 0.25f, 0.6f); add(b); }
    { B b("Hoover Oct Stab", "Stab", "The Hoover unit with Chord: Hoover Oct (an octave below and above): the hoover chord.");
      b.oscOff(0).co(kCharHoover, 0.8f, 0.45f, 0.6f, 0.2f, 0.0f, 0.3f, 0.3f).chord(CH_HOOVER_OCT).set(P_VOICES, 8.0f)
       .filter(1, FilterType::LP24, 5000.0f, 0.1f).env(1, 2.0f, 500.0f, 0.6f, 300.0f).chorus(1, 0.3f).reverb(0, 0.2f, 0.5f); add(b); }

    // ------------------------------------------------------------------ PADS
    { B b("Reinforced Pad", "Pad", "Wide saw pad through the Ensemble and Super-Massive: 94-era atmospherics.");
      b.set(P_A_POS, kSaw).unison(0, 5, 0.2f, 0.8f, 0.9f).filter(1, FilterType::LP12, 2200.0f, 0.1f)
       .env(1, 600.0f, 1000.0f, 0.8f, 1800.0f).lfo(1, 0, false, 0.15f, 1).mod(L1, P_F1_CUTOFF, 0.12f)
       .fx(0, "Ensemble", 0.5f).fx(2, "Super-Massive", 0.4f); add(b); }
    { B b("Dread Pad", "Pad", "Minor 9 from every key (chord memory), slow filter, vinyl air. Keep it to single notes.");
      b.set(P_A_POS, 0.55f).unison(0, 3, 0.1f, 0.6f, 0.8f).set(P_VOICES, 8.0f).chord(CH_MIN9).filter(1, FilterType::LP24, 1400.0f, 0.15f)
       .env(1, 800.0f, 1200.0f, 0.8f, 2000.0f).set(P_NOISE_ON, 1).set(P_NOISE_TYPE, 3.0f).set(P_NOISE_LEVEL, 0.1f)
       .reverb(1, 0.4f, 0.8f, 0.8f); add(b); }
    { B b("Amen Air", "Pad", "Vowel table drifting through the SP-1200: grainy, breathing pad for intros.");
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.3f).unison(0, 3, 0.1f, 0.6f, 0.7f).filter(1, FilterType::LP12, 3000.0f, 0.1f)
       .env(1, 500.0f, 1000.0f, 0.8f, 1500.0f).lfo(1, 6, false, 0.2f, 1).mod(L1, P_A_POS, 0.25f)
       .fx(0, "SP-1200", 0.6f).reverb(1, 0.35f, 0.7f); add(b); }
    { B b("Scene Pad", "Pad", "Built for pad scenes: Macro 1 filter, 2 detune, 3 table position, 4 reverb send. Scenes 1-16 "
                              "climb from dark to wide open; turn Scene Pads on and play pads A01-A16.");
      b.table(0, BuiltinTable::HarmonicSweep).set(P_A_POS, 0.2f).unison(0, 5, 0.08f, 0.7f, 0.9f).filter(1, FilterType::LP24, 500.0f, 0.15f)
       .env(1, 400.0f, 1000.0f, 0.85f, 1500.0f).mod(M1, P_F1_CUTOFF, 0.55f).mod(M2, P_A_DETUNE, 0.4f).mod(M3, P_A_POS, 0.6f)
       .set(P_SCENE_MORPH, 1200.0f).reverb(1, 0.3f, 0.7f); add(b); }

    // ------------------------------------------------------------------ FX
    { B b("Dive Bomb", "FX", "The Hoover unit's dive at full depth and length: a two-octave swoop into a hall.");
      b.oscOff(0).co(kCharHoover, 1.0f, 0.6f, 0.7f, 0.3f, 0.0f, 1.0f, 0.85f).set(P_F1_ON, 0).env(1, 2.0f, 2000.0f, 0.7f, 800.0f)
       .reverb(1, 0.4f, 0.75f); add(b); }
    { B b("Jump Siren", "FX", "Siren on an LFO that jumps x4 faster while Macro 4 is up: ride it into the drop.");
      b.set(P_A_POS, kTri).set(P_F1_ON, 0).lfo(1, 1, true, D1_2, 1).set(P_L1_JUMP, 3.0f).set(P_LJ_MACRO, 3.0f)
       .mod(L1, -DST_PITCH, 0.3f).fx(2, "Tape Echo", 0.3f).reverb(0, 0.2f, 0.5f); add(b); }
    { B b("Rewind", "FX", "Hold a note: the pitch winds down two octaves over two seconds, through a tape echo.");
      b.set(P_A_POS, kSaw).unison(0, 3, 0.1f, 0.6f, 0.6f).filter(1, FilterType::LP24, 4000.0f, 0.1f)
       .env(2, 2000.0f, 100.0f, 1.0f, 100.0f).mod(E2, -DST_PITCH, -1.0f).set(P_BEND_RANGE, 24.0f)
       .fx(2, "Tape Echo", 0.35f); add(b); }
    { B b("Filth Sweep", "FX", "Noise and growl table swept up by an envelope; the mod wheel adds filth on top.");
      b.table(0, BuiltinTable::Growl).set(P_NOISE_ON, 1).set(P_NOISE_LEVEL, 0.3f).filter(1, FilterType::BP24, 400.0f, 0.4f)
       .env(2, 2500.0f, 500.0f, 1.0f, 500.0f).mod(E2, P_F1_CUTOFF, 0.7f).mod(E2, P_A_POS, 0.8f).set(P_FILTH, 1.0f)
       .reese(0.0f, 0.3f, 0.2f, false).reverb(1, 0.3f, 0.7f); add(b); }

    // Gain staging (as the originals: the golden-test performance peaks near -3 dBFS)
    static const float master[] = {
        -6.5f, -4.0f, -5.5f, -5.5f, -7.0f, -8.5f, -4.5f, -9.0f, -2.5f, -6.5f,
        -6.5f, -3.5f, -5.5f, -4.5f, -6.5f, -1.5f,
        -2.0f, -3.5f, -2.5f, -10.0f, -11.5f, -7.5f,
        -8.5f, -0.5f, -3.0f, -2.0f,
        -4.0f, -2.5f, -2.0f, -1.0f};
    static_assert(sizeof master / sizeof master[0] == 30, "one master per pack preset");
    for (size_t i = 0; i < pk.size() && i < 30; ++i) pk[i].params[P_MASTER] = master[i];
    for (auto& p : pk) v.push_back(p);
}

std::vector<Preset> build()
{
    std::vector<Preset> v;
    auto add = [&](B& b) { v.push_back(b.p); };

    // ------------------------------------------------------------------ BASS
    { B b = reeseCore("Classic Reese", "Two detuned saws and a clean sub. Macro 1 opens the filter, Macro 2 widens the detune.");
      b.dist(0, 0.2f, 0.5f); add(b); }
    { B b = reeseCore("Moving Reese", "Reese with a bar-long filter sweep and a drifting detune. Mod wheel deepens the sweep.");
      b.lfo(1, 1, true, D1BAR).lfo(2, 0, false, 0.15f, 1)
       .mod(L1, P_F1_CUTOFF, 0.25f).mod(L2, P_A_DETUNE, 0.25f).mod(MW, P_F1_CUTOFF, 0.3f, L1)
       .chorus(0, 0.2f).dist(0, 0.25f, 0.5f); add(b); }
    { B b("Neuro Reese", "Bass", "Serial ladder into formant, 1/8 LFO on the vowel, OTT and fold for neuro grit.");
      b.table(0, BuiltinTable::SyncSweep).set(P_A_POS, 0.35f).unison(0, 3, 0.2f, 0.7f, 0.3f)
       .set(P_A_W1_MODE, (float)Warp::FmOther).set(P_A_W1_AMT, 0.12f)
       .set(P_B_ON, 1).set(P_B_POS, kSaw).set(P_B_OCT, -1).set(P_B_LEVEL, 0.5f).set(P_B_TO_F1, 1).set(P_B_TO_F2, 0)
       .subOsc(0, 0.5f).filter(1, FilterType::Ladder24, 1400.0f, 0.3f, 0.35f).filter(2, FilterType::Formant, 300.0f, 0.5f)
       .set(P_FILTER_BLEND, 0.7f).lfo(1, 0, true, D1_8).mod(L1, P_F2_CUTOFF, 0.4f).mod(M1, P_A_POS, 0.6f)
       .mono(20.0f).env(1, 1.0f, 300.0f, 1.0f, 100.0f).ott(0.7f).dist(2, 0.25f, 0.6f); add(b); }
    { B b("Donk", "Bass", "UK bounce donk: a triangle pluck with a fast pitch drop.");
      b.set(P_A_POS, kTri).set(P_A_LEVEL, 0.9f).filter(1, FilterType::LP12, 1800.0f, 0.5f)
       .env(1, 0.5f, 220.0f, 0.0f, 80.0f).env(2, 0.5f, 60.0f, 0.0f, 60.0f, -0.6f)
       .mod(E2, -DST_PITCH, 0.5f).mod(E2, P_F1_CUTOFF, 0.3f).mod(VEL, P_F1_CUTOFF, 0.2f); add(b); }
    { B b("Growl", "Bass", "Growl table swept by a 1/8 LFO through a formant filter. Macro 1 = growl depth.");
      b.table(0, BuiltinTable::Growl).set(P_A_POS, 0.3f).unison(0, 2, 0.1f, 0.8f, 0.2f).subOsc(0, 0.5f)
       .filter(1, FilterType::Formant, 400.0f, 0.4f).lfo(1, 0, true, D1_8)
       .mod(L1, P_A_POS, 0.5f, M1).mod(L1, P_F1_CUTOFF, 0.35f).mono(20.0f).env(1, 1.0f, 300.0f, 1.0f, 100.0f)
       .dist(0, 0.4f, 0.7f).ott(0.6f).macros({1.0f}); add(b); }
    { B b("Wobble 1/8", "Bass", "Classic wobble: resonant low-pass on a 1/8 sine LFO. Macro 1 = wobble depth.");
      b.set(P_A_POS, kSaw).unison(0, 3, 0.12f, 0.8f, 0.3f).subOsc(0, 0.6f)
       .filter(1, FilterType::LP24, 300.0f, 0.45f, 0.3f).lfo(1, 0, true, D1_8)
       .mod(L1, P_F1_CUTOFF, 0.55f, M1).mono(15.0f).env(1, 1.0f, 300.0f, 1.0f, 100.0f).dist(1, 0.2f, 0.4f)
       .macros({1.0f}); add(b); }
    { B b("Sub Sine", "Bass", "Pure sine sub with a touch of tube warmth. Play it low.");
      b.set(P_A_POS, kSine).set(P_A_LEVEL, 0.9f).set(P_F1_ON, 0).env(1, 2.0f, 200.0f, 1.0f, 80.0f)
       .mono(25.0f).dist(0, 0.1f, 0.3f); add(b); }
    { B b("Dirty 808", "Bass", "Long sine boom with a pitch punch, driven hard.");
      b.set(P_A_POS, kSine).set(P_A_LEVEL, 0.9f).set(P_F1_ON, 0).env(1, 1.0f, 900.0f, 0.3f, 300.0f)
       .env(2, 0.5f, 50.0f, 0.0f, 50.0f, -0.5f).mod(E2, -DST_PITCH, 0.25f).mono(0.0f, false).dist(0, 0.45f, 0.6f, 6000.0f); add(b); }
    { B b = reeseCore("Rolling Reese", "Reese with a 1/16 performer rolling the filter, for 170 BPM rollers.");
      b.perf(1, D1_16, {1.0f, 0.2f, 0.6f, 0.0f, 1.0f, 0.3f, 0.8f, 0.1f}, {5, 5, 5, 5, 5, 5, 5, 5})
       .mod(P1, P_F1_CUTOFF, 0.35f).dist(0, 0.25f, 0.5f); add(b); }
    { B b("Talking Bass", "Bass", "Vowel table and formant filter speak on the beat. Pressure opens the mouth.");
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.0f).unison(0, 2, 0.1f, 0.8f, 0.2f).subOsc(0, 0.5f)
       .filter(1, FilterType::Formant, 100.0f, 0.5f).lfo(1, 1, true, D1_4)
       .mod(L1, P_A_POS, 0.9f).mod(L1, P_F1_CUTOFF, 0.5f).mod(PRS, P_F1_CUTOFF, 0.3f)
       .mono(30.0f).env(1, 2.0f, 300.0f, 1.0f, 120.0f).dist(0, 0.2f, 0.4f); add(b); }

    // ------------------------------------------------------------------ LEAD / HOOVER
    { B b("Hoover 91", "Lead", "The '91 hoover: seven detuned voices, pitch scoop, ensemble.");
      b.table(0, BuiltinTable::Hoover).set(P_A_POS, 0.6f).unison(0, 7, 0.35f, 0.85f, 0.8f)
       .set(P_A_W1_MODE, (float)Warp::Pwm).set(P_A_W1_AMT, 0.2f)
       .env(2, 0.5f, 250.0f, 0.0f, 200.0f).mod(E2, -DST_PITCH, -0.06f).mod(MW, P_A_POS, 0.4f)
       .filter(1, FilterType::LP24, 5000.0f, 0.1f).mono(80.0f).chorus(1, 0.45f).env(1, 5.0f, 400.0f, 0.9f, 250.0f); add(b); }
    { B b("Mentasm", "Lead", "Darker hoover with a slow table drift and long glide.");
      b.table(0, BuiltinTable::Hoover).set(P_A_POS, 1.0f).unison(0, 7, 0.45f, 0.9f, 0.9f)
       .set(P_A_W1_MODE, (float)Warp::Pwm).set(P_A_W1_AMT, 0.3f).lfo(1, 0, false, 0.4f, 1).mod(L1, P_A_POS, -0.3f)
       .filter(1, FilterType::LP24, 3500.0f, 0.2f).mono(120.0f).chorus(1, 0.5f).dist(0, 0.2f, 0.4f)
       .env(1, 10.0f, 400.0f, 0.9f, 300.0f); add(b); }
    { B b("Rave Lead", "Lead", "Square stack an octave apart, filter envelope, ping-pong 1/8.");
      b.set(P_A_POS, 0.9f).unison(0, 3, 0.1f, 0.8f, 0.5f).set(P_B_ON, 1).set(P_B_POS, kSaw).set(P_B_OCT, 1).set(P_B_LEVEL, 0.4f)
       .set(P_B_TO_F1, 1).set(P_B_TO_F2, 0).filter(1, FilterType::LP24, 2500.0f, 0.4f, 0.0f, 0.4f)
       .env(2, 1.0f, 400.0f, 0.2f, 300.0f).mod(E2, P_F1_CUTOFF, 0.3f).mod(VEL, P_F1_CUTOFF, 0.15f)
       .delay(D1_8, 0.35f, 0.25f).reverb(0, 0.15f, 0.4f); add(b); }
    { B b("Screamer", "Lead", "Hard-sync scream with an LFO on the sync and a folding distortion.");
      b.table(0, BuiltinTable::SyncSweep).set(P_A_POS, 0.5f).set(P_A_W1_MODE, (float)Warp::Sync).set(P_A_W1_AMT, 0.35f)
       .lfo(1, 1, true, D1_4).mod(L1, P_A_W1_AMT, 0.25f).mod(MW, P_A_POS, 0.5f)
       .filter(1, FilterType::LP24, 7000.0f, 0.2f).mono(30.0f).dist(2, 0.3f, 0.5f).delay(D1_8D, 0.3f, 0.2f); add(b); }
    { B b("Sync Lead", "Lead", "Classic sync sweep on every note, chorus and plate.");
      b.set(P_A_POS, kSaw).set(P_A_W1_MODE, (float)Warp::Sync).set(P_A_W1_AMT, 0.1f).unison(0, 2, 0.08f, 0.8f, 0.4f)
       .env(2, 1.0f, 400.0f, 0.0f, 200.0f).mod(E2, P_A_W1_AMT, 0.5f).filter(1, FilterType::LP12, 6000.0f, 0.1f)
       .chorus(0, 0.3f).reverb(0, 0.2f, 0.4f); add(b); }

    // ------------------------------------------------------------------ PAD / ATMOS
    { B b("90s Pad", "Pad", "Wide saw stack and a harmonic layer, ensemble and hall: Detroit / Reinforced era.");
      b.set(P_A_POS, kSaw).unison(0, 5, 0.25f, 0.7f, 1.0f).set(P_B_ON, 1).table(1, BuiltinTable::HarmonicSweep)
       .set(P_B_POS, 0.5f).set(P_B_LEVEL, 0.4f).set(P_B_TO_F1, 1).set(P_B_TO_F2, 0)
       .filter(1, FilterType::LP24, 2200.0f, 0.1f).env(1, 600.0f, 1000.0f, 0.85f, 1800.0f)
       .lfo(1, 0, false, 0.2f, 1).mod(L1, P_F1_CUTOFF, 0.1f).chorus(1, 0.5f).reverb(1, 0.35f, 0.6f); add(b); }
    { B b("Dark Atmos", "Atmos", "Slow vowel drift under vinyl dust, long hall and dub delay.");
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.2f).unison(0, 3, 0.15f, 0.8f, 0.8f).lfo(1, 0, false, 0.07f, 1)
       .mod(L1, P_A_POS, 0.6f).set(P_NOISE_ON, 1).set(P_NOISE_TYPE, 3).set(P_NOISE_LEVEL, 0.25f)
       .filter(1, FilterType::LP24, 900.0f, 0.2f).env(1, 1500.0f, 1000.0f, 1.0f, 3000.0f)
       .reverb(1, 0.5f, 0.85f, 0.9f).delay(D1_4, 0.5f, 0.2f, true, 2500.0f); add(b); }
    { B b("Vinyl Dust Pad", "Pad", "SP-1200 style: 12-bit crush at 26 kHz over a soft pad and record crackle.");
      b.table(0, BuiltinTable::HarmonicSweep).set(P_A_POS, 0.3f).unison(0, 3, 0.15f, 0.8f, 0.6f)
       .set(P_NOISE_ON, 1).set(P_NOISE_TYPE, 3).set(P_NOISE_LEVEL, 0.35f).filter(1, FilterType::LP12, 3000.0f, 0.1f)
       .env(1, 300.0f, 800.0f, 0.9f, 1200.0f).dist(3, 0.1f, 0.6f, 9000.0f).set(P_DIST_BITS, 12).set(P_DIST_RATE, 26040)
       .chorus(0, 0.3f); add(b); }
    { B b("Choir Pad", "Pad", "Vowel 'aah' to 'eeh', five voices, hall.");
      b.table(0, BuiltinTable::Vowels).set(P_A_POS, 0.0f).unison(0, 5, 0.2f, 0.8f, 0.9f).lfo(1, 0, false, 0.15f, 1)
       .mod(L1, P_A_POS, 0.2f).mod(MW, P_A_POS, 0.5f).set(P_F1_ON, 0).env(1, 400.0f, 800.0f, 0.9f, 1500.0f)
       .reverb(1, 0.4f, 0.7f); add(b); }
    { B b("Glass Pad", "Pad", "Few harmonics and a sine an octave up, phaser and plate.");
      b.table(0, BuiltinTable::HarmonicSweep).set(P_A_POS, 0.1f).unison(0, 3, 0.1f, 0.8f, 0.8f)
       .set(P_B_ON, 1).set(P_B_POS, kSine).set(P_B_OCT, 1).set(P_B_LEVEL, 0.3f).set(P_B_TO_F1, 1).set(P_B_TO_F2, 0)
       .set(P_F1_ON, 0).env(1, 400.0f, 800.0f, 0.8f, 1600.0f).set(P_PH_ON, 1).set(P_PH_MIX, 0.4f).reverb(0, 0.3f, 0.6f); add(b); }

    // ------------------------------------------------------------------ STAB
    { B b("Rave Stab", "Stab", "Seven-voice saw stab with a snappy filter: play chords.");
      b.set(P_A_POS, kSaw).unison(0, 7, 0.3f, 0.8f, 0.8f).filter(1, FilterType::LP24, 3000.0f, 0.2f)
       .env(1, 0.5f, 350.0f, 0.0f, 200.0f).env(2, 0.5f, 200.0f, 0.0f, 200.0f).mod(E2, P_F1_CUTOFF, 0.35f)
       .reverb(0, 0.25f, 0.4f).dist(0, 0.15f, 0.5f); add(b); }
    { B b("Dub Chord", "Stab", "Short square chord into a dotted-quarter ping-pong and hall.");
      b.set(P_A_POS, 0.8f).unison(0, 2, 0.08f, 0.8f, 0.4f).filter(1, FilterType::LP12, 1500.0f, 0.3f)
       .env(1, 0.5f, 250.0f, 0.0f, 150.0f).delay(D1_4D, 0.55f, 0.35f, true, 2500.0f).reverb(1, 0.3f, 0.6f); add(b); }

    // ------------------------------------------------------------------ FX
    { B b("FX Riser", "FX", "Four-second riser: noise and saws, band-pass and pitch climbing. Hold a note.");
      b.set(P_A_POS, kSaw).unison(0, 7, 0.4f, 0.8f, 1.0f).set(P_NOISE_ON, 1).set(P_NOISE_LEVEL, 0.6f)
       .filter(1, FilterType::BP12, 200.0f, 0.4f).lfo(1, 2, false, 0.25f, 2)
       .mod(L1, P_F1_CUTOFF, 0.5f).mod(L1, -DST_PITCH, 0.25f).env(1, 3000.0f, 1000.0f, 1.0f, 800.0f)
       .reverb(1, 0.4f, 0.7f); add(b); }
    { B b("Laser Zap", "FX", "Two-octave pitch dive with fold and a 1/16 echo.");
      b.set(P_A_POS, kSine).set(P_A_LEVEL, 0.8f).set(P_F1_ON, 0).env(1, 0.5f, 250.0f, 0.0f, 100.0f)
       .env(2, 0.5f, 180.0f, 0.0f, 100.0f, -0.4f).mod(E2, -DST_PITCH, 1.0f).dist(2, 0.3f, 0.5f)
       .delay(D1_16, 0.45f, 0.3f); add(b); }
    buildPack(v);
    // Gain staging: master level per preset so the golden-test performance peaks near -3 dBFS and helix-render's
    // test riff (which ends on a four-note chord) stays below 0 dBFS.
    static const float master[] = {-6.0f, -6.0f, -3.0f, -9.5f, -5.0f, -6.0f, -2.5f, -4.5f, -6.5f, -12.5f, -1.0f, -1.0f,
                                   -8.0f, 1.5f, -4.5f, -5.5f, -1.5f, -4.0f, -1.0f, -8.0f, -5.5f, 5.5f, -0.5f, -5.0f};
    for (size_t i = 0; i < v.size() && i < sizeof master / sizeof master[0]; ++i) v[i].params[P_MASTER] = master[i];
    buildGenetic(v);
    buildSplice(v);
    buildMitosis(v);
    buildVirus(v);
    buildSpores(v);
    buildSwarm(v);
    return v;
}

} // namespace

const std::vector<Preset>& factoryPresets()
{
    static const std::vector<Preset> presets = [] {
        auto v = build();
        for (auto& p : v) fxlib::foldRack(p.params);   // (written with the old rack; shown in the effect slots)
        return v;
    }();
    return presets;
}

} // namespace helix
