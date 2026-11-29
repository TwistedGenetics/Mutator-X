# MUTATOR X: specification status

*Version 0.1.0, 28 Nov 2026. This file tracks the "TWISTED GENETICS - MUTATOR X: Advanced Adaptive Genetic
Wavetable Synthesis Engine" specification against the code. Status words: **Implemented** (in the engine, exposed,
tested), **Experimental** (works, needs listening / tuning), **Planned** (designed, not built), **Unsupported** (not
possible on a target, with the reason).*

## Summary

| # | Engine (spec section) | Status | Where |
|---|---|---|---|
| 1 | Genetic Waveform DNA (4) | **Implemented**: 512 harmonics (amplitude + phase) by FFT from any table position, conjugate-symmetric rebuild, DC removed, bounded | `Genetics.h/.cpp` `analyse`, `reconstruct` |
| - | Genetic Crossover (5) | **Implemented**: 8 modes (Blend, Bands, Odd/Even, Alternate, Random, Envelope, Phase, Dominant), seeded, split harmonic | `crossover` |
| 2 | Hereditary Mutation (6) | **Implemented**: 10 types + Mixed, depth, Stability (ancestral attraction), Bass Lock, energy keeping, seeds, history (Back / replay), Reset, Freeze, Max Gens; clocks Free / Tempo / Note On / Manual | `mutate`, `Organism`, `GeneticService.cpp` |
| 28 | Bass protection (28) | **Implemented** (oscillator side): Bass Lock keeps harmonics 1..n exactly; plus HELIX's Sub Guardian (mono, clean low band) and Sub Direct | `mutate`, `sanitise`; HELIX Sub Guardian |
| 23 | Wavetable evolution recorder (23) | **Implemented** (core): manual / per-generation capture, 256 frames, DC removal, normalisation, standard 2048-sample WAV export. Planned: timed / tempo capture, de-duplication, reordering | `Engine::exportGeneticCapture` |
| 3 | Spectral Ecosystem (7) | Planned (Phase 4) | |
| 4 | Fractal Synthesis (13) | Planned (Phase 5) | |
| 5 | Dynamic Wavetable Terrain (14) | Planned (Phase 6) | |
| 6 | Wave Infection (9) | Planned (Phase 4) | |
| 7 | Spectral Predator (8) | Planned (Phase 4) | |
| 8 | Temporal Memory (20) | Planned (Phase 7) | |
| 9 | Formant Mutation (19) | Partly: Envelope crossover + Cluster mutation + vowel parents breed formant structure. Full engine Planned (Phase 7) | |
| 10 | Spectral Gravity (15) | Planned (Phase 5) | |
| 11 | Cellular Automata (16) | Planned (Phase 5) | |
| 12 | Wave Collision (17) | Planned (Phase 5) | |
| 13 | Erosion / Regeneration (11) | Partly: Thin, Corrupt + Stability recovery. Full engine Planned (Phase 4) | |
| 14 | Wave Immune System (10) | Planned (Phase 4) | |
| 15 | Spectral Fossil (12) | Partly: the 64-generation history exists; ghosts feeding later generations Planned (Phase 7) | |
| 16 | Audio Parasite (21) | Planned (Phase 7); external audio needs a sidechain bus (desktop yes, MPC: instrument plugins get no input) | |
| 17 | Probabilistic Harmonics (18) | Planned (Phase 5) | |
| 18 | Genetic Breeding Laboratory (22) | Planned (Phase 8). The recorder and Frozen recall are its first pieces | |
| - | Genetic modulation sources (27) | **Implemented**: Mutation A / B (activity), Drift A / B; Cross Amt, Evolve, Stability are matrix destinations | `ModSystem.h`, `Voice.cpp` |
| - | Genetic preset format (33) | **Implemented**: version 3, Original / Frozen recall, validated, HELIX presets still load | `Preset.cpp` |
| - | UI (24-26) | **Implemented** for the core: MUTATOR page (desktop) with DNA view, generation, mutation, drift / activity meters, commands, recorder; GENE A / B pages (MPC). Family tree, 3D terrain: Planned | `MutatorPage.h`, `make_skin.py` |
| - | Performance modes (31) | Partly: HELIX's Quality (Eco / Normal / High) and CPU guard apply to the oscillators; the genetic service is off the audio thread (cost below) | |
| - | Processing scope (32) | Per oscillator, shared by all voices (global DNA). Per-voice / per-note DNA: Planned | |

