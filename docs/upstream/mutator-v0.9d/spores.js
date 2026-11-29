/* MUTATOR spores mutator v0.1 (browser proof). Plain code so it ports line-for-line to C++ on the Daisy.
 *
 * The target oscillator's sound bursts into a CLOUD of tiny grains (spores). The engine keeps the last ~2.7 s of the
 * target in a buffer and plays up to 24 overlapping grains from it, each with its own start point (Scatter = how far
 * back), length (Size), pitch (Pitch: some grains an octave / fifth up or down), direction (Reverse) and stereo place
 * (Width). Each generation (on the chosen clock) the colony of spores changes: a new set of GENES that scale your knobs.
 * Styles: Cloud (long soft grains), Shimmer (octaves and fifths up), Stutter (grains repeat one moment = rhythmic
 * stutter), Scatter (grains from all over, wide), Sub (octaves down), Glitch (tiny, reversed, jumpy).
 * DORMANT stops the buffer recording: the cloud keeps replaying the moment it went dormant.
 *
 * Genes (multipliers of the knobs, or set values): ks size x, kd density x, kc scatter x, ps pitch set (0 none,
 * 1 octaves, 2 shimmer up, 3 fifths/fourths, 4 sub, 5 any semitone), pp pitch chance, rv reverse chance, kw width x,
 * jt timing jitter, an anchor (1 = grains start from one moment, re-chosen each generation).
 */
const SPO_STYLES = ['Mixed', 'Cloud', 'Shimmer', 'Stutter', 'Scatter', 'Sub', 'Glitch'];
const SPO_TXT = ['a bit of everything', 'long soft grains, a cloud', 'grains an octave or fifth up, glassy',
  'grains repeat one moment: stutter', 'grains from all over, wide', 'grains an octave or two down', 'tiny reversed jumpy grains'];
const SPO_SYNC = ['Free', '1/4', '1/8', '1/8T', '1/16', '1/16T', '1/32'];
const SPO_SYNC_DIV = [0, 1, 2, 3, 4, 6, 8];
const SPO_PSET = ['None', 'Octaves', 'Shimmer', 'Fifths', 'Sub', 'Any'];
const SPO_ZERO = { ks: 1, kd: 1, kc: 1, ps: 0, pp: 0, rv: 0, kw: 1, jt: .3, an: 0 };

class Spores {
  constructor(seed) { this.seed = seed | 0 || 1; this.reset() }
  reset() { this.rng = new GenRng(this.seed * 613 + 11); this.gen = 0; this.lastStyle = 0; this.g = { ...SPO_ZERO }; this.hist = [this.copy()]; this.hpos = 0; this.dirty = true }
  copy() { return { g: { ...this.g }, gen: this.gen, st: this.lastStyle } }
  load(h) { this.g = { ...SPO_ZERO, ...h.g }; this.gen = h.gen | 0; this.lastStyle = h.st | 0; this.dirty = true }
  /* one generation. o: {style, pitch 0..1 (Pitch knob), var 0..1 (Variation), wild 0..1} */
  step(o) {
    if (this.hpos < this.hist.length - 1) { this.hpos++; this.load(this.hist[this.hpos]); return }
    const r = this.rng, st = o.style === 0 ? 1 + r.int(SPO_STYLES.length - 1) : o.style, p = o.pitch, v = o.var ?? .5;
    const vr = (a, b) => { const m = (a + b) / 2; return m + (r.range(a, b) - m) * (.3 + .7 * v) };   /* Variation widens the spread */
    let g = { ...SPO_ZERO };
    switch (st) {
      case 1: g = { ks: vr(1.1, 1.7), kd: vr(.8, 1.2), kc: vr(.4, .9), ps: r.next() < .5 ? 1 : 0, pp: p * .35, rv: .05, kw: vr(.7, 1), jt: .5, an: 0 }; break;
      case 2: g = { ks: vr(1.2, 1.8), kd: vr(.8, 1.1), kc: vr(.5, 1), ps: 2, pp: .3 + .6 * p, rv: 0, kw: vr(.8, 1), jt: .5, an: 0 }; break;
      case 3: g = { ks: vr(.25, .6), kd: vr(1, 1.6), kc: vr(0, .05), ps: r.next() < p ? 1 : 0, pp: p * .3, rv: r.next() < .3 ? .3 : 0, kw: vr(.3, .7), jt: .05, an: 1 }; break;
      case 4: g = { ks: vr(.6, 1.2), kd: vr(.9, 1.4), kc: vr(1.3, 2), ps: 3, pp: p * .5, rv: .3, kw: 1, jt: .9, an: 0 }; break;
      case 5: g = { ks: vr(1, 1.5), kd: vr(.7, 1), kc: vr(.3, .8), ps: 4, pp: .4 + .5 * p, rv: .05, kw: vr(.5, .9), jt: .4, an: 0 }; break;
      default: g = { ks: vr(.15, .4), kd: vr(1.2, 2), kc: vr(.6, 1.6), ps: 5, pp: p * .6, rv: .5, kw: 1, jt: 1, an: r.next() < .5 ? 1 : 0 };
    }
    /* WILD (Settings → Mutations): a burst of chaos */
    if (o.wild && r.next() < o.wild * .5) { g.kc *= 2; g.ps = 5; g.pp = Math.max(g.pp, .6); g.rv = Math.max(g.rv, .4); g.jt = 1 }
    this.g = g; this.lastStyle = st; this.gen++;
    this.hist.push(this.copy()); if (this.hist.length > 64) this.hist.shift(); this.hpos = this.hist.length - 1; this.dirty = true;
  }
  back() { if (this.hpos > 0) { this.hpos--; this.load(this.hist[this.hpos]) } }
  /* knobs (0..1) x genes -> engine array: size s, density /s, scatter s, pitch set, pitch chance, reverse, width, jitter, anchor, generation */
  out(k) {
    const g = this.g, c = x => Math.max(0, Math.min(1, x));
    return [Math.min(.9, .015 * Math.pow(33, k.size) * g.ks), Math.min(120, 3 * Math.pow(30, k.dens) * g.kd), Math.min(2.4, 1.5 * k.scat * k.scat * g.kc + .002),
      k.pitch < .01 ? 0 : g.ps, c(g.pp), c(g.rv + k.rev), c(k.wid * g.kw), c(g.jt), g.an, this.gen]
  }
}
