/* MUTATOR splice mutator v0.1 (browser proof). Plain code so it ports line-for-line to C++ on the Daisy.
 *
 * Osc 1's single cycle is cut into N slices (2–32). A PATTERN says, for each slice of the output, which source slice
 * it plays and how: normal, reversed, dropped (silent), inverted, half speed or double speed. Each "generation" (on the
 * chosen clock, like Genetic) the pattern mutates a little; Return pulls slices back to straight. The engine does the
 * playback as phase maths (MutEngine.spliceRead), so it is cheap: no buffers, no FFT.
 *
 * Pattern encoding (Int16Array, 4 per slice): [source slice, op, fade in, fade out].
 * Fades are only set where a slice doesn't join its neighbour smoothly, so a straight pattern is exactly the plain wave.
 */
const SPL_SLICES = [2, 4, 8, 16, 32];
const SPL_STYLES = ['Mixed', 'Shuffle', 'Reverse', 'Stutter', 'Gate', 'Invert', 'Speed'];
const SPL_OPS = ['', 'R', '–', '±', '½', '×2']; /* op labels on screen: normal (source number), Reverse, drop, invert, half, double */
const SPL_TXT = ['a bit of everything', 'slices swap places', 'slices play backwards', 'a slice repeats the one before',
  'slices drop out', 'slices flip upside down', 'slices play at half or double speed'];

class Splicer {
  constructor(seed) { this.seed = seed | 0 || 1; this.n = 8; this.reset() }
  reset() {
    this.rng = new GenRng(this.seed); this.gen = 0;
    this.src = new Int8Array(32); this.op = new Int8Array(32);
    for (let k = 0; k < 32; k++) { this.src[k] = k; this.op[k] = 0 }
    this.hist = [this.copy()]; this.hpos = 0; this.lastStyle = 0; this.build();
  }
  setSlices(n) { if (n === this.n) return; this.n = n; this.reset() }
  copy() { return { src: this.src.slice(), op: this.op.slice(), gen: this.gen } }
  load(h) { this.src.set(h.src); this.op.set(h.op); this.gen = h.gen; this.build() }
  /* is slice k straight (plays itself, forwards)? */
  straight(k) { return this.src[k] === k && this.op[k] === 0 }
  changed() { let c = 0; for (let k = 0; k < this.n; k++) if (!this.straight(k)) c++; return c }
  /* one generation. o: {chop 0..1, style, ret 0..1, lock1 bool} */
  step(o) {
    if (this.hpos < this.hist.length - 1) { this.hpos++; this.load(this.hist[this.hpos]); return }
    const n = this.n, r = this.rng, first = o.lock1 ? 1 : 0;
    /* Return: each altered slice may go back to straight */
    for (let k = 0; k < n; k++) if (!this.straight(k) && r.next() < o.ret * .35) { this.src[k] = k; this.op[k] = 0 }
    /* Chop: how many slices change this generation */
    const changes = Math.max(1, Math.round(o.chop * n * .5 * r.range(.5, 1.5)));
    for (let c = 0; c < changes; c++) {
      if (n - first <= 0) break;
      const k = first + r.int(n - first);
      const st = o.style === 0 ? 1 + r.int(SPL_STYLES.length - 1) : o.style;
      this.lastStyle = st;
      switch (st) {
        case 1: { const j = first + r.int(n - first); const s = this.src[k]; this.src[k] = this.src[j]; this.src[j] = s; break } /* Shuffle */
        case 2: this.op[k] = this.op[k] === 1 ? 0 : 1; break;                                                             /* Reverse */
        case 3: { const p = (k + n - 1) % n; this.src[k] = this.src[p]; this.op[k] = this.op[p]; break }                 /* Stutter */
        case 4: this.op[k] = this.op[k] === 2 ? 0 : 2; break;                                                             /* Gate */
        case 5: this.op[k] = this.op[k] === 3 ? 0 : 3; break;                                                             /* Invert */
        default: this.op[k] = this.op[k] === 4 || this.op[k] === 5 ? 0 : (r.next() < .5 ? 4 : 5);                      /* Speed */
      }
    }
    /* WILD (Settings → Mutations): a whole-pattern move: everything reversed, half the slices dropped, or a full shuffle */
    if (o.wild && r.next() < o.wild * .6) {
      const w = r.int(3);
      for (let k = first; k < n; k++) {
        if (w === 0) this.op[k] = this.op[k] === 1 ? 0 : 1;
        else if (w === 1) { if (r.next() < .5) this.op[k] = 2 }
        else { const j = first + r.int(n - first), t = this.src[k]; this.src[k] = this.src[j]; this.src[j] = t; this.op[k] = r.int(6) === 0 ? 3 : this.op[k] }
      }
    }
    this.gen++;
    this.hist.push(this.copy()); if (this.hist.length > 64) this.hist.shift(); this.hpos = this.hist.length - 1;
    this.build();
  }
  back() { if (this.hpos > 0) { this.hpos--; this.load(this.hist[this.hpos]) } }
  /* pattern for the engine, with fades wherever two neighbouring slices don't join up */
  build() {
    const n = this.n, P = new Int16Array(n * 4);
    const endOf = k => { const s = this.src[k], o = this.op[k]; return o === 2 ? 'z' : o === 1 ? s : o === 4 ? s + .5 : s + 1 };
    const startOf = k => { const s = this.src[k], o = this.op[k]; return o === 2 ? 'z' : o === 1 ? s + 1 : s };
    const sign = k => this.op[k] === 3 ? -1 : 1;
    for (let k = 0; k < n; k++) {
      const nx = (k + 1) % n, pv = (k + n - 1) % n;
      const joinNext = this.op[k] !== 2 && this.op[nx] !== 2 && sign(k) === sign(nx) && ((endOf(k) % n) === (startOf(nx) % n));
      const joinPrev = this.op[k] !== 2 && this.op[pv] !== 2 && sign(k) === sign(pv) && ((endOf(pv) % n) === (startOf(k) % n));
      P[4 * k] = this.src[k]; P[4 * k + 1] = this.op[k]; P[4 * k + 2] = joinPrev ? 0 : 1; P[4 * k + 3] = joinNext ? 0 : 1;
    }
    this.pat = P; this.dirty = true;
  }
}
