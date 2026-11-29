# MUTATOR X: playing the genetic oscillator

Everything that isn't genetic (oscillators, warps, filters, envelopes, LFOs, performers, the matrix, effects,
presets, the MPC basics) works as in HELIX: see `HELIX-Manual.pdf`. This guide covers what MUTATOR X adds.

## The idea in one minute

Each wavetable oscillator (A and B) can become an **organism**. Switch **Genetic** on and:

1. **Parent A** is the oscillator's own table at its **WT Pos** (turn WT Pos to choose which frame is the parent).
2. **Parent B** is picked from a list (the other oscillator's table at its WT Pos, this table's last frame, Saw,
   Square, Triangle, Vowel A, Vowel O, Metal, or None).
3. The two are **bred** (**Crossover**, **Cross Amt**, **Split**): the child inherits genes (the level and phase of
   each harmonic) from each parent. It is not a crossfade: Bands gives you A's low end with B's top, Envelope gives
   A's harmonics B's vowel, Phase steals only B's phases.
4. The child is generation 0, the **ancestor**. On every clock tick it **mutates** into the next generation
   (**Evolve** = how much, **Mutation** = how). Each generation inherits from the last, so it travels.
5. **Stability** pulls every generation back towards the ancestor: low = wanders far, high = breathes around home.
6. **Bass Lock** keeps the lowest harmonics exactly as the ancestor has them: the sub and fundamental never move.

The oscillator then plays the current generation with everything HELIX has (warps, unison, filters, FX). Each new
generation crossfades in over **Gen Morph** with no click.

## Controls (desktop: MUTATOR tab, one panel per organism)

| Control | What it does |
|---|---|
| power switch | Genetic on / off (off gives the loaded table back) |
| Parent B | the second parent |
| Crossover | Blend (morph the genes), Bands (A below Split, B above), Odd/Even (A's odd, B's even), Alternate (groups of Split / 4 swap), Random (each gene from B with chance Cross Amt), Envelope (A's detail, B's spectral envelope: vocal shapes), Phase (A's levels, B's phases), Dominant (the louder gene wins) |
| Cross Amt | how much of Parent B |
| Split | the harmonic where Bands switches parent (also the Alternate group size) |
| Seed | the random seed. The same seed and settings always evolve the same way; a new seed starts a new lineage |
| Mutation | Mixed (a different one each generation), Drift (levels wander), Shift (a band moves up / down), Thin (harmonics die), Clone (a strong harmonic copies to its octave / fifth), Odd/Even (hollow <-> bright), Stretch (spectrum squeezes / spreads, pitch stays), Phase (phases scatter: a moving, chorus-like tone), Corrupt (spikes and quantised levels: digital damage), Invert (a band flips), Cluster (energy gathers into a moving formant) |
| Evolve | mutation depth |
| Stability | pull back towards the ancestor each generation |
| Bass Lock | Off, Fund, 1-2, 1-3, 1-5, 1-8: harmonics kept exactly |
| Gen Morph | crossfade time between generations (5 ms: snappy, steppy; 2-4 s: pads that breathe) |
| Evo Clock | **Free** (Evo Rate in Hz), **Tempo** (one generation per Evo Div of the song), **Note On** (one per note), **Manual** (STEP only) |
| Freeze | stops evolving (the sound stays where it is) |
| Max Gens | stop after this many generations (0 = never) |
| Recall | how a saved sound comes back: **Original** = bred again and evolving again from generation 0; **Frozen** = exactly the generation you saved |
| STEP / BACK / RESET | one generation now (even when frozen) / one back through the last 64 / back to generation 0 |
| CAPTURE / Auto / SAVE / CLEAR | the evolution recorder: add the current generation (or every one, with Auto), save the captured frames as a standard 2048-sample wavetable in `Documents/MUTATOR X/Wavetables/Genetic` (it shows up in the table browser, and loads in any wavetable synth), clear |

The screen shows the generation, the last mutation, **DRIFT** (how far from the ancestor) and **ACTIVITY** (how much
the last generation changed), and the first 64 harmonics: filled bars = now, lines = the ancestor, white caps = the
locked harmonics. On the OSC tab the wavetable view shows the parent table as the stack and the organism as the white
wave, with GENETIC - GEN n.

