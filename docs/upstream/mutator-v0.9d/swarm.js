/* MUTATOR swarm mutator v0.1 (browser proof). Plain code so it ports line-for-line to C++ on the Daisy.
 *
 * After the cluster ideas of the Forge TME Vhikk X (written from scratch): the target oscillator becomes a SWARM of 2-8
 * oscillators that modulate each other. Each voice plays a blend of a sine and the target's own wave (Wave), at its own
 * pitch, level and stereo place, and is modulated by another voice of the swarm (its source):
 *   WARP left of centre = phase modulation between the voices (smooth, glassy, metallic)
 *   WARP right of centre = exponential FM between the voices (growling, unstable, chaotic)
 *   SPAN (bipolar) = how far the voices spread in pitch; left spreads them the other way, right also spreads them in stereo
 *   SCALE = Free, or the voices land on Major / Minor / Penta / Octaves+5ths
 *   CHAOS = each voice also modulates itself and drifts; RING = ring modulation by the source voice
 * Each generation (on the chosen clock) the swarm gets new GENES, chosen by the Style: per-voice pitch offsets, wave
 * offsets, levels, pan and who modulates whom.
 *
 * Genes per voice k (0..7): o pitch offset -1..1 (voice 0 is always the root), h harmonic / bell ratio,
 * w wave offset -1..1, l level, p pan -1..1, s source voice. The engine glides every voice to its new place.
 */
const SWM_STYLES = ['Mixed', 'Cluster', 'Chord', 'Harmonic', 'Bell', 'Chaos', 'Drone'];
const SWM_TXT = ['a bit of everything', 'a detuned cloud of voices', 'voices land on chord notes', 'voices on whole-number harmonics',
  'inharmonic bell ratios, metallic', 'random routing, voices fight each other', 'octaves and fifths, slow and deep'];
const SWM_VOICES = [2, 3, 4, 6, 8];
const SWM_SCALES = ['Free', 'Major', 'Minor', 'Penta', 'Oct + 5th'];
const SWM_SC = [null, [0, 2, 4, 5, 7, 9, 11], [0, 2, 3, 5, 7, 8, 10], [0, 3, 5, 7, 10], [0, 7]];
const SWM_BELL = [1, 2.756, 5.404, 8.933, 1.414, 3.17, 4.16, 6.8];

