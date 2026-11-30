# MUTATOR X version history

## Unreleased: band-limited sub and character oscillators (HELIX fix)

HELIX's `bandlimited-osc` change, merged across as docs/SYNC.md describes: the sub oscillator's square / saw /
triangle and the character oscillators' saws and pulses (Hoover, Dread Bass, Rollers) are minimum-phase band-limited
steps (`helix/Blep.h`, from Paula's Revenge) instead of a 2-point polyBLEP. On a held C6 their folded harmonics go from
-44..-96 dBc to -91..-140 dBc (ROLL HOOVER -45 -> -70, its own PWM); `tests/test_bandlimited.cpp`. The wavetable,
genetic, Mitosis and Swarm oscillators read band-limited mipmaps and are unchanged (-136 dBc). Golden fingerprints
regenerated: 10 of 107 presets moved (Dive Bomb's centroid +9%, the top octave the polyBLEP dulled; the rest within
4% / 0.2 dB); no version bump.

## 0.4.0 (29 Nov 2026): MUTATOR v0.9d (Virus, Spores, Swarm, code clean-up)

Matches **MUTATOR v0.9d** (artifact version 1795947584-163e: virus.js, spores.js, swarm.js, the bigger engine.js,
fx.js v0.7, modsys.js v0.2). Copy in `docs/upstream/mutator-v0.9d/`. See
[docs/MERGE.md](docs/MERGE.md#mutator-v09d-update-mutator-x-040).

- **Clean-up**, following MUTATOR's: one place for the mutators (`MutatorKit.h`: ids, one clock table for all seven,
  a lock-free hand-over used by every mutator), one clock loop on the audio thread, shared helpers
  (`MutatorUtil.h`), Replay generalised to every mutator, no more magic numbers.
- **VIRUS** (mutator 4, MUTATOR's v2 spectral infection): a virus infects the target oscillator's table (after
  Genetic, so an evolving organism can be infected). 12 modes (Symbiotic, Parasitic, Formant, Resonant, Subharmonic,
  Magnetic, Dormant, Pulse, Phase, Adaptive, Decaying, Aggressive), DNA from the other oscillator or a built-in
  (Hollow, Bell, Vocal, Glass, Growl, Random per note), a cluster (position, width, resonance, motion), protect,
  smoothing, damping, spread, coherence, memory, and a course (Each Note, Steady, Waves, Relapse) with incubation and
  recovery. Subharmonic plays the slot an octave down. New Case / Back / Cure.
- **SPORES** (mutator 5): a grain cloud fed by Osc A, Osc B or the whole voice: size, density, scatter, pitch, width,
  reverse, sync, window, spray, chord, position, scan, tone, lo-fi, duck, feedback, smooth, tail, Dormant. One cloud
  for the synth (MUTATOR X is polyphonic; MUTATOR has one voice).
- **SWARM** (mutator 6): 2-8 voices round the target oscillator that cross-modulate (warp, chaos, ring) in Cluster,
  Chord, Harmonic, Bell, Chaos or Drone shapes, on a scale, gliding to each new shape. Per voice.
- **Mutate All**: every mutator that is on makes one move.
- 35 presets (107 in all): 16 **Virus** (Velvet Pad, Analog Warmth Bass, Dark Reese Parasite, Liquid Pulse Roller,
  Bristol Roller, Organic Sub, Neuro Cluster Growl, Formant Talker, Vowel Lead, Metallic Drift, Industrial Bass, Alien
  Choir, Dusty Keys, Jungle Atmosphere, Expressive Lead, Corrupted Reese), 13 **Spores** (Endless Cloud Pad, Frozen
  Reese Bloom, Chord Spores Keys, Feedback Garden, Lofi Grain Stab, Ducking Spore Bass, Spore Cloud Pad, Shimmer
  Spores, Stutter Roller, Scattered Reese, Sub Spore Bass, Glitch Spores, Dormant Choir) and 6 **Swarm** (Swarm Drone,
  Cluster Reese, Swarm Bells, FM Swarm Growl, Minor Swarm Choir, Harmonic Swarm Organ). Every earlier preset renders
  exactly as in 0.3.0.
- Desktop: **VIRUS** (host and infected harmonics, infection meter, stage), **SPORES** (the grains) and **SWARM** (the
  voices and who modulates whom) tabs, with Step / Back / Reset / Mutate All.
- MPC: **VIRUS**, **SPORES** and **SWARM** pages (MOD key) with New Case / Cure / Step / Back / Mutate All and live
  readouts. To stay within 32 pages the CURVES, OTT and M13-16 pages went: OTT on / depth moved to MIXER; the envelope
  curves, matrix slots 13-16 and OTT's finer settings are in the MPC's parameter list.
- Not ported yet (backlog): the Virus v1 Classic diseases and Virus Space, the Ecosystem (mutators feeding each other,
  whole-collection snapshots), Capture snapshots per mutator, Replay save slots, fx.js v0.7 (Horizon, new Motion FX,
  FX MOD colour, Insert MOD), Organic Wave DNA, analogue drift, MUTATOR's new filter and drive types.
- Tests: rules and engine runs for all three new mutators, threaded run; 23 suites, TSan / ASan clean.

## 0.3.0 (28 Nov 2026): MUTATOR v0.9c (Mitosis, Disco Mode)

Matches **MUTATOR v0.9c** (artifact version 1795888647-b194: mitosis.js v0.1, engine.js with the cell colony,
Disco Mode). Copy in `docs/upstream/mutator-v0.9c/`.

- **MITOSIS** (mutator 3): the target oscillator (A or B) becomes a colony of up to 8 cells, copies of it with their
  own detune, stereo place and level, playing as its lanes in place of unison. On each tick of its own clock the
  colony Divides (1 > 2 > 4 > 8, then merges back), Drifts, Pulses (one cell, then all) or Scatters; Merge pulls it
  back to one centred cell; Octaves lets a cell jump an octave; every cell glides to its new place (Glide). Spread
  (up to 2 semitones), Width, Cells (2 / 4 / 8), Seed, Freeze, Step / Back / One Cell; Mutations Mid / Crazy make the
  colony fly apart now and then. Same ten clocks with Every and Chance.
- **Replay** now records and replays Mitosis too (four mutators).
- 4 **Mitosis** presets (72 in all): Dividing Reese, Breathing Supersaw, Cell Pulse Stab, Scatter Hoover. Every
  earlier preset renders exactly as in 0.2.0.
- **Disco Mode** (desktop): after a few seconds of silence Osc A's screen turns into the word MUTATOR, animated in one
  of 24 styles (Rise, Fly in, Drop, Shake, Swirl, Ripple, Glitch, Divide, Bounce, Melt, Spin, Pulse, Scan, Fly
  through, Warp, Tumble, Carousel, Slam, Explode, Vortex, Quake, Jelly, Tornado, Tunnel) or Cycle / Random, in the lit
  MUTATOR's colours with a solid 3D edge and slinky trails. Set it from the MUTATOR word's menu (style, after how
  long, speed, show now); click the screen or play to bring the wave back.
- The lit MUTATOR's printed outline is now a layer behind the letters (as on the module), so the font's overlapping
  strokes inside A, M and R no longer show.
- Desktop: new **MITOSIS** tab with MUTATOR's dish view (left-right = stereo, up-down = pitch).
- MPC: new **MITOSIS** page (MOD key) in place of M CURVE (the 32-page limit); the 16 matrix curves are in the
  MPC's parameter list. Mitosis Step / Back / One Cell and a Colony readout.
- Tests: Mitosis rules (divide cycle, pulse, determinism, history, bounds), the colony in the engine (wide, level,
  deterministic), threaded run; 23 suites, TSan / ASan clean.

## 0.2.0 (28 Nov 2026): MUTATOR v0.9b (Splice, Replay, Mutations), black casing, the lit MUTATOR

Matches **MUTATOR v0.9b** (artifact version 1795882639-079b: genetics.js v0.2, splice.js v0.1, the Replay and
Mutations settings). Copy in `docs/upstream/mutator-v0.9b/`. See [docs/MERGE.md](docs/MERGE.md#mutator-v09b-update-mutator-x-020).

- **Genetics v0.2**: Drift up to +-9 dB a generation (missing harmonics grow back), harder Thin and Odd/Even,
  Corrupt spikes more often, **Formant** replaces Phase (a vowel-like peak that moves; same choice slot), the
  crossover "Dominant" is now called **Louder**, Stability pulls back more gently (x0.3).
- **Mutations** (global: Normal / Mid / Crazy): scales every mutator (size, stability, chop, return, bass lock,
  Free / Random speed, Every) and adds **wild moves** (octave leap, hollow, tilt, scream, scramble; for Splice:
  reverse all, drop half, full shuffle).
- **Clocks**: Note Off, New Note (legato), LFO (LFO 1 cycle), Perf Step, Perf Loop and Random join Free / Tempo /
  Note On / Manual; **Every** (only each Nth event) and **Chance** for each mutator. Note events are counted once per
  key (a chord is one event).
- **SPLICE** mutator: the target oscillator's cycle in 2-32 slices that shuffle, reverse, stutter, gate, invert or
  change speed a little more on each tick of its own clock; Chop, Return, Lock 1st, Seed, edge Smooth, Mix, Glide
  between patterns; Step / Back / Straight. Pure phase maths in the oscillator's table read (no buffers).
- **REPLAY**: every note's mutations are kept; **Lock** replays the last note's on every key press (Record arms a
  take that stops on key up or on a second press). Timing As Played / Clock Steps; Play One Shot / Loop / Ping-Pong;
  Sync to 1/16 ... 4 bars.
- 5 **Splice** presets (68 in all): Chopped Reese, Amen Slice Bass, Reverse Hoover, Gated Organ Stab, Spliced DNA.
  The 4 Genetic presets whose sound changed with genetics v0.2 have new golden renders; the 54 HELIX ones are unchanged.
- **Black casing**: desktop panels and background are black (flat, outlined); MPC strips and ground black. Screens
  stay navy.
- **The backlit MUTATOR** (desktop header): the module's frosted word with 6 LEDs behind a diffuser, simulated: the
  LED gradient, a glow through the frosting and the printed grey outline. Click it for the light source (Wave pos,
  Envelope, Filter, LFO 1, Performer, Mutation, Disco, Clock, Fixed, Off), style (Slide / Pulse / Whole word),
  brightness, fixed fade / spread. Colours follow the theme. Engine: `Engine::lightMonitor()`.
- Desktop: new **SPLICE** tab (Splice, Replay, Mutations); Every and Chance on the MUTATOR tab.
- MPC: new **SPLICE** page (OSC key: Splice, Slice Shape, Splice Clock, Replay + Mutations + readouts); Every on
  GENE A / B; LFO Steps and Rate Jump moved to MACROS and the Jump Macro to SCENES (Filth joined Scene Setup) to stay
  within 32 pages. Freeze, Seed, Split, Max Gens, Recall and Auto Capture per organism, Chance, and the Splice / Replay
  settings not on the page are in the MPC's parameter list.
- Tests: `test_mutators` (genetics v0.2, wild moves, clocks, Every / Chance, Splicer rules and determinism, splice
  in the engine, Replay lock / record); 23 suites.

## 0.1.0 (28 Nov 2026): HELIX + MUTATOR in equilibrium

Based on **HELIX 0.5.5** (`TwistedGenetics/Twisted-Helix` 00fa808) and **MUTATOR v0.9** (genetic Osc 1; engine.js
v0.4, genetics.js v0.1, fx.js v0.7). See [docs/MERGE.md](docs/MERGE.md).

- **Genetic oscillator** on both wavetable oscillators (MUTATOR's genetic Osc 1, ported and extended): 512-harmonic
  DNA by FFT, 8 crossover modes, 10 mutation types + Mixed, Stability, Bass Lock (up to 1-8), built-in parents,
  seeded, 64-generation history, Free / Tempo / Note On / Manual clocks, Freeze, Max Gens, click-free generation
  crossfade (Gen Morph), the evolution recorder with WAV export, Original / Frozen recall.
- Mod sources Mutation A / B and Drift A / B; Cross Amt, Evolve, Stability as matrix destinations.
- MUTATOR's warps Scrunch, Fold, Mutate; MUTATOR's Motion effects Reverse Echo, Pitch Spiral, Tape Stop, Grain Cloud.
- 9 Genetic factory presets (63 in all).
- The MUTATOR look on desktop and MPC: black panel, navy screens, the module's theme pairs, clear lit knobs, stacked
  waves, Montserrat (desktop). New MUTATOR tab (desktop), GENE A / GENE B pages (MPC, with Step / Back / Reset /
  Capture / Save Table and an Organism readout); MPC pages reorganised to stay within 32.
- Preset format 3 (`mutatorx-preset`; HELIX presets load). New plugin ids (VST3 / AU `MtX1`, MPC `TgMx`), names and
  folders, so MUTATOR X installs beside HELIX.
- Tests: `test_genetics`, `test_mutator_fx` (22 suites); the 54 HELIX presets render exactly as in HELIX 0.5.5.
- Desktop: offline bounces run the genetic service every block; the service runs at 30 Hz.