## 1. The existing architecture (HELIX), and where the genetics plug in

- **Oscillators** (`Oscillator.h/.cpp`): per voice, two `WtOscillator`s read immutable `Wavetable`s: up to 256
  frames of 2048 samples, each stored as 11 mip levels (level L keeps harmonics 1 .. 1024 >> L), read with frame
  morph x linear interpolation x a mip-level crossfade chosen per block from the lane's frequency times the warps'
  speed-up. Warps bend the phase (and some the output) before / after the read.
- **Tables** (`Wavetable.h`, `TableLibrary.h`): built off the audio thread (`Wavetable::fromFrames` runs FFTs and
  allocates), handed to the engine through a lock-free queue (`Engine::setTable`), swapped at the next block, the old
  table returned for release by `Engine::collectGarbage()` (non-audio).
- **Parameters**: one append-only list (`ParamList.inc`, the MPC stores them by index), modulatable ones become
  matrix destinations automatically. **Presets**: versioned JSON by parameter id.
- **Hosts**: the desktop processor (JUCE) calls `collectGarbage()` from a 30 Hz timer, the MPC app from its worker
  (~30 Hz), the render CLI and the tests after every block.

**Integration point.** The genetic engine needs exactly that table path, so it is a *table producer*:
`collectGarbage()` also runs the genetic service, which breeds and evolves each organism and hands the audio thread
an ordinary two-frame `Wavetable` [previous generation, current generation]. The voices play it with their frame
morph driven by the engine's generation crossfade instead of the WT Pos knob. Nothing in the oscillator's inner loop
changed, every warp, unison lane, oversampling and mip level works on genetic tables, and the audio thread never
allocates, locks or runs an FFT for genetics. The loaded table becomes the organism's source (Parent A).

### Feasibility per target

| Target | Genetic core | Notes |
|---|---|---|
| VST3 / AU / Standalone (desktop) | yes | service at 30 Hz on the message thread, every block in offline bounces (deterministic) |
| MPC (Gen1 32-bit, Gen2 64-bit) | yes | service on the app's worker (~30 Hz). Budget: one generation ~0.5 ms on a desktop core, expect roughly 5-10 ms on a Gen1 core, on the worker, not the audio thread. Untested on hardware |
| Embedded ARM / Daisy / Eurorack | portable | `Genetics.cpp` is self-contained C++17 (needs an FFT; `std::vector` scratch can become static buffers). The module itself is the original MUTATOR |

## 2. Signal flow

```mermaid
flowchart LR
  subgraph NRT["non-real-time: Engine::collectGarbage() = genetic service"]
    T[loaded table at WT Pos] --> A[analyse: FFT -> DNA A]
    P[Parent B: other osc / table end / built-in] --> B[analyse -> DNA B]
    A --> X[crossover: mode, amount, split, seed]
    B --> X
    X --> ANC[ancestor]
    ANC --> ORG[organism: current generation]
    CLK[clock ticks] --> MUT
    ORG --> MUT[mutate: type, depth, stability, bass lock, sanitise]
    MUT --> ORG
    ORG --> R[reconstruct: inverse FFT, fixed gain]
    R --> WT["Wavetable [prev gen, current gen] + mip levels"]
  end
  WT -- lock-free queue --> SW[swap at block start]
  subgraph RT["audio thread"]
    SW --> V[voices: frame morph = Gen Morph ramp 0 -> 1]
    V --> F[filters, FX, ...]
    C[clock: Free rate / Tempo division / Note On] --> CLK
  end
```

## 3. The maths (implemented engines)

**DNA.** A cycle x[n], n = 0 .. N-1 (N = 2048), minus its mean. Forward FFT X[h]. For x = a sin(2 pi h n / N + phi),
X[h] = -i (N/2) a e^{i phi}, so a_h = 2|X[h]| / N and phi_h = arg(i X[h]), h = 1 .. 512.

**Rebuild.** X[h] = -i (a_h / 2) e^{i phi_h}, X[N-h] = conj X[h], X[0] = 0; the unscaled inverse FFT gives the real,
DC-free cycle. Round trip error < 1e-5 in amplitude, < 1e-3 rad in phase (`test_genetics`).