**Modulation**: drag **Mutation A / B** or **Drift A / B** (bottom of the MUTATOR tab, or the matrix) onto any knob.
Mutation spikes on each new generation and decays: put it on filter cutoff and every generation barks. Drift rises as
the organism wanders: put it on a formant filter or reverb mix. **Cross Amt**, **Evolve** and **Stability** are matrix
destinations: a macro on Evolve becomes a "mutation" knob, an envelope on Stability lets notes wander and settle.

## Starting points (the Genetic presets)

| Preset | Try |
|---|---|
| Mutating Reese | hold a note for a few bars: the top of the Reese changes every beat, the weight never moves. Macro 1 = filter |
| Neuro Organism | 1/8 tempo clock, vowel envelope; every generation barks through the formant filter |
| Infected Sub | play a bass line: each note corrupts the top a little more; the sub stays clean |
| Talking Organism | free-running formant clusters, drift on the formant filter |
| Bristol Mutant Roller | a 1/16 roller that never plays the same bar twice (high stability) |
| Evolving DNA Pad | two organisms, 2.5 s crossfades: a pad that breathes |
| Spectral Ghosts | phases bleed in from the table's last frame, through delay and reverb |
| Eroding Machinery | metal crossed with a saw, thinned six times a second: industrial grind |
| Mutating Percussion | a new metallic tone on every hit |

Tips: find a lineage you like, then switch **Freeze** on and **Recall** to Frozen and save: the exact sound is kept.
Or keep Recall Original and note the **Seed**: the same evolution happens every time you play from the start.
Capture a whole lineage with **Auto** and **SAVE** it to get a new wavetable to scan with WT Pos.

## On the MPC

- **OSC -> GENE A** and **MOD -> GENE B** (press the function key again to reach the sub-page): DNA (the tag switches
  the organism on), EVOLVE, CLOCK (with the Organism readout: "Gen 42 Shift 3 fr") and DO (Step, Reset, Capture,
  Save Table). Save Table writes `Wavetables/Genetic/Genetic A 001.wav` beside the plugin.
- The matrix pages now hold each slot's Aux; the Reese controls moved to CHAR OSC (Drift, Drift Rate, Growl, Phase
  Lock) and VOICE (Growl Moves).
- Seed, Split, Max Gens, Recall, Back and Auto Capture have no page (the MPC allows 32) but are plugin parameters:
  set them on the desktop and save the sound, or automate them.

## Splice, Replay and Mutations (0.2.0)

**SPLICE** (desktop: SPLICE tab; MPC: OSC key, SPLICE page). Cuts the target oscillator's single cycle into 2-32
slices and changes the pattern a little on each tick of its own clock: slices swap places (Shuffle), play backwards
(Reverse), repeat the one before (Stutter), drop out (Gate), flip upside down (Invert) or play at half / double speed
(Speed); Mixed picks one each time. **Chop** = how many slices change per tick, **Return** = how fast changed slices
drift back to straight, **Lock 1st** keeps the start of the cycle, **Smooth** softens the slice edges (Hard is
clicky and rhythmic), **Mix** blends with the plain cycle, **Glide** fades each new pattern in. **Straight** goes back
to the plain wave; the same **Seed** always gives the same sequence. It works on top of the genetic oscillator: slice a
mutating organism (preset *Spliced DNA*).

**Clocks** (Genetic and Splice): Free (Rate), Tempo (division), Note On, Manual (Step only), Note Off (the last key
let go), New Note (a new key while one is held: legato lines), LFO (each LFO 1 cycle), Perf Step / Perf Loop
(Performer 1), Random (Rate on average). **Every** = only each Nth event; **Chance** = each event breeds with that
probability.

**MUTATIONS** (one setting for every mutator): Normal = as set. Mid = bigger changes, less pull back, now and then a
wild move (octave leap, hollow comb, tilt bright / dark, a screaming harmonic, a scrambled band). Crazy = big, fast,
wild; Bass Lock is off.

