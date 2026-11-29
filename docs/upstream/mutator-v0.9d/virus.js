/* MUTATOR virus mutator v0.1 (browser proof). Plain code so it ports line-for-line to C++ on the Daisy.
 *
 * One oscillator (the SOURCE, the carrier of the virus) infects another (the TARGET). Each generation (on the chosen clock)
 * a new STRAIN arrives: a mix of traits the source passes on. The infection then runs its course in the engine:
 * it spreads (Incubation), peaks, and the target recovers (Recovery), unless it is Chronic.
 *
 * Traits (each 0..1 unless noted), all scaled by how infected the target is at that moment:
 *   sh    SHAPE   the target's wave turns into the source's wave (played at the target's pitch: harmonics carry over)
 *   ring  RING    the source ring-modulates the target (metallic, inharmonic)
 *   pm    PHASE   the source phase-modulates the target (FM-like growl)
 *   pit   PITCH   the target's pitch is pulled towards the source's pitch, plus the strain's own interval (int, semitones)
 *   fev   FEVER   a fast pitch wobble at frate Hz
 * The strain MUTATES as it goes: each new one is the last one changed by Mutation. IMMUNITY: a strain like the last one
 * infects less and less; a new, different strain gets through again.
 *
 * v0.2 adds out-there traits:
 *   crush ROT      fewer bits and a lower sample rate (digital decay)
 *   fold  TUMOR    wavefolding that swells with the source's signal
 *   sync  SYNC     a phase ramp restarted by every cycle of the source (hard-sync tearing)
 *   spore SPORES   the target's phase jumps to random places, srate = how often (granular glitch)
 *   para  PARASITE every other cycle flipped (an octave-down growl underneath)
 *   trem  TREMOR   the sound chopped on and off, trate = how fast
 *   metal METAL    a short feedback resonator tuned to the source (ratio mratio): metallic, ringing
 * SOUND traits (they infect the whole sound after the filters, whatever the target):
 *   hollow HOLLOW  a comb with negative feedback tuned to the note (hollow, tubey)
 *   scream DANGER  a screaming resonant band-pass sweeping like a siren
 *   subw   SUB WARP the sub dives and wobbles, driven dirty
 *   echo   FX      a warbling ping-pong echo whose time mutates
 * For the engine: Float32Array(22) = sh, ring, pm, pit, int, fev, frate, peak, crush, fold, sync, spore, srate, para, trem, trate, metal, mratio, hollow, scream, subw, echo.
 */
/* v0.3 order: four SETS first (each new strain picks a recipe from that set), then the single traits.
   VIR_STYLES_OLD = the order before v0.3 (old presets are translated by name) */
const VIR_STYLES = ['Musical mix', 'FX mix', 'Dirty mix', 'Crazy mix', 'Talk', 'Shimmer', 'Hollow', 'Pitch', 'Ring', 'Shape', 'Phase', 'Fever', 'FX', 'Metal', 'Danger', 'Sub warp', 'Rot', 'Tumor', 'Sync', 'Spores', 'Parasite', 'Tremor'];
const VIR_STYLES_OLD = ['Mixed', 'Shape', 'Ring', 'Phase', 'Pitch', 'Fever', 'Rot', 'Tumor', 'Sync', 'Spores', 'Parasite', 'Tremor', 'Metal', 'Hollow', 'Danger', 'Sub warp', 'FX', 'Chaos', 'Talk', 'Shimmer'];
const VIR_OLDNEW = { Mixed: 'Musical mix', Chaos: 'Crazy mix' };
const virStyleFromOld = i => { const n = VIR_STYLES_OLD[i | 0] || 'Mixed'; return Math.max(0, VIR_STYLES.indexOf(VIR_OLDNEW[n] || n)) };
const VS = n => Math.max(0, VIR_STYLES.indexOf(n));
const VIR_TXT = ['a bit of every trait', 'the wave turns into the source', 'ring modulation by the source',
  'phase modulation by the source', 'pitch pulled to the source', 'a fast pitch wobble', 'bits and sample rate rot away',
  'wavefolding swells with the source', 'hard-sync tearing', 'random phase jumps (grains)', 'an octave-down growl',
  'chopped on and off', 'a ringing resonator', 'hollow comb on the whole sound', 'a screaming siren resonance', 'the sub dives, dirty', 'a ping-pong echo in time', 'many traits at once', 'a talking vowel filter', 'an octave-up shimmer']; /* (old order) */
