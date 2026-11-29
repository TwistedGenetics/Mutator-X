# How HELIX and MUTATOR became MUTATOR X

*MUTATOR X 0.1.0, 28 Nov 2026. Sources: HELIX 0.5.5 (`TwistedGenetics/Twisted-Helix`, commit 00fa808) and MUTATOR
v0.9 (the "MUTATOR proof of concept" browser simulation: `engine.js` v0.4, `genetics.js` v0.1, `fx.js` v0.7,
`modsys.js` v0.2, `index.html`).*

## The rule used

HELIX is the base: it is the shipping engine, it already runs as AU / VST3 / Standalone and natively on the MPC,
and its parameter list, presets and MPC projects must keep working. MUTATOR is a module design (a Daisy-based
Eurorack synth) whose engine was written in plain JavaScript "to port line for line". So:

1. Where both have a feature, HELIX's version stays (it is usually the superset, and it is already band-limited,
   real-time safe and tested). MUTATOR's own variants of it are added only where they sound different.
2. What only MUTATOR has is ported into `helix-core`, with the same algorithm and seeded randomness.
3. What only makes sense on a modular panel (jacks, CV, hardware lights and encoders) is left out.
4. MUTATOR's look replaces HELIX's on both the desktop plugin and the MPC.

Equilibrium point: every MUTATOR v0.9 sound-making feature is either in MUTATOR X, covered by an equivalent HELIX
feature, or on the backlog below with a reason.

## Feature by feature