**Crossover** (child gene from parents A, B; amount m; split s): Blend: take B with weight m. Bands: B above harmonic
s. Odd/Even: B's even harmonics. Alternate: B in every other group of s/4 harmonics. Random: each gene from B with
probability m (seeded). Envelope: a_h x (1 - m + m min(8, E_B(h) / E_A(h))) where E is a sliding mean over +-25% of h
(A's fine structure, B's spectral envelope). Phase: A's levels, phases moved towards B's by m. Dominant: B's gene
where B is louder, by m. Phases always move along the shortest arc (wrap to +-pi).

**Mutation** (depth d; peak p): Drift: a_h <- max(0, a_h (1 + d U(-0.6, 0.6)) + 0.02 d p U(0,1) / h). Shift: a
random band (start 1..24, width 4 .. 12 + 60 d) moves one harmonic up or down, mix 0.3 + 0.7 d. Thin: each harmonic
dies (x U(0, 0.3)) with probability 0.35 d. Clone: a strong harmonic copies itself to x2, x3, +-1. Odd/Even: odd vs
even tilted by +-d/2. Stretch: the spectrum re-mapped by 1 + (h-1) s, s = 1 + d U(-0.25, 0.25), redistributed
linearly onto harmonic bins (pitch stays). Phase: phases scatter by d U(-1.6, 1.6). Corrupt: spikes with
probability 0.12 d, then levels quantised to 10 - 8d steps of the peak. Invert: a band's levels mirrored end to end.
Cluster: levels weighted by (1 - d) + d (0.15 + 1.6 exp(-((h - c)/w)^2)), c in 2..48, w = 2 + 24 (1 - d). Mixed picks
a type each generation (seeded).

**Stability** pulls each gene back: g <- g + (ancestor - g) x Stability/2 (amplitudes and phases). **Bass Lock**
then copies harmonics 1..n from the ancestor exactly. **Sanitise**: non-finite or negative genes become 0, phases
wrap, and the unlocked harmonics are scaled so the total energy equals the ancestor's (gain <= x4).

**Level.** Each organism has a fixed gain = 1 / peak(ancestor cycle) (a loaded table peaks at 1, so does its
organism); a generation whose phases pile up above 1.5 is limited deterministically, so the same generation has the
same level in both of the tables it appears in. **Transition**: the voices crossfade frame 0 -> 1 linearly over Gen
Morph (5 ms .. 4 s), phase-continuously; a new generation is only made once the previous crossfade has finished
(clock ticks that arrive during it merge into one generation).

**Clock**: Free: ticks at Evo Rate (0.05 .. 20 Hz) counted in samples; Tempo: a tick each time the song position
crosses a multiple of Evo Div; Note On: a tick per note-on; Manual: STEP only. Everything is counted on the audio
thread, so offline renders are deterministic: same seed, same notes, same sound.

## 4. Parameters (per organism; A shown, B identical with `gb_`)

| Id | Name | Range | Default | Matrix |
|---|---|---|---|---|
| `ga_on` | A Genetic | Off / On | Off | |
| `ga_parent` | A Parent B | None, Other Osc, Table End, Saw, Square, Triangle, Vowel A, Vowel O, Metal | Other Osc | |
| `ga_xmode` | A Crossover | Blend, Bands, Odd/Even, Alternate, Random, Envelope, Phase, Dominant | Blend | |
| `ga_xamt` | A Cross Amt | 0 .. 1 | 0.5 | yes |
| `ga_split` | A Split | harmonic 2 .. 64 | 8 | |
| `ga_seed` | A Seed | 1 .. 999 | 1 | |
| `ga_evolve` | A Evolve (mutation depth) | 0 .. 1 | 0.4 | yes |
| `ga_type` | A Mutation | Mixed, Drift, Shift, Thin, Clone, Odd/Even, Stretch, Phase, Corrupt, Invert, Cluster | Mixed | |
| `ga_clock` | A Evo Clock | Free, Tempo, Note On, Manual | Note On | |
| `ga_rate` | A Evo Rate | 0.05 .. 20 Hz (log) | 0.5 Hz | |
| `ga_div` | A Evo Div | 8 Bar .. 1/64 | 1/4 | |
| `ga_stab` | A Stability | 0 .. 1 | 0.35 | yes |
| `ga_lock` | A Bass Lock | Off, Fund, 1-2, 1-3, 1-5, 1-8 | Fund | |
| `ga_freeze` | A Freeze | Off / On | Off | |
| `ga_morph` | A Gen Morph | 5 .. 4000 ms (log) | 60 ms | |
| `ga_maxgen` | A Max Gens | 0 (no limit) .. 9999 | 0 | |
| `ga_recall` | A Recall | Original / Frozen | Original | |
| `ga_autocap` | A Auto Capture | Off / On | Off | |