const VIR_INT = [0, 0, 0, 7, -5, 12, -12, 5, -7, 3, 19];
const VIR_KEYS = ['sh', 'ring', 'pm', 'pit', 'fev', 'crush', 'fold', 'sync', 'spore', 'para', 'trem', 'metal', 'hollow', 'scream', 'subw', 'echo', 'talk', 'shim'];
/* Mixed = one of these musical recipes (main trait first, its partner after) */
const VIR_SETS = {
  'Musical mix': [['talk'], ['shim'], ['hollow'], ['pit'], ['talk', 'hollow'], ['hollow', 'shim'], ['pit', 'shim'], ['talk', 'shim'], ['pit', 'echo'], ['shim', 'echo']],   /* no buzz-makers here */
  'FX mix': [['ring', 'echo'], ['sh', 'echo'], ['echo'], ['shim', 'echo'], ['talk', 'echo'], ['scream', 'echo'], ['metal', 'echo'], ['spore', 'echo'], ['trem', 'echo'], ['fev', 'echo'], ['pit', 'echo'], ['hollow', 'echo']],
  'Dirty mix': [['crush'], ['fold'], ['para', 'subw'], ['sync'], ['subw'], ['pm'], ['fold', 'subw'], ['crush', 'echo'], ['ring', 'para'], ['sync', 'crush']] };
const VIR_RECIPES_ALL = [['talk'], ['shim', 'echo'], ['hollow'], ['pit', 'echo'], ['ring'], ['echo'], ['talk', 'echo'], ['hollow', 'shim'], ['pm'],
  ['sh'], ['metal'], ['subw'], ['pit'], ['talk', 'hollow'], ['shim'], ['fev', 'echo'], ['scream', 'echo'], ['metal', 'echo']];
/* partners that suit each trait (used 40 % of the time) */
const VIR_PARTNER = { talk: ['echo', 'hollow'], shim: ['echo'], hollow: ['shim', 'echo'], pit: ['echo', 'shim'], ring: ['echo', 'hollow'], echo: ['shim', 'talk'],
  pm: ['hollow', 'echo'], sh: ['talk', 'echo'], metal: ['echo'], subw: ['para'], scream: ['echo'], fev: ['echo'], crush: ['echo'], fold: ['subw'],
  sync: ['echo'], spore: ['echo', 'shim'], para: ['subw'], trem: ['echo'] };
const VIR_KEY_OF = {};
const VIR_NAME = { sh: 'Shape', ring: 'Ring', pm: 'Phase', pit: 'Pitch', fev: 'Fever', crush: 'Rot', fold: 'Tumor', sync: 'Sync', spore: 'Spores', para: 'Parasite',
  trem: 'Tremor', metal: 'Metal', hollow: 'Hollow', scream: 'Danger', subw: 'Sub warp', echo: 'FX', talk: 'Talk', shim: 'Shimmer' };
for (const k in VIR_NAME) VIR_KEY_OF[VIR_NAME[k]] = k;

/* a strain from an older version (missing traits) or with a bad value: fill in / fix every field, so nothing turns into NaN */
function virClean(st) { const o = { ...VIR_ZERO }; for (const k in o) { const v = st && st[k]; if (typeof v === 'number' && isFinite(v)) o[k] = v } return o }
/* strain object -> engine array */
function virArr(st) { const s = { ...VIR_ZERO, ...st }; return Float32Array.from([s.sh, s.ring, s.pm, s.pit, s.int, s.fev, s.frate, s.peak, s.crush, s.fold, s.sync, s.spore, s.srate, s.para, s.trem, s.trate, s.metal, s.mratio, s.hollow, s.scream, s.subw, s.echo, s.talk, s.shim]) }
/* the DISEASES: name, one line, and how a case of it is made. rv(a,b) = a..b as far as Variation allows, pick([...]) = the first
   choice, or (with Variation) another one */