| Area | MUTATOR v0.9 | HELIX 0.5.5 | MUTATOR X 0.1.0 |
|---|---|---|---|
| **Genetic oscillator** | Osc 1 only: 128-harmonic DNA, 7 crossovers, 8 mutation types + Mixed, Stability, Bass lock (Off/Fund/1-2/1-3/1-5), clocks Free / Gate / Clock / Perf step / Manual, Freeze, Back, Reset, history of 64, capture + WAV | none | **Ported and extended** on both wavetable oscillators: 512 harmonics (FFT), 8 crossovers (+ Dominant), 10 mutation types + Mixed (+ Invert, Cluster), Bass lock up to 1-8, built-in parents, Gen Morph crossfade, Max Gens, Original / Frozen recall in presets, mod sources. Clocks: Free, Tempo (was the CLOCK jack), Note On (was the gate), Manual. Perf step clock: backlog |
| Oscillator core | 6-shape bank morphed by Wave; 3 voices (detune, or chord shapes past half Spread) | 2 wavetable oscillators, 256 x 2048 tables, mip-mapped, unison 7 | HELIX's. MUTATOR's bank = HELIX's Basic Shapes / built-in tables; its 3-voice spread = unison + Chord Memory |
| Warps | Bend, PD, Mirror, Sync, Formant, De-rez, Scrunch; Mutate (harmonics 3/7/11); Fold | 14 warps: Bend +/-, Asym, PWM, Mirror, Sync, Formant, FM Other / Sub / Noise, AM, RM, Quantize, Bit Red | HELIX's 14 **+ Scrunch, Fold, Mutate** (ported; Mutate's harmonics fade out before Nyquist). Bend = Bend +/-, PD = PWM, De-rez = Quantize |
| FM | sine FM at a ratio (x0.5 ... x7) | FM from the other osc / sub / noise warps; the Mod Osc (phase mod) | HELIX's (Mod Osc at a pitch covers the ratio FM) |
| Osc 2 cross-mod | FM 1->2, FM 2->1, FM both, Ring, Sync 2->1, AM | warps FM Other, RM, AM, Sync per oscillator | HELIX's |
| Osc 3 "Craft" | dual-wave osc (after CRAFTsynth): Phase / Ring / Hard sync / Window sync / Min / Tri fold / Phaseshaper / Vocal sync | Character oscillator (Hoover, Mentasm, Dread, Donk, Growl, Rollers ...) | HELIX's Character osc. **Backlog**: the Craft modifiers as a Character-osc engine |
| Sub | Sine -1/-2, Square -1, Tri -1; route Pre-filter / Post-filter / Direct | Sine / Tri / Square / Saw, -1/-2, Direct, sends to F1 / F2, Sub Guardian | HELIX's (pre/post = the sends, Direct = Direct) |
| Noise | none | 6 textures | HELIX's |
| Filters | 15 types (LP12/24, BP, HP, Notch, Ladder, MS-20, TB-303, Polivoks, SEM, Steiner, Comb +/-, Vowel, Phaser); 2 filters serial / parallel, morph F1 -> F2 | 13 types + 18 Mega Synth models (MS-20, TB-303, Polivoks, SEM, Steiner ...) x 6 kinds; Ser/Par blend | HELIX's (MUTATOR's filters were HELIX + Mega models rewritten in JS; Vowel = Formant; morph = Ser/Par) |
| Drive | pre-filter 7 types; insert drive (Tube / Clip / Fold / Asym) + Crush | filter Drive + Fat, Dist (5 types), EraCrush (SP-1200, MPC60, S950, S1000, Amiga), effect library Drive | HELIX's |
| Envelope / VCA | 1 ADSR + VCA, Drone | 4 curved ADSRs | HELIX's. Drone left out (a modular VCA mode: Sustain 100% does it) |
| Performer | 16 steps, 11 shapes, loop modes, swing, gate / clock / free | 2 performers, 28 curves, loops (start / end), swing, feel, fills | HELIX's |
| Motion FX | Tape Echo, Reverse Echo, Pitch Spiral, Stutter, Ensemble, Jet Flanger, Barberpole, Grain Cloud | effect library of 45 (Tape Echo, Ensemble, Flanger, Barber-pole, Beat Repeat ...) | HELIX's library **+ Reverse Echo, Pitch Spiral, Tape Stop (MUTATOR's Stutter), Grain Cloud** (ported, group "Motion"). **Backlog**: Jet Flanger (through-zero) |
| Space FX | Horizon (= Super-Massive) Room ... Dub + Shimmer Up / Down + Black Hole, Freeze | Super-Massive (same DREADNOUGHT code), Dattorro halls, plate ... | HELIX's. **Backlog**: the three extra Horizon modes |
| Mod matrix | 12 sources (CV1-3, M1-4, LFO, ENV, PERF, MUT, GEN) x 21 destinations | 16 slots, 26 sources, 88 destinations, aux + curve | HELIX's **+ sources Mutation A/B, Drift A/B** (MUTATOR's MUT / GEN) and destinations Cross Amt, Evolve, Stability per organism (94 destinations) |
| Chords | Fixed (17 shapes) or Diatonic (key, scale, 7 types), inversion, voice leading, strum, bass note | Chord Memory (14 shapes) | HELIX's. **Backlog**: Diatonic, strum, bass note |
| Motion lanes | record an encoder move, it loops (M1-M4) | host / MPC automation | left out (a hardware-encoder feature; automation does it in a DAW and on the MPC) |
| Mutate 10% | yes | yes | yes |
| Wavetables | SD card: Serum WAVs, single cycles, any WAV | table library: same formats, folders, Sample -> Table, Print | HELIX's |
| Presets | 132 in 10 banks (MUTATOR engine) | 54 | HELIX's 54 **+ 9 Genetic**. MUTATOR's 132 use the module's engine and do not map 1:1: **backlog** (re-voice the best on MUTATOR X) |
| Look | black 28 HP panel, navy screen, Montserrat, theme pairs (Green>Blue, Orange>Gold, Purple>Pink, Cyan>Magenta, White>Blue), stacked waves | Copper / Paper / Massive themes, Concrete Rack MPC skin | **MUTATOR's** on desktop and MPC (see below) |

## MUTATOR v0.9b update (MUTATOR X 0.2.0)