**REPLAY**: while you play, each note's mutations are remembered. **Lock** = replay the last note's on every key
press (the same evolution every time: tame a happy accident); **Live** = back to live mutation. **Record** arms a
take: the next note records until its key goes up (Record until: Key Up) or until Record is pressed again. Timing
As Played (same times) or Clock Steps (one change per tick of each mutator's clock); Play One Shot / Loop /
Ping-Pong; Sync sets the loop length in beats.

## The lit MUTATOR (desktop)

The MUTATOR word in the header is the module's backlit, frosted cut-out: 6 LEDs behind a diffuser. Click it to choose
what it follows: Wave pos (Osc A's position), Envelope, Filter, LFO 1, Performer, Mutation (flashes on new
generations and splice moves), **Disco** (listens to the sound: level, bass hits, treble shimmer), Clock (one sweep per
beat), Fixed, Off; the style (Slide, Pulse, Whole word) and brightness. Colours follow the theme (GLOBAL > Theme).

## Mitosis (0.3.0)

**MITOSIS** (desktop: MITOSIS tab; MPC: MOD key, MITOSIS page) turns the target oscillator into a colony of up to 8
cells: copies of it, each with its own pitch offset, place in the stereo field and level, standing in for its unison
voices. On each tick of its clock the colony changes: **Divide** (one cell splits to 2, 4, 8, then merges back),
**Drift** (every cell wanders), **Pulse** (one cell, then the whole colony), **Scatter** (the colony jumps to new
places), or **Mixed**. **Spread** = how far cells drift in pitch (up to 2 semitones), **Width** = how far across the
stereo field, **Merge** = how hard they are pulled back to one centred cell, **Octaves** = a cell may jump an octave,
**Glide** = how slowly cells move to their new places. **One Cell** goes back to the start; the same **Seed** grows the
same colony. The dish shows the cells: left / right is stereo, up / down is pitch, the white one is the first cell.

## Virus, Spores and Swarm (0.4.0)

**VIRUS** (desktop: VIRUS tab; MPC: MOD key, VIRUS page) infects the target oscillator's wave. Each case of the virus
has a **Mode** (how it infects: Symbiotic blends into the mids, Parasitic eats them, Formant and Resonant add peaks,
Subharmonic adds an octave below, Magnetic pulls partials, Dormant waits, Pulse throbs, Phase scrambles, Adaptive
follows your playing, Decaying fades, Aggressive tears) and **DNA** (what it brings: the other oscillator or Hollow,
Bell, Vocal, Glass, Growl, Random). **Infect** = how much; the **Cluster** sets where in the spectrum it lands and
how it moves; **Protect** keeps the fundamental. The **Course** says how an infection runs: Each Note (incubation,
then recovery; Recovery at the top = never), Steady, Waves, Relapse. **New Case** draws a new virus; **Cure** starts
again. The screen shows the healthy harmonics (teal) and the infected ones (white).

**SPORES** turns a sound into a cloud of grains: from Osc A, Osc B or the whole voice. **Size**, **Density**,
**Scatter**, **Pitch** and **Width** shape the grains; **Tail** lets the cloud ring on after you let go, **Feedback**
and **Spray** make it grow, **Chord** pitches grains to a chord, **Sync** locks them to the tempo, **Scan** /
**Position** read further back, **Duck** keeps the cloud out of the way while you play, **Dormant** holds it back
until a note has been held. Each step re-seeds the cloud's genes.

**SWARM** surrounds the target oscillator with 2-8 voices that modulate each other. **Style** picks the shape
(Cluster, Chord, Harmonic, Bell, Chaos, Drone, or Mixed), **Scale** keeps it in key, **Span** how far apart,
**Warp** / **Chaos** / **Ring** how hard they modulate each other, **Glide** how slowly they move to a new shape.

**Mutate All** (on every mutator page) makes every mutator that is on take one step.

## Disco Mode (desktop)

Leave MUTATOR X silent for a few seconds and Osc A's screen turns into the word MUTATOR, animated, in the lit MUTATOR's
colours. Click the MUTATOR word in the header > Disco Mode for the style (24 animations, Cycle through them all, or a
Random one each time), how long to wait, the speed, or Show now. Click the screen or play a note to get the wave back.
