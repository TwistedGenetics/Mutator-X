# MUTATOR X version history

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