class Swarm {
  constructor(seed) { this.seed = seed | 0 || 1; this.reset() }
  zero() { const g = { st: 0 }; for (let k = 0; k < 8; k++) { g['o' + k] = 0; g['h' + k] = 1; g['w' + k] = 0; g['l' + k] = 1; g['p' + k] = 0; g['s' + k] = (k + 1) % 8 } return g }
  reset() { this.rng = new GenRng(this.seed * 977 + 5); this.gen = 0; this.lastStyle = 0; this.g = this.zero();
    /* generation 0: an even spread, so the plain swarm already sounds like a cluster */
    for (let k = 1; k < 8; k++) { this.g['o' + k] = ((k & 1) ? 1 : -1) * Math.ceil(k / 2) / 4; this.g['p' + k] = ((k & 1) ? 1 : -1) * Math.min(1, k / 4); this.g['h' + k] = k + 1; this.g['l' + k] = 1 - k * .06 }
    this.hist = [this.copy()]; this.hpos = 0; this.dirty = true }
  copy() { return { g: { ...this.g }, gen: this.gen, st: this.lastStyle } }
  load(h) { this.g = { ...this.zero(), ...h.g }; this.gen = h.gen | 0; this.lastStyle = h.st | 0; this.dirty = true }
  /* one generation. o: {style, var 0..1 (Variation), wild 0..1} */
  step(o) {
    if (this.hpos < this.hist.length - 1) { this.hpos++; this.load(this.hist[this.hpos]); return }
    const r = this.rng, st = o.style === 0 ? 1 + r.int(SWM_STYLES.length - 1) : o.style, v = o.var ?? .5;
    const g = this.zero(), b = this.g, nv = (x, a) => x + (a - x) * (.25 + .75 * v);   /* Variation: how far from the last generation */
    g.st = st;
    for (let k = 0; k < 8; k++) {
      const sgn = r.next() < .5 ? -1 : 1;
      let off = 0, h = 1, l = .55 + .45 * r.next(), w = r.range(-1, 1), p = r.range(-1, 1), s = (k + 1) % 8;
      switch (st) {
        case 1: off = sgn * r.range(.05, 1); break;                                      /* CLUSTER: anywhere in the spread */
        case 2: off = sgn * (1 + r.int(4)) / 4; break;                                    /* CHORD: in steps (the scale places them) */
        case 3: h = 1 + r.int(8); off = 0; break;                                         /* HARMONIC: whole-number ratios */
        case 4: h = SWM_BELL[r.int(8)]; off = 0; w = r.range(-1, -.3); break;              /* BELL: inharmonic, sine-heavy */
        case 5: off = sgn * r.next(); s = r.int(8); l = .4 + .6 * r.next(); break;         /* CHAOS: who modulates whom is random */
        default: off = sgn * [0, .5, 1][r.int(3)]; l = k ? .35 + .4 * r.next() : 1; w = r.range(-.6, .4); break;   /* DRONE */
      }
      if (k === 0) { off = 0; h = 1; l = 1 }                                              /* voice 1 always the root */
      g['o' + k] = nv(b['o' + k], off); g['h' + k] = st === 3 || st === 4 ? h : nv(b['h' + k], h); g['w' + k] = nv(b['w' + k], w);
      g['l' + k] = nv(b['l' + k], l); g['p' + k] = nv(b['p' + k], p); g['s' + k] = s
    }
    /* WILD (Settings → Mutations, Ecosystem Mutate): routing scrambled, voices thrown wider */
    if (o.wild && r.next() < o.wild * .6) for (let k = 1; k < 8; k++) { g['s' + k] = r.int(8); g['o' + k] = Math.max(-1, Math.min(1, g['o' + k] * 1.6)) }
    this.g = g; this.lastStyle = st; this.gen++;
    this.hist.push(this.copy()); if (this.hist.length > 64) this.hist.shift(); this.hpos = this.hist.length - 1; this.dirty = true;
  }
  back() { if (this.hpos > 0) { this.hpos--; this.load(this.hist[this.hpos]) } }
  /* knobs -> engine array, 5 per voice: ratio, level, pan, wave 0..1, source; [40] = generation.
     k: {n voices, span 0..1 (0.5 = none), scale, wave 0..1} */
  out(k) {
    const g = this.g, st = g.st | 0, sp = (k.span - .5) * 2, as = Math.abs(sp), sc = SWM_SC[k.scale | 0], a = new Float32Array(41);
    for (let i = 0; i < 8; i++) {
      const o = i * 5; if (i >= k.n) { a[o] = 1; a[o + 1] = 0; a[o + 4] = 0; continue }
      let ratio;
      if (st === 3 || st === 4) ratio = 1 + ((g['h' + i] || 1) - 1) * as * (sp < 0 && st === 3 ? .5 : 1);   /* harmonic / bell ratios, Span = how far towards them */
      else {
        let semi = (g['o' + i] || 0) * 12 * as * (sp < 0 ? -1 : 1);                      /* up to an octave each way */
        if (st === 6) semi = Math.round((g['o' + i] || 0) * 2) * (sp < 0 ? -12 : 12) * Math.min(1, as * 1.5) / 2 + ((g['o' + i] || 0) > .7 ? 7 * as : 0);
        if (sc && i) { const oc = Math.floor(semi / 12), r = semi - oc * 12; let best = sc[0], bd = 99; for (const d of [...sc, 12]) if (Math.abs(d - r) < bd) { bd = Math.abs(d - r); best = d } semi = oc * 12 + best }
        ratio = Math.pow(2, semi / 12)
      }
      a[o] = ratio; a[o + 1] = Math.max(0, Math.min(1, g['l' + i] ?? 1));
      a[o + 2] = Math.max(-1, Math.min(1, (g['p' + i] || 0) * (.15 + .85 * Math.max(0, sp))));   /* right of centre spreads them in stereo */
      a[o + 3] = Math.max(0, Math.min(1, k.wave + (g['w' + i] || 0) * .35));
      a[o + 4] = ((g['s' + i] | 0) % k.n + k.n) % k.n
    }
    a[40] = this.gen; return a
  }
}