const VIR_DIS = [
  { name: 'Talk', txt: 'the sound talks: vowels a-e-i-o-u', make: (rv, pick) => ({ talk: .95, srate: rv(.15, .55), hollow: rv(0, .35) }) },
  { name: 'Shimmer', txt: 'an octave-up glassy halo with echoes', make: (rv, pick) => ({ shim: .9, echo: rv(.35, .6), trate: pick([.45, .25, .65, .85]) }) },
  { name: 'Hollow', txt: 'hollow, tube and flute tones', make: (rv, pick) => ({ hollow: .95, mratio: pick([0, .29, .43, .71]), shim: rv(0, .35) }) },
  { name: 'Metal', txt: 'ringing metal resonance', make: (rv, pick) => ({ metal: .9, mratio: pick([.14, .43, .71, 0, .29]), echo: rv(.1, .4) }) },
  { name: 'Siren', txt: 'a screaming sweep, like an alarm', make: (rv, pick) => ({ scream: .85, frate: rv(3, 8), echo: .3, trate: pick([.45, .65]) }) },
  { name: 'Echo', txt: 'echoes in time with the tempo', make: (rv, pick) => ({ echo: .95, trate: pick([.45, .65, .25, .85, .05]), shim: rv(0, .45), pit: 0 }) },
  { name: 'Intervals', txt: 'the note jumps to a musical interval', make: (rv, pick) => ({ pit: .9, int: pick([12, 7, -12, 5, 19, -5]), echo: rv(.2, .5), trate: .45 }) },
  { name: 'Ring', txt: 'bell-like ring modulation', make: (rv, pick) => ({ ring: .85, hollow: rv(0, .5), echo: rv(0, .3) }) },
  { name: 'Wobble', txt: 'pitch wobble and tremolo, warbly', make: (rv, pick) => ({ fev: .6, frate: rv(4, 9), trem: rv(.2, .6), trate: rv(.1, .5) }) },
  { name: 'Glitch', txt: 'stutters, jumps and grains', make: (rv, pick) => ({ spore: .8, srate: rv(.1, .7), trem: rv(.2, .6), trate: rv(.2, .8), echo: .35 }) },
  { name: 'Grit', txt: 'dirty: folding, sub growl, a touch of bit rot', make: (rv, pick) => ({ fold: .6, subw: .35, crush: rv(0, .2), para: rv(0, .4) }) },
  { name: 'Sub drop', txt: 'the sub dives and growls', make: (rv, pick) => ({ subw: .9, para: rv(0, .4) }) },
  { name: 'Mutant', txt: 'anything goes: three to five traits', make: (rv, pick, r) => { const o = {}; for (let n = 3 + r.int(3); n > 0; n--) o[VIR_KEYS[r.int(VIR_KEYS.length)]] = r.range(.5, 1); o.int = [12, 7, -12, 0][r.int(4)]; return o } },
];
const VIR_DIS_NAMES = VIR_DIS.map(d => d.name);
/* v2 SPECTRAL INFECTION modes (engine vsUpdate). 12 = Classic: the v1 diseases above */
const VIR_MODES = [
  { name: 'Symbiotic', txt: 'Blends the virus into the mids: warm, evolving pads' },
  { name: 'Parasitic', txt: 'The host wears the virus shape, shifting: organic bass' },
  { name: 'Formant', txt: 'Vowel formants, Position = A E I O U: talking bass' },
  { name: 'Resonant', txt: 'Moving resonant peaks: neuro growls' },
  { name: 'Subharmonic', txt: 'Adds an octave below and half-harmonics: deep, thick' },
  { name: 'Magnetic', txt: 'Harmonics pulled into the clusters: metallic movement' },
  { name: 'Dormant', txt: 'Creeps in over seconds, far harmonics last: atmospheres' },
  { name: 'Pulse', txt: 'Tempo-synced waves of infection, Motion = rate: rollers' },
  { name: 'Phase', txt: 'Coherent phase swirl through the harmonics: texture' },
  { name: 'Adaptive', txt: 'Blooms while you hold, low notes get more: leads' },
  { name: 'Decaying', txt: 'The top dies away first, dusty: dark textures' },
  { name: 'Aggressive', txt: 'Host x virus spectra, controlled: industrial bass' },
  { name: 'Classic', txt: 'The v1 virus: pick a Disease on the Classic screen' }];
const VIR_MODE_NAMES = VIR_MODES.map(m => m.name);
const VIR_DNA_NAMES = ['Osc 2', 'Osc 3', 'Hollow', 'Bell', 'Vocal', 'Glass', 'Growl', 'Random'];
/* a snapshot / strain style: 0..12 = v1 diseases, 100+ = v2 modes */
const virStyleName = st => st >= 100 ? (VIR_MODE_NAMES[st - 100] || 'Spectral') : (VIR_DIS_NAMES[st | 0] || 'Virus');
const VIR_ZERO = { sh: 0, ring: 0, pm: 0, pit: 0, int: 0, fev: 0, frate: 6, peak: 0, crush: 0, fold: 0, sync: 0, spore: 0, srate: .3, para: 0, trem: 0, trate: .3, metal: 0, mratio: .2, hollow: 0, scream: 0, subw: 0, echo: 0, talk: 0, shim: 0 };

