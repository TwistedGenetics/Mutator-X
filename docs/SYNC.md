# Keeping MUTATOR X in step

MUTATOR X has two upstreams: **MUTATOR** (the module design and its browser proof, where new ideas appear first) and
**HELIX** (the engine). Run this after each MUTATOR update (and when HELIX gets a fix), then check the result against
the MUTATOR X specification ([MUTATORX-SPEC-STATUS.md](MUTATORX-SPEC-STATUS.md)).

## Where things came from

| MUTATOR X file | Upstream |
|---|---|
| `helix-core/src/Genetics.cpp`, `include/helix/Genetics.h` | MUTATOR `genetics.js` (`genAnalyse`, `genCrossover`, `genMutate`, `genSanitise`, `GeneticOsc`) |
| `helix-core/src/Splice.cpp`, `include/helix/Splice.h` | MUTATOR `splice.js` (`Splicer`) and `engine.js` `spliceFn` |
| `helix-core/src/Mitosis.cpp`, `include/helix/Mitosis.h` | MUTATOR `mitosis.js` (`Cells`) and `engine.js` `mcGlide` / `mcSum` |
| `helix-core/src/Virus.cpp`, `include/helix/Virus.h`, `src/VirusService.cpp` | MUTATOR `virus.js` and `engine.js` `vsUpdate` (v2 infection) |
| `helix-core/src/Spores.cpp`, `include/helix/Spores.h` | MUTATOR `spores.js` and `engine.js` `spProc` |
| `helix-core/src/Swarm.cpp`, `include/helix/Swarm.h`, `Oscillator.cpp` `renderSwarm` | MUTATOR `swarm.js` and `engine.js` `swProc` |
| `helix-core/include/helix/MutatorKit.h` | MUTATOR's mutator table and shared clock settings (`index.html` / `engine.js`) |
| `helix-desktop/src/DiscoMode.h` | MUTATOR `index.html` `discoFrame`, `discoDraw0`, `discoSeg` (Disco Mode) |
| `helix-core/src/MutatorService.cpp` | MUTATOR `index.html` `mutClock`, `splTick`, the Replay functions (`rp*`, `mutStepped`) |
| `helix-desktop/src/MutatorLight.h` | MUTATOR `index.html` `drawHelixLight`, `discoFeed`, `PALS`, the `.model.lit` CSS |
| `helix-core/src/MutatorFx.cpp` | MUTATOR `fx.js` `MutMotion` cases 2, 3, 4, 8 |
| `helix-core/src/Oscillator.cpp` warps Scrunch / Fold / Mutate | MUTATOR `engine.js` `warp()` case 6, `voice()` fold and mutate |
| `helix-desktop/src/Theme.cpp` palettes, knobs, buttons | MUTATOR `index.html` `PALS`, `.cap`, `.pbtn`, screen colours `C` |
| `helix-desktop/src/Displays.cpp` stacked waves, screen | MUTATOR `index.html` `gOsc()`, `drawFrame()` |
| `helix-mpc/tools/make_skin.py` palette, knob, `wtpos_frame` | the same |
| everything else | HELIX (same file names, `namespace helix`) |

## After a MUTATOR update

1. **Get the new version.** Read the artifact "MUTATOR proof of concept" (its files: `engine.js`, `genetics.js`,
   `splice.js`, `mitosis.js`, `virus.js`, `spores.js`, `swarm.js`, `fx.js`, `modsys.js`, `sdcard.js`, `index.html`; last synced: `docs/upstream/mutator-v0.9d/`) and note its version line (`MUTATOR v0.9: ...`, the `v=` query
   on the script tags) in [CHANGELOG.md](../CHANGELOG.md).
2. **Diff by area** against the last synced version (keep a copy of each synced version's files in
   `docs/upstream/mutator-<version>/` so the next diff is mechanical):
   - `genetics.js` changed: port the change into `Genetics.cpp` line for line (same names: `genMutate` ->
     `gen::mutate` ...). Keep MUTATOR X's extensions (512 genes, the extra crossover / mutations, built-in parents)
     and add any new enum at the **end** of its choice list in `Params.cpp` (presets store indices).
   - New mutation / crossover type, clock, lock: append to the enum in `Genetics.h`, the list in `Params.cpp`, raise
     the parameter's max in `ParamList.inc`, add it to `test_genetics`.
   - `engine.js` / `fx.js` changed: is it something HELIX already has (see the table in [MERGE.md](MERGE.md))? Then
     only check HELIX's version still covers it. Is it new? Port it as a warp (append to `Warp` and
     `choices::warpMode`), an effect (append to the end of `kTypes` in `FxLibrary.cpp` and `choices::fxLibType`, raise
     the four slot-type maxima, keep `kFirstHelixType` right) or a Character-osc engine.
   - New parameters: always **append** to `ParamList.inc` (never insert: the MPC stores parameters by index), with a
     comment naming the MUTATOR X version.
   - Look changes (`index.html` CSS / colours): update `Theme.cpp`, `Displays.cpp` and `make_skin.py`'s palette.
   - Modular-only additions (jacks, CV modes, encoders, SD screens): leave out, list them in MERGE.md. Panel-light
     changes (the MUTATOR word's sources / styles): port into `MutatorLight.h`.
   - Commercial or third-party waveform banks (e.g. `massive.json`): don't import.
3. **Rebuild and test**: `cmake --build build && ctest --test-dir build` (all suites), then
   `HELIX_WRITE_CHOICES=1 build/tests/test_choice_lists` if a choice list changed, `HELIX_UPDATE_GOLDEN=1
   build/tests/test_presets` only if a preset was meant to change (and check the 54 HELIX entries did not).
4. **MPC**: `helix-mpc/tools/sync_core.sh` (new core files), `helix-mpc/build.sh` (or `build.py --target native
   --toolchain gcc` without zig) for `params.json`, then `python3 helix-mpc/tools/make_skin.py --params
   helix-mpc/build/params.json --preview /tmp/prev` and `audit_skin.py` (32 pages maximum).
5. **Desktop**: build the plugin; `-DHELIX_DESKTOP_SNAPSHOT=ON` and `MutatorXSnapshot /tmp/snap 69` (Breathing Supersaw; 72, 88, 101 for the Virus, Spores and Swarm screens; it also writes Disco Mode frames) to look at
   every tab without a display.
6. **Check against the specification**: update the status table in MUTATORX-SPEC-STATUS.md (what moved from
   Planned to Implemented), re-run the demonstration (`tools/genetic_demo_analyse.py`) if the genetic core changed.
7. **Version**: bump `CMakeLists.txt`, `helix-mpc/plugin.json` (this triggers the release workflow) and
   `HelixMpc.cpp`'s `i.version`; add a CHANGELOG entry naming the MUTATOR version it now matches.

## After a HELIX fix

HELIX and MUTATOR X share file names, so a HELIX commit usually applies directly:
`git -C ../Twisted-Helix format-patch -1 <commit> --stdout | git am -3`. Conflicts are expected only in the files
MUTATOR X changed: `ParamList.inc` (keep both appended blocks: HELIX's new lines go **before** the MUTATOR X block
only if they are not yet released in MUTATOR X; otherwise after it), `Params.cpp` choice lists, `Engine.*`,
`Voice.cpp`, `Oscillator.*`, `FxLibrary.cpp`, `Preset.*`, `FactoryPresets.cpp`, the desktop editor / theme and
`make_skin.py`. Product names, plugin ids and paths stay MUTATOR X's.
