/* MUTATOR mitosis mutator v0.1 (browser proof). Plain code so it ports line-for-line to C++ on the Daisy.
 *
 * The target oscillator's voice is a colony of up to 8 CELLS: copies of it, each with its own detune (semitones),
 * stereo position and level. Each generation (on the chosen clock) the colony changes: cells divide (1 → 2 → 4 → 8),
 * drift apart in pitch and space, pulse between one and many, or scatter. Merge pulls them back to one centred cell.
 * The engine glides every cell to its new place (Glide), so the change breathes instead of jumping.
 *
 * For the engine: Float32Array(24) = detune[8], pan[8], level[8].
 */
const MIT_CELLS = [2, 4, 8];
const MIT_STYLES = ['Mixed', 'Divide', 'Drift', 'Pulse', 'Scatter'];
const MIT_TXT = ['a bit of everything', 'cells split in two, then merge', 'cells wander in pitch and space',
  'one cell, then many, then one', 'cells jump to new places'];

class Cells {
  constructor(seed) { this.seed = seed | 0 || 1; this.reset() }
  reset() {
    this.rng = new GenRng(this.seed * 977 + 3); this.gen = 0; this.n = 1; this.lastStyle = 0; this.up = true;
    this.det = new Float32Array(8); this.pan = new Float32Array(8);
    this.hist = [this.copy()]; this.hpos = 0; this.build();
  }
  copy() { return { n: this.n, det: this.det.slice(), pan: this.pan.slice(), gen: this.gen, up: this.up } }
  load(h) { this.n = h.n; this.det.set(h.det); this.pan.set(h.pan); this.gen = h.gen; this.up = h.up !== false; this.build() }
  /* split cell k into k and k+n: the new one starts beside its parent */
  divide(spread, width) {
    const r = this.rng, n = this.n;
    for (let k = 0; k < n && n + k < 8; k++) {
      const d = spread * r.range(.15, .5), w = width * r.range(.2, .6);
      this.det[n + k] = this.det[k] + d; this.det[k] -= d * .5;
      this.pan[n + k] = Math.max(-1, Math.min(1, this.pan[k] + w)); this.pan[k] = Math.max(-1, Math.min(1, this.pan[k] - w));
    }
    this.n = Math.min(8, n * 2);
  }
  merge() { this.n = Math.max(1, this.n >> 1); }
  /* one generation. o: {max cells, spread (semitones), width 0..1, merge 0..1 (pull back), style, oct bool, wild 0..1} */
  step(o) {
    if (this.hpos < this.hist.length - 1) { this.hpos++; this.load(this.hist[this.hpos]); return }
    const r = this.rng, st = o.style === 0 ? 1 + r.int(MIT_STYLES.length - 1) : o.style;
    this.lastStyle = st;
    switch (st) {
      case 1: /* Divide: grow to the maximum, then merge back down, and again */
        if (this.up) { if (this.n < o.max) this.divide(o.spread, o.width); if (this.n >= o.max) this.up = false }
        else { this.merge(); if (this.n <= 1) this.up = true } break;
      case 2: /* Drift: every cell wanders */
        if (this.n < 2) this.divide(o.spread, o.width);
        for (let k = 0; k < this.n; k++) { this.det[k] += o.spread * r.range(-.45, .45); this.pan[k] = Math.max(-1, Math.min(1, this.pan[k] + o.width * r.range(-.5, .5))) } break;
      case 3: /* Pulse: one cell, then the whole colony */
        if (this.n > 1) this.n = 1; else { while (this.n < o.max) this.divide(o.spread, o.width) } break;
      default: /* Scatter: the colony jumps to new places */
        this.n = o.max;
        for (let k = 0; k < 8; k++) { this.det[k] = o.spread * r.range(-1, 1); this.pan[k] = o.width * r.range(-1, 1) }
    }
    /* octaves: a cell may jump an octave up or down */
    if (o.oct) for (let k = 1; k < this.n; k++) if (r.next() < .25) this.det[k] = (r.next() < .5 ? -12 : 12) + r.range(-.1, .1) * o.spread;
    /* WILD (Settings → Mutations): the whole colony flies apart */
    if (o.wild && r.next() < o.wild * .5) { this.n = o.max; for (let k = 1; k < 8; k++) { this.det[k] = r.range(-1, 1) * (o.spread * 2 + (r.next() < .3 ? 12 : 0)); this.pan[k] = r.range(-1, 1) } }
    /* Merge: pull every cell back towards the centre (cell 1 stays the anchor) */
    for (let k = 0; k < 8; k++) { this.det[k] -= this.det[k] * o.merge * .3; this.pan[k] -= this.pan[k] * o.merge * .3 }
    if (r.next() < o.merge * .15 && this.n > 1) this.merge();
    this.det[0] *= .5; /* the first cell stays close to the played pitch */
    for (let k = 0; k < 8; k++) this.det[k] = Math.max(-24, Math.min(24, this.det[k]));
    this.n = Math.min(this.n, o.max);
    this.gen++;
    this.hist.push(this.copy()); if (this.hist.length > 64) this.hist.shift(); this.hpos = this.hist.length - 1;
    this.build();
  }
  back() { if (this.hpos > 0) { this.hpos--; this.load(this.hist[this.hpos]) } }
  build() {
    const a = new Float32Array(24);
    for (let k = 0; k < 8; k++) { a[k] = this.det[k]; a[8 + k] = this.pan[k]; a[16 + k] = k < this.n ? 1 : 0 }
    this.out = a; this.dirty = true;
  }
}