Modulatable settings are read by the service as the newest voice hears them (`Engine::liveNormalised`), so a macro,
LFO or envelope on Evolve / Cross Amt / Stability changes the next generation. Mod sources: **Mutation A / B** (a
spike of up to 4 x the last step's spectral distance on each new generation, decaying over ~0.5 s) and **Drift A / B**
(distance from the ancestor, 0..1). Other additions in 0.1.0: warps Scrunch, Fold, Mutate; effects Reverse Echo, Pitch
Spiral, Tape Stop, Grain Cloud (see [MERGE.md](MERGE.md)). The MPC adds per organism: Step, Back, Reset, Capture,
Save Table (triggers) and an Organism readout ("Gen 42 Shift 3 fr").

Feedback safety: the genetic sources only feed per-voice destinations and the genetic settings; a generation cannot
change faster than its crossfade, so there is no audio-rate loop.

## 5. Preset schema (version 3)

`"format": "mutatorx-preset"` (HELIX's `"helix-preset"` files load unchanged; their genetic parameters take their
defaults). Recall Original stores only the parameters: the organism is bred again from its parents and evolves again
from generation 0 (same seed, same evolution). Recall Frozen also stores the exact state:

```json
"genetic": { "A": { "generation": 37, "rng": 2412337795,
                    "anc": { "amp": [0.6, 0.3, ...], "ph": [0.0, 3.1416, ...] },
                    "cur": { "amp": [...], "ph": [...] } } }
```

Arrays stop after the last audible harmonic; values are range-checked when read (amplitude 0..16, phase +-4).
The desktop plugin's state and the MPC's project state are this JSON, so a DAW / MPC project keeps a frozen sound.

## 6. Tests and measurements

`ctest` runs 22 suites (HELIX's 20 plus `test_genetics`, `test_mutator_fx`); all pass, also under AddressSanitizer /
UBSan (`test_genetics`, oscillators, aliasing) and ThreadSanitizer (`test_genetics`, including an audio thread
racing the service, a loader, parameter changes and commands). `test_genetics` covers: FFT analysis / rebuild accuracy
(amplitude, phase, DC, sine convention); crossover modes (Blend ends, Bands split, Odd/Even, seeded Random, finite for
all); mutation determinism by seed; every mutation type for 2000 generations at full depth and no stability: finite,
bounded peak, energy kept, Bass Lock exact; Stability pulling back; history Back / replay / Reset; engine
integration (two-frame table, Free / Tempo / Note On clocks, Freeze, Max Gens, Step / Back / Reset, level continuity
<6 dB between 50 ms windows, no clicks, Bass Lock in the playing table, drift reported); Frozen recall in another
engine; HELIX preset compatibility; turning the organism off restores the table; the recorder's WAV; 44.1 / 48 /
88.2 / 96 kHz with both organisms at 20 and 13 generations per second. `test_presets`' golden renders: the 54
HELIX presets render exactly as in HELIX 0.5.5; the 9 Genetic presets are in the golden file. The MPC plugin passes
the SDK host simulator (19 checks incl. random-parameter fuzzing) and the skin audit / SDK validator.

**CPU** (this build machine, x86 SSE2, 44.1 kHz, block 128): the HELIX full-spec benchmark patch: mean 3.45 % of one
core (unchanged: genetics adds nothing to the audio thread). Genetic service: one generation (mutate, rebuild, mip
table) 0.52 ms mean, 2.97 ms worst; new parents (two analyses, crossover, rebuild) 0.76 ms.

### Demonstration

Conventional wavetable morph vs genetic evolution: `docs/demo/lab_conventional.json` and `lab_genetic.json`, the same
single saw (osc A, no unison, no filter, no FX), one A1 held for 12.5 s at 170 BPM (`held.mid`). Conventional: a 1-bar
triangle LFO on WT Pos. Genetic: Parent B Vowel O, Envelope crossover 0.7, Tempo clock 1/4, Evolve 0.5, Mixed,
Stability 0.3, Bass Lock 1-2. Measured on the first 40 harmonics, one spectrum per beat
(`tools/genetic_demo_analyse.py`):

| | change beat to beat | change 1 bar apart | change 2 bars apart | fundamental s.d. | 2nd harmonic s.d. | harmonics 3-40 s.d. |
|---|---|---|---|---|---|---|
| Conventional morph | 4.65 dB | **0.00 dB** (repeats) | **0.00 dB** | 3.77 dB | 2.44 dB | 2.96 dB |
| Genetic evolution | 1.86 dB | 4.48 dB | **6.21 dB** (keeps diverging) | **0.000 dB** | **0.001 dB** | 4.89 dB |

The morph cycles through the same timbres every bar and drags the bass with it; the organism never repeats, moves
the upper spectrum further than the morph, and leaves the low end untouched. Picture: `docs/demo/morph_vs_genetic.png`.

## 7. Known limitations (0.4.0)

- Untested on MPC hardware and in macOS hosts (built and tested on Linux: core, tests, VST3, the MPC native plugin
  and host simulator). The ARM MPC binaries are built by CI (needs zig).
- One organism per oscillator, shared by all voices (no per-voice / per-note DNA yet).
- Generations arrive at the service rate: at most ~30 per second on the desktop and MPC, every block offline.
- Parent changes (moving WT Pos, Cross Amt) re-breed the ancestor at the service rate; past generation 0 the organism
  keeps its evolution and is drawn towards the new ancestor by Stability rather than jumping.
- A Print to Wavetable of a genetic patch restarts the organism at generation 0 in the print engine.
- Genetic presets and Parent B "Other Osc" depend on the other oscillator's table: load order is asynchronous, so a
  Frozen recall is exact, an Original recall re-breeds once both tables have loaded.
- The MPC shows the most-used genetic controls (Freeze, Seed, Split, Max Gens, Recall, Back, Auto Capture, Chance and
  some Splice / Replay settings are reachable as plugin parameters but not on a page) because the MPC allows 32 pages.
- Mitosis cells glide once per control block (MUTATOR glides per sample); a colony of 8 costs 8 oscillator lanes
  per voice. The MPC shows Mitosis in place of the matrix curve page (curves are in the parameter list).
- Replay keeps the mutators' states, not the modulation (MUTATOR's mod frames), and the recording is not saved with
  the preset (a genetic state is 4 KB per change, up to 256 changes). Replay timing follows the service rate (~30 Hz
  live, every block offline).
- Virus updates the slot's table at most every 20 ms (each update crossfaded); like Genetic it is one infection per
  oscillator, shared by all voices. The Classic (v1) diseases and Virus Space are not ported yet.
- Spores is one grain cloud for the whole synth; with Source Osc A / B it is added after the voices (it does not go
  through each voice's filter). Whole Voice listens to the voices' output.
- Swarm runs per voice (up to 8 extra phases per voice); its voices glide once per control block.
- The MPC shows the most-used Virus / Spores / Swarm controls; the rest (fine shaping, clock settings, seeds) are
  plugin parameters. The envelope curves, matrix slots 13-16 and OTT's finer settings left the skin for them.
- Splice reads the table through a moving phase, so hard slice edges (Smooth 0) and x2 slices add some aliasing by
  design (x2 reads one mip level duller).

## 8. Roadmap (the specification's phases)

| Phase | Content | Status |
|---|---|---|
| 1 | Repository inspection, integration points, baseline | Done (this file, MERGE.md, benchmark above) |
| 2 | DNA, structures, reconstruction, crossover, basic mutation, fundamental protection, seeds | Done |
| 3 | Generational mutation, stability, smooth transitions, ancestral attraction, clocks, DNA save / recall | Done (0.2.0: 10 clocks, Every, Chance, Mutations intensity, wild moves) |
| 4 | Ecosystem, energy transfer, predator, infection, regeneration, immune | Next |
| 5 | Fractal, cellular automata, gravity, collision, probabilistic | Planned |
| 6 | Multidimensional terrain | Planned |
| 7 | Temporal memory, formant mutation, audio parasite, fossils | Formant mutation done (0.2.0); Replay is a first temporal memory; rest planned |
| 8 | Breeding laboratory, evolution recorder (full), export | Recorder core done |
| 9 | UI: engine pages, family tree, 3D views | Core page done |
| 10 | Optimisation, 150 presets, documentation, releases | 9 Genetic presets |

Proposed structure for Phases 4-7: each engine is a stage `void apply(Genome& g, const Genome& anc, StageParams, Rng&)`
in an ordered chain run by the service after `mutate` and before `sanitise` (so every engine inherits the same bounds,
energy rule and Bass Lock), with its state (ecosystem energies, infection front, immune memory, fossils) in the
organism, serialised in the Frozen state.
