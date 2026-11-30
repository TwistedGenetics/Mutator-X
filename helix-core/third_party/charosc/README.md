Character oscillators, ported from Twisted Genetics' own logue SDK units:

* `hoover_dsp.h`  — TwistedGenetics/TwistedGenetics-Hoover- (core/hoover_dsp.h)
* `dreadbass.h`   — TwistedGenetics/Dread-Bass (core/dreadbass.h)
* `rollers.h`     — TwistedGenetics/Rollers_Bass (core/rollers.h)

Two changes:
* the fixed 48 kHz sample-rate constants became per-thread variables (`kSampleRate`, `setSampleRate`), so they run at
  the host rate (and an offline print at another rate on another thread leaves the live voices alone);
* the saws' and pulses' jumps are band-limited steps (`helix/Blep.h`, from Paula's Revenge) when the engine is given
  a table (`blep`, set by CharOsc): each engine keeps a `helix::BlepRing` and adds every wrap to it, in place of the
  2-point polyBLEP (whose leftovers folded back 40-60 dB down on a high C; now below -100 dBc, see
  tests/test_bandlimited.cpp). Without a table the polyBLEP code runs as before. In `dreadbass.h` this is the one-voice
  `Engine<float>` only (the four-lane NEON build keeps its polyBLEP).

Used by helix-core/src/CharOsc.cpp, the only core file that includes them (tests/test_bandlimited.cpp also includes
two of them, to measure them with their drift turned off).