| MUTATOR v0.9b | MUTATOR X 0.2.0 |
|---|---|
| genetics.js v0.2 (Drift, Thin, Odd/even, Formant, Corrupt, wild moves, Stability x0.3, "Louder") | ported line for line into `Genetics.cpp` (Formant takes Phase's slot; MUTATOR X's own Invert / Cluster stay) |
| Settings > Mutations (Normal / Mid / Crazy, `MI()`) | global parameter **Mutations**, same table (`gen::intensity`) |
| Mutator clocks: Free, Gate, Clock, Perf step, Manual, CV 1-3, LFO, Gate off, New note, Perf loop, M1-M4 loop, Random; Every; Chance | Free, **Tempo** (host / own clock = MUTATOR's Clock jack), **Note On** (= Gate), Manual, **Note Off** (= Gate off), New Note, LFO (LFO 1), Perf Step, Perf Loop, Random; Every; Chance. CV 1-3 and M1-M4 loop left out (jacks, motion lanes) |
| SPLICE mutator (splice.js, engine `spliceFn`) | ported: `Splice.h/.cpp` (Splicer, pattern) + the oscillator's table read; target Osc A / B; Glide = MUTATOR's Smooth (gxt) |
| Mutator Target (Osc 1 / 2 / 3) | Genetic is already per oscillator; Splice has Target Osc A / B (Osc 3 is the Character osc here, not sliceable) |
| REPLAY (record a note's mutations, Lock the last note, Timing, Play, Sync, Rec until) | ported for the mutators' states (`MutatorService.cpp`) |
| REPLAY's modulation frames (CV, M1-M4, LFO ... at 100 Hz) and 8 save slots | **backlog** (in a DAW the host's automation already replays modulation; slots need a file format) |
| Genetic "Shape genes" (nudging Morph / Mutate / Fold / FM) and Warp jumps | **backlog** |
| Backlit MUTATOR word: 6 LEDs, sources, styles, themes, Disco | **simulated** on the desktop header (`MutatorLight.h`, ported from `drawHelixLight` / `discoFeed`); sources mapped: CV 1-3 -> gone, Motion M1 / M2 -> Mutation (genetic activity + splice moves), Clock -> host tempo |
| Lit RGB encoders / jog | the desktop's clear knobs already glow colour A (0.1.0) |
| Settings > Home knobs, Preview | left out (module navigation; the desktop browser previews by loading) |
| massive.json / massive.wav wavetable bank | **not imported**: a bank named after a commercial synth's library; MUTATOR X ships no third-party waveform libraries |

## MUTATOR v0.9c update (MUTATOR X 0.3.0)

| MUTATOR v0.9c | MUTATOR X 0.3.0 |
|---|---|
| MITOSIS mutator (mitosis.js `Cells`, engine `mcGlide` / `mcSum`) | ported: `Mitosis.h/.cpp`; the cells are the target oscillator's lanes (`WtOscillator`, 8 lanes), glided once per control block with MUTATOR's time constant (Glide x 0.33) |
| Mitosis on Osc 1 / 2 / 3 | Osc A / B (Osc 3 is the Character osc here) |
| Replay for every mutator (8 slots of state) | Replay covers Genetic A / B, Splice and Mitosis |
| Disco Mode (Settings > Lights > Disco: 24 styles, Cycle, Random, after, speed) | ported to the desktop: Osc A's screen when idle (`DiscoMode.h`); settings in the lit MUTATOR's menu |
| The lit word's outline as a layer behind the letters | ported (`MutatorLight.h`) |
| The silent "scope engine" for the Home screen | not needed (the desktop's wave views draw the tables) |
| Settings pages regrouped (Lights / Colours / Disco on one page) | the desktop keeps them in the MUTATOR word's menu |

## MUTATOR v0.9d update (MUTATOR X 0.4.0)

| MUTATOR v0.9d | MUTATOR X 0.4.0 |
|---|---|
| Code clean-up (one mutator table, shared clocks) | done the same way: `MutatorKit.h` (ids, `mutClockParams`, `Handover`), one clock loop, `MutatorUtil.h`; Replay covers all seven mutators |
| VIRUS v2 spectral infection (virus.js, engine `vsUpdate`) | ported: `Virus.h/.cpp`, `VirusService.cpp`. Applied non-real-time to the target slot's table (after Genetic), at most every 20 ms, each update crossfaded |
| VIRUS v1 Classic (13 diseases) and the Virus Space | backlog |
| SPORES (spores.js, engine `spProc`) | ported: `Spores.h/.cpp`; one cloud for the synth, fed by Osc A / B or the whole voice (MUTATOR's "in the osc" / "as FX" placements) |
| SWARM (swarm.js, engine `swProc`) | ported: `Swarm.h/.cpp`, rendered per voice in the oscillator |
| Mutate All | ported |
| Ecosystem (mutators feed each other, chain reactions, whole-collection snapshots) | backlog |
| Capture snapshots for every mutator, Replay save slots | backlog |
| fx.js v0.7: Horizon space, new Motion FX, FX MOD colour, Insert MOD | backlog (HELIX's effect library and matrix cover much of it) |
| 15 filter and 13 drive types | HELIX already has more filter models and drive types; MUTATOR's new ones are on the backlog where HELIX lacks them |
| Organic Wave DNA, analogue drift | backlog |
| New presets (Virus, Spores, Swarm) | 35 re-voiced; the Virus Classic presets wait for the Classic diseases |
| abtest.html (A/B listening page) | not needed (a browser test page) |

## Left out: modular-only

Not part of a plugin or an MPC instrument, so not ported: CV inputs 1-3 and their CV / Gate / Clock / Chord modes,
V/OCT and GATE, the CLOCK jack (the host tempo replaces it), CV outputs, the VCA Drone mode, the microSD slot and its
screens, the lit RGB encoders, jog wheel (0.2.0: the backlit MUTATOR word is simulated on the desktop, see above),
soft knobs A-D and panel buttons (HOME / MENU / SAVE / MUTATOR), Motion-lane encoder recording, the 28 HP panel,
Daisy firmware notes (SDRAM, magic-circle oscillators, int16 buffers).

## The look

- **Desktop** (`helix-desktop/src/Theme.*`, `Displays.*`, `MutatorPage.h`): five themes, the module's colour pairs
  (Green > Blue is the default); matte black panels, navy screens in a black bezel, no grid; knobs drawn as MUTATOR's
  clear knobs over lit encoders (the centre glows colour A, brighter as the value rises); MUTATOR's dark buttons with a
  colour-A rim when on; the wavetable as MUTATOR's stacked line view (colour A at the front fading to B at the back,
  the current frame white with an A glow); the MUTATOR X word lit with the A -> B fade; Montserrat Medium / Bold
  embedded. A new MUTATOR tab holds both organisms.
- **MPC** (`helix-mpc/tools/make_skin.py`): the same palette (black ground, navy screen strips framed in mint, mint
  tags with navy type, cyan LEDs, white values), MUTATOR knobs and stacked waves, Roboto as before (the MPC's font).
  Pages: GENE A (OSC key) and GENE B (MOD key). The MPC allows 32 pages and HELIX used all 32, so two were folded:
  the matrix Aux controls moved into each slot's strip (old M AUX page), and the REESE page moved into CHAR OSC
  (its duplicate Chord Memory strip) and VOICE (Growl Moves; Chord Memory joined Quality / CPU Guard). The skin audit
  confirms every old control is still reachable.

## Backlog (to bring MUTATOR X fully level with MUTATOR v0.9)

1. ~~Perf-step evolution clock~~ (done in 0.2.0). Replay's modulation frames and save slots; Shape genes and
   Warp jumps (MUTATOR v0.9b).
2. Chords: Diatonic mode (key, scale, chord type), inversion / voice leading, strum, bass note.
3. Osc 3 "Craft" modifiers as a Character-oscillator engine.
4. Space: Shimmer Up / Shimmer Down / Black Hole Horizon modes in Super-Massive.
5. Jet Flanger (through-zero) in the effect library.
6. Re-voice MUTATOR's best ROM presets on MUTATOR X.
6a. From v0.9d: Virus Classic diseases and Virus Space, the Ecosystem, Capture snapshots, Replay save slots, fx.js
   v0.7 (Horizon, Motion FX, FX MOD, Insert MOD), Organic Wave DNA, analogue drift.
7. Then the MUTATOR X specification's later phases: see [MUTATORX-SPEC-STATUS.md](MUTATORX-SPEC-STATUS.md).
