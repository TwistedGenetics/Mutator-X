# MUTATOR X

**Don't just modulate sound. Evolve it.**

A genetic wavetable synthesizer for dark drum & bass, neurofunk, jungle, rollers and bass music, by Twisted
Genetics. MUTATOR X is the two Twisted Genetics synths brought together:

- **HELIX**: the engine, the AU / VST3 / Standalone plugin and the native Akai MPC plugin (wavetable oscillators,
  warps, unison, sub, noise, the character oscillator, 2 filters with the Mega Synth models, 4 envelopes, 4 LFOs,
  2 performers, a 16-slot matrix, the effects library, presets).
- **MUTATOR** (the Eurorack module design, v0.9): the **genetic oscillator**, its Motion effects and warps, and its
  whole look: black panel, navy screens, the mint / cyan theme pairs, stacked waves, Montserrat.

Each wavetable oscillator can become an organism. Its waveform's DNA (the amplitude and phase of 512 harmonics) is
bred from two parents, then mutates one generation at a time, pulled back towards its ancestor by Stability. The
low harmonics can be locked, so the sub never moves however hard the rest mutates. It is band-limited, click-free
and reproducible from a seed.

![Conventional morph vs genetic evolution](docs/demo/morph_vs_genetic.png)

*The same saw, held for 31 beats at 170 BPM. Left: a conventional wavetable morph repeats every bar (spectra one bar
apart differ by 0.00 dB) and moves the fundamental by 3.8 dB. Right: the genetic oscillator never repeats (4.5 dB one
bar apart, 6.2 dB two bars apart) and its fundamental and second harmonic do not move at all (Bass Lock 1-2). See
[docs/MUTATORX-SPEC-STATUS.md](docs/MUTATORX-SPEC-STATUS.md#demonstration).*

| Desktop (MUTATOR tab) | MPC (GENE A) |
|---|---|
| ![MUTATOR tab](docs/img/mutatorx_mutator.png) | ![GENE A on the MPC](docs/img/mpc_gene_a.png) |

**0.2.0** (MUTATOR v0.9b): the **Splice** mutator (the cycle cut into slices that reorder, reverse, stutter and gate
on a clock), **Replay** (lock a note's mutations and play them back on every key), **Mutations** Normal / Mid / Crazy
with wild moves, ten evolution clocks with Every and Chance, an all-black casing, and the module's **backlit
MUTATOR** word simulated in the plugin's header (click it: Disco, Wave pos, Envelope, Clock ...).

**0.3.0** (MUTATOR v0.9c): **Mitosis**, a colony of up to 8 cells that divide, drift, pulse and scatter (each with
its own pitch and stereo place), and **Disco Mode**, the word MUTATOR animated on Osc A's screen when it's quiet.

**0.4.0** (MUTATOR v0.9d): three new mutators. **Virus** infects the wave with another sound's spectrum (12 modes,
built-in DNA, a course of incubation and recovery), **Spores** turns the sound into a grain cloud, **Swarm** surrounds
an oscillator with 2-8 voices that modulate each other. Mutate All, 35 new presets, and the mutator code tidied up the
way MUTATOR's was.

| Desktop | MPC |
|---|---|
| ![VIRUS tab](docs/img/mutatorx_virus.png) | ![VIRUS on the MPC](docs/img/mpc_virus.png) |
| ![SPORES tab](docs/img/mutatorx_spores.png) | ![SPORES on the MPC](docs/img/mpc_spores.png) |
| ![SWARM tab](docs/img/mutatorx_swarm.png) | ![SWARM on the MPC](docs/img/mpc_swarm.png) |

| Desktop (MITOSIS tab) | MPC (MITOSIS) |
|---|---|
| ![MITOSIS tab](docs/img/mutatorx_mitosis.png) | ![MITOSIS on the MPC](docs/img/mpc_mitosis.png) |

| Desktop (SPLICE tab) | MPC (SPLICE) |
|---|---|
| ![SPLICE tab](docs/img/mutatorx_splice.png) | ![SPLICE on the MPC](docs/img/mpc_splice.png) |

| Document | What |
|---|---|
| [docs/MUTATORX-GUIDE.md](docs/MUTATORX-GUIDE.md) | How to play the genetic oscillator (desktop and MPC) |
| [docs/MERGE.md](docs/MERGE.md) | How HELIX and MUTATOR were combined: every overlapping feature and what was kept, ported, left out |
| [docs/MUTATORX-SPEC-STATUS.md](docs/MUTATORX-SPEC-STATUS.md) | The MUTATOR X specification, engine by engine: implemented, experimental, planned; architecture, maths, tests, numbers |
| [docs/SYNC.md](docs/SYNC.md) | Keeping MUTATOR X in step after each MUTATOR (or HELIX) update |
| [CHANGELOG.md](CHANGELOG.md) | Version history |
| [docs/HELIX-Manual.pdf](docs/HELIX-Manual.pdf) | The shared engine's manual (everything except the genetic parts) |
| [docs/PLATFORM.md](docs/PLATFORM.md), [docs/PERF.md](docs/PERF.md) | What the MPC allows; CPU numbers (HELIX engine) |

## Folders

The engine keeps HELIX's folder and namespace names (`helix-core`, `namespace helix`) on purpose: HELIX fixes then
merge straight across (see [docs/SYNC.md](docs/SYNC.md)). Everything you see is MUTATOR X.

| Folder | What |
|---|---|
| `helix-core/` | Pure C++17 DSP library: no JUCE, no OS calls on the audio path, no allocation or locks on the audio thread. MUTATOR X adds `Genetics.h/.cpp` (DNA, crossover, mutation, the organism), `GeneticService.cpp` (the engine's genetic service and clock) and `MutatorFx.h/.cpp` (MUTATOR's Motion effects) |
| `helix-render/` | Offline CLI: preset + MIDI file -> WAV, factory preset export, `--bench` |
| `helix-desktop/` | JUCE 8 plugin: VST3 / AU / Standalone in the MUTATOR skin (embedded Montserrat, `fonts/`), with the MUTATOR page; `tools/snapshot.cpp` renders the editor headlessly |
| `helix-mpc/` | MPC target (MPC Plugin SDK), the MUTATOR skin generated by `tools/make_skin.py` (32 pages incl. GENE A / GENE B) |
| `Presets/` | the 63 factory presets as JSON (24 HELIX + 30 HELIX pack + 9 Genetic) |
| `tests/` | the HELIX suites plus `test_genetics` and `test_mutator_fx` (22 suites) |
| `docs/demo/` | the morph-vs-genetic lab presets, MIDI and picture; `tools/genetic_demo_analyse.py` measures them |
| `external/mpc-plugin-builder-sdk` | the official MPC Plugin SDK (git submodule, pinned) |

## Build

Requirements: CMake >= 3.22, a C++17 compiler, Ninja (optional). Python 3 (+ Pillow) for the MPC build and skin.

```
git submodule update --init                     # the MPC Plugin SDK
cmake -B build -G Ninja && cmake --build build  # core, render CLI, tests, MPC app + ui generator
ctest --test-dir build                          # all 22 suites

# Desktop plugin (fetches JUCE 8.0.4, or -DHELIX_JUCE_DIR=<checkout>)
cmake -B build-desktop -G Ninja -DHELIX_BUILD_DESKTOP=ON && cmake --build build-desktop
#   macOS: VST3 + AU + Standalone in build-desktop/helix-desktop/MutatorXDesktop_artefacts/
#   headless editor screenshots: -DHELIX_DESKTOP_SNAPSHOT=ON, then MutatorXSnapshot <dir> [preset] [theme]

# MPC plugin folder (native + arm32 + arm64, skin, validation)
helix-mpc/build.sh                              # -> helix-mpc/build/Twisted Genetics - VST - MUTATOR X/
python3 helix-mpc/tools/make_skin.py --params helix-mpc/build/params.json   # after changing pages or parameters

# Render, benchmark, the genetic demo
build/helix-render/helix-render --factory "Neuro Organism" --midi riff.mid --out organism.wav
build/helix-render/helix-render --bench --seconds 20
build/helix-render/helix-render --preset docs/demo/lab_genetic.json --midi docs/demo/held.mid --seconds 12.5 --float --out lab_genetic.wav
```

## Licences

MUTATOR X itself: no licence chosen yet (all rights reserved until one is). The MPC Plugin SDK is MIT (inMusic). JUCE
(desktop wrapper only) is dual-licensed AGPLv3 / commercial: check its terms before distributing a desktop binary.
Montserrat (embedded in the desktop plugin) is under the SIL Open Font License 1.1
(`helix-desktop/fonts/OFL-Montserrat.txt`). Third-party DSP carried over from HELIX keeps its own notices in
`helix-core/third_party/`.