class Virus {
  constructor(seed) { this.seed = seed | 0 || 1; this.reset() }
  reset() {
    this.rng = new GenRng(this.seed * 1543 + 7); this.gen = 0; this.lastStyle = 0; this.im = 0;
    this.s = { ...VIR_ZERO };
    this.hist = [this.copy()]; this.hpos = 0; this.build();
  }
  /* held = a SNAPSHOT being played ({s: strain, I: infection level}); live = the strain to go back to when the hold ends */
  /* a snapshot also carries mod (the modulation sources' values) and mut (the other mutators' states); kept as they are */
  copy() { return { s: { ...this.s }, gen: this.gen, im: this.im, st: this.lastStyle, held: this.held ? { ...this.held, s: { ...this.held.s } } : null } }
  load(h) { this.s = virClean(h.s); this.gen = h.gen; this.im = h.im || 0; this.lastStyle = h.st | 0; this.held = h.held ? { ...h.held, s: { ...h.held.s } } : null; this.build() }
  /* HOLD: play a snapshot — its strain, infected to its level, held there */
  hold(snap) { if (!this.held) this.live = { ...this.s }; this.held = { ...snap, s: virClean(snap.s) }; this.s = { ...virClean(snap.s), peak: isFinite(snap.I) ? snap.I : 0 }; this.build() }
  release() { if (this.held && this.live) this.s = { ...this.live }; this.held = null; this.live = null; this.build() }
  /* one generation. o: {style, mut 0..1 (how much the strain changes), strength 0..1, imm 0..1, wild 0..1} */
  /* v1.0 DISEASES. Each key press (when Virus is on) catches a new case of the chosen DISEASE. A disease is a hand-designed
     sound (which traits, how much, tuned musically); VARIATION sets how different each case is from the last
     (0 = every key press the same, 100 % = every one different). How strong you hear it is the INFECT knob (in the engine). */
  step(o) {
    if (this.hpos < this.hist.length - 1) { this.hpos++; this.load(this.hist[this.hpos]); return }
    const r = this.rng, v = Math.max(0, Math.min(1, o.var ?? .5)), D = VIR_DIS[o.dis | 0] || VIR_DIS[0];
    if ((o.mode ?? 12) < 12) {/* v2: this note's case is a set of offsets (cluster positions, vowel, pulse pattern, random DNA seed), 0.5 = no change */
      const vv = Math.min(1, v + (o.wild || 0) * .3), q = () => Math.max(.02, Math.min(.98, .5 + (r.next() - .5) * vv));
      const s = { ...VIR_ZERO, sh: q(), ring: q(), pm: q(), pit: q(), int: q(), fev: q(), frate: q(), crush: q(), fold: q(), sync: q(), spore: 0 };
      s.peak = 1; this.s = s; this.lastStyle = 100 + (o.mode | 0); this.im = 0; this.gen++;
      this.hist.push(this.copy()); if (this.hist.length > 64) this.hist.shift(); this.hpos = this.hist.length - 1; this.build(); return }
    const rv = (a, b) => a + (b - a) * r.next() * v;                                   /* random only as far as Variation allows */
    const pick = arr => (v > 0 && r.next() < v) ? arr[r.int(arr.length)] : arr[0];
    const s = { ...VIR_ZERO, ...D.make(rv, pick, r, v) };
    /* WILD (Settings → Mutations Mid/Crazy): sometimes an extra trait joins in */
    if (o.wild && r.next() < o.wild * .5) { const k = VIR_KEYS[r.int(VIR_KEYS.length)]; s[k] = Math.max(s[k], r.range(.5, .9)) }
    s.peak = 1;
    this.s = s; this.lastStyle = o.dis | 0; this.im = 0;
    this.gen++;
    this.hist.push(this.copy()); if (this.hist.length > 64) this.hist.shift(); this.hpos = this.hist.length - 1;
    this.build();
  }
  back() { if (this.hpos > 0) { this.hpos--; this.load(this.hist[this.hpos]) } }
  build() {
    const s = { ...VIR_ZERO, ...this.s }, a = new Float32Array(24);
    a[0] = s.sh; a[1] = s.ring; a[2] = s.pm; a[3] = s.pit; a[4] = s.int; a[5] = s.fev; a[6] = s.frate; a[7] = s.peak;
    a[8] = s.crush; a[9] = s.fold; a[10] = s.sync; a[11] = s.spore; a[12] = s.srate; a[13] = s.para; a[14] = s.trem; a[15] = s.trate; a[16] = s.metal; a[17] = s.mratio; a[18] = s.hollow; a[19] = s.scream; a[20] = s.subw; a[21] = s.echo; a[22] = s.talk; a[23] = s.shim;
    this.out = a; this.dirty = true;
  }
}
