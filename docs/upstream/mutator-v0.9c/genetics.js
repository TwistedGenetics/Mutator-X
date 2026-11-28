/* MUTATOR genetic engine v0.2 (browser proof). Written plainly so it ports line-for-line to C++ for the Daisy.
 *
 * A waveform's "DNA" is its first NH harmonics: amplitude and phase of each (from a 2048-sample single cycle).
 *   analyse()   cycle -> DNA        (a DFT here; an FFT on the Daisy)
 *   crossover() two parents -> child DNA, several ways (not a crossfade)
 *   mutate()    DNA -> the next generation, pulled back towards its ancestor by Stability
 *   build()     DNA -> 8 band-limited copies of the cycle (128, 64, 32 ... 1 harmonics) so high notes don't alias
 * Bass protection: harmonics up to "Lock" keep the ancestor's level and phase, so the sub and fundamental never move.
 * Loudness: each generation is scaled to the ancestor's energy, with a peak limit, so evolution doesn't jump in level.
 * All randomness comes from a seeded generator, so the same seed and settings give the same evolution again. */
const GEN_NH = 128, GEN_N = 2048, GEN_LEVELS = 8;
const GEN_CAPS = [128, 64, 32, 16, 8, 4, 2, 1];
const GEN_XMODES = ['Blend', 'Bands', 'Odd/even', 'Alternate', 'Random', 'Envelope', 'Louder'];
const GEN_TYPES = ['Mixed', 'Drift', 'Shift', 'Thin', 'Clone', 'Odd/even', 'Stretch', 'Formant', 'Corrupt'];
/* evolution clocks (new ones are added at the end so saved presets keep theirs) */
const GEN_CLOCKS = ['Free', 'Gate', 'Clock', 'Perf step', 'Manual', 'CV 1', 'CV 2', 'CV 3',
  'LFO', 'Gate off', 'New note', 'Perf loop', 'M1 loop', 'M2 loop', 'M3 loop', 'M4 loop', 'Random'];
const GEN_EVERY = [1, 2, 3, 4, 6, 8, 12, 16, 24, 32];
const GEN_LOCKS = ['Off', 'Fund', '1–2', '1–3', '1–5'];
const GEN_LOCKH = [0, 1, 2, 3, 5];

class GenRng {
  constructor(seed) { this.s = (seed >>> 0) || 1 }
  next() { /* mulberry32 */ let t = this.s += 0x6D2B79F5; t = Math.imul(t ^ t >>> 15, t | 1); t ^= t + Math.imul(t ^ t >>> 7, t | 61); return ((t ^ t >>> 14) >>> 0) / 4294967296 }
  range(a, b) { return a + (b - a) * this.next() }
  int(n) { return Math.min(n - 1, Math.floor(this.next() * n)) }
}

const GenSin = (() => { const s = new Float32Array(GEN_N); for (let i = 0; i < GEN_N; i++) s[i] = Math.sin(2 * Math.PI * i / GEN_N); return s })();

class Genome {
  constructor() { this.amp = new Float32Array(GEN_NH + 1); this.ph = new Float32Array(GEN_NH + 1); this.gen = 0 }
  copy() { const g = new Genome(); g.amp.set(this.amp); g.ph.set(this.ph); g.gen = this.gen; return g }
  energy() { let e = 0; for (let h = 1; h <= GEN_NH; h++) e += this.amp[h] * this.amp[h]; return e }
  /* how different two genomes sound, 0..1 (weighted spectral distance) */
  static distance(a, b) { let d = 0, t = 0; for (let h = 1; h <= GEN_NH; h++) { const w = 1 / Math.sqrt(h); d += w * Math.abs(a.amp[h] - b.amp[h]); t += w * (a.amp[h] + b.amp[h]) } return t > 0 ? Math.min(1, 2 * d / t) : 0 }
}

/* ---------- DNA from a single cycle ---------- */
function genAnalyse(read /* p 0..1 -> sample */) {
  const x = new Float32Array(GEN_N);
  let dc = 0;
  for (let i = 0; i < GEN_N; i++) { x[i] = read(i / GEN_N); dc += x[i] }
  dc /= GEN_N;
  const g = new Genome();
  for (let h = 1; h <= GEN_NH; h++) {
    let re = 0, im = 0;
    for (let i = 0; i < GEN_N; i++) { const k = (h * i) & (GEN_N - 1), v = x[i] - dc; re += v * GenSin[(k + GEN_N / 4) & (GEN_N - 1)]; im += v * GenSin[k] }
    re *= 2 / GEN_N; im *= 2 / GEN_N;
    g.amp[h] = Math.hypot(re, im);
    g.ph[h] = Math.atan2(re, im); /* sample = sum amp * sin(2 pi h p + ph) */
  }
  return g;
}

/* ---------- crossover: parent A x parent B -> child ---------- */
/* amount: how much of B; split: harmonic where Bands switches parent */
function genCrossover(A, B, mode, amount, split, rng) {
  const c = new Genome(), am = Math.max(0, Math.min(1, amount));
  const spectralEnv = g => { /* smoothed spectral envelope: average over a sliding window of harmonics */ const e = new Float32Array(GEN_NH + 1); for (let h = 1; h <= GEN_NH; h++) { let s = 0, n = 0; const w = Math.max(1, Math.round(h * .25)); for (let k = Math.max(1, h - w); k <= Math.min(GEN_NH, h + w); k++) { s += g.amp[k]; n++ } e[h] = s / n } return e };
  const eA = mode === 5 ? spectralEnv(A) : null, eB = mode === 5 ? spectralEnv(B) : null;
  for (let h = 1; h <= GEN_NH; h++) {
    let a = A.amp[h], p = A.ph[h];
    const b = B.amp[h], q = B.ph[h];
    let fromB = 0; /* 0..1 how much this gene comes from B */
    switch (mode) {
      case 0: fromB = am; break;                                    /* Blend: spectral morph (amplitudes and phases separately) */
      case 1: fromB = h >= split ? am : 0; break;                   /* Bands: A below the split, B above */
      case 2: fromB = h % 2 === 0 ? am : 0; break;                  /* Odd/even: A's odd harmonics, B's even ones */
      case 3: fromB = (Math.floor((h - 1) / Math.max(1, split / 4)) % 2) ? am : 0; break; /* Alternate groups of harmonics */
      case 4: fromB = rng.next() < am ? 1 : 0; break;               /* Random inheritance, gene by gene */
      case 5: { /* Envelope: A's fine structure shaped by B's spectral envelope */
        const k = eA[h] > 1e-6 ? eB[h] / eA[h] : 0; c.amp[h] = a * (1 - am + am * Math.min(8, k)); c.ph[h] = p; continue }
      default: { /* Louder: each harmonic from whichever parent has more of it (Amount = how far towards that) */ const w = b > a ? am : 0; c.amp[h] = a + (b - a) * w; c.ph[h] = p + genWrap(q - p) * w; continue }
    }
    c.amp[h] = a + (b - a) * fromB;
    c.ph[h] = p + genWrap(q - p) * fromB;
  }
  return c;
}
function genWrap(x) { x = (x + Math.PI) % (2 * Math.PI); if (x < 0) x += 2 * Math.PI; return x - Math.PI }

/* ---------- one generation ----------
   cur: current genome, anc: ancestor (what Stability pulls back to)
   o: {depth 0..1, type, stability 0..1, lock (harmonics protected)} */
function genMutate(cur, anc, o, rng) {
  const n = cur.copy(); n.gen = cur.gen + 1;
  const depth = o.depth, A = n.amp, P = n.ph, lockH = o.lock | 0;
  const type = o.type === 0 ? 1 + rng.int(GEN_TYPES.length - 1) : o.type;
  const peak = Math.max(1e-6, ...A.subarray(1));
  switch (type) {
    case 1: /* Drift: every harmonic's level wanders, up to ±9 dB per generation at full depth, and missing ones can grow back */
      for (let h = 1; h <= GEN_NH; h++) A[h] = Math.max(0, A[h] * Math.pow(2, depth * rng.range(-1.5, 1.5)) + depth * peak * .04 * rng.range(0, 1) / h); break;
    case 2: { /* Shift: a band of harmonics moves up or down by one */
      const lo = 1 + rng.int(24), hi = Math.min(GEN_NH, lo + 4 + rng.int(Math.round(8 + depth * 60))), dir = rng.next() < .5 ? -1 : 1, mix = .3 + .7 * depth;
      const src = A.slice();
      for (let h = lo; h <= hi; h++) { const s = h - dir; if (s >= 1 && s <= GEN_NH) A[h] = src[h] * (1 - mix) + src[s] * mix } break }
    case 3: /* Thin: some harmonics die */
      for (let h = 2; h <= GEN_NH; h++) if (rng.next() < depth * .4) A[h] *= rng.range(0, .12); break;
    case 4: { /* Clone: a strong harmonic copies itself to its octave and neighbours */
      let best = 1; for (let h = 2; h <= 32; h++) if (A[h] * rng.range(.5, 1.5) > A[best]) best = h;
      for (const t of [best * 2, best * 3, best + 1, best - 1]) if (t >= 2 && t <= GEN_NH) A[t] = Math.max(A[t], A[best] * depth * rng.range(.3, .8)); break }
    case 5: { /* Odd/even: tip the balance between odd (hollow, square) and even (bright, saw) */
      const k = rng.next() < .5 ? -1 : 1;
      for (let h = 2; h <= GEN_NH; h++) A[h] *= Math.pow(2, k * (h % 2 ? 1 : -1) * depth * 1.5); break }
    case 6: { /* Stretch: the spectrum is squeezed or spread (redistributed onto harmonic bins, so pitch stays put) */
      const s = 1 + depth * rng.range(-.25, .25), src = A.slice(); A.fill(0);
      for (let h = 1; h <= GEN_NH; h++) { const t = h === 1 ? 1 : 1 + (h - 1) * s, i = Math.floor(t), f = t - i; if (i >= 1 && i <= GEN_NH) A[i] += src[h] * (1 - f); if (i + 1 <= GEN_NH) A[i + 1] += src[h] * f } break }
    case 7: { /* Formant: a resonant peak (like a vowel) appears or moves across the harmonics; phases shift a little with it.
         (A pure phase change alters the drawn shape but is barely heard, so phases are never mutated on their own.) */
      const c = 2 + rng.range(0, 22), bw = 1.5 + rng.range(0, 3), g = depth * rng.range(1.5, 4);
      for (let h = 2; h <= GEN_NH; h++) { const x = (h - c) / bw; A[h] *= 1 + g * Math.exp(-x * x); P[h] += depth * .3 * rng.range(-1, 1) } break }
    default: { /* Corrupt: a few harmonics spike, others drop to quantised steps */
      const steps = Math.max(2, Math.round(10 - depth * 8));
      for (let h = 2; h <= GEN_NH; h++) { if (rng.next() < depth * .2) A[h] = peak * rng.range(.2, .8) / Math.sqrt(h); A[h] = Math.round(A[h] / peak * steps) / steps * peak } }
  }
  /* WILD moves (Settings → Mutations: Mid sometimes, Crazy often): big jumps you can't miss */
  if (o.wild && rng.next() < o.wild) {
    const w = rng.int(5);
    if (w === 0) { /* octave leap: the odd harmonics fall away, so it jumps up an octave (or comes back down) */
      const up = A[1] > A[2] * .3; for (let h = 1; h <= GEN_NH; h += 2) A[h] *= up ? .05 : 8 }
    else if (w === 1) { /* hollow: every Nth harmonic removed (nasal, comb-like) */
      const k = 2 + rng.int(4), off = rng.int(k); for (let h = 2; h <= GEN_NH; h++) if (h % k === off) A[h] *= .02 }
    else if (w === 2) { /* tilt: very bright or very dark */
      const t = rng.next() < .5 ? -1.2 : 1.2; for (let h = 2; h <= GEN_NH; h++) A[h] *= Math.pow(h, t * .5) }
    else if (w === 3) { /* scream: one mid harmonic shoots up */
      const h0 = 3 + rng.int(14); A[h0] = peak * rng.range(1, 2.5); if (h0 + 1 <= GEN_NH) A[h0 + 1] = peak * .6 }
    else { /* scramble: the levels of a band of harmonics are shuffled */
      const lo = 2 + rng.int(6), hi = Math.min(GEN_NH, lo + 6 + rng.int(18)); for (let h = hi; h > lo; h--) { const j = lo + rng.int(h - lo + 1), t = A[h]; A[h] = A[j]; A[j] = t; P[h] += rng.range(-3, 3) } }
  }
  /* Stability: pull every gene back towards the ancestor */
  const st = Math.max(0, Math.min(1, o.stability)) * .3; /* gentler pull (v0.2), so it can wander far enough to be heard */
  for (let h = 1; h <= GEN_NH; h++) { A[h] += (anc.amp[h] - A[h]) * st; P[h] += genWrap(anc.ph[h] - P[h]) * st }
  /* bass protection: locked harmonics are exactly the ancestor's */
  for (let h = 1; h <= Math.min(lockH, GEN_NH); h++) { A[h] = anc.amp[h]; P[h] = anc.ph[h] }
  genSanitise(n, anc, lockH);
  return { g: n, type };
}
/* keep the genome finite, bounded and as loud as the ancestor */
function genSanitise(g, anc, lockH) {
  for (let h = 1; h <= GEN_NH; h++) { if (!isFinite(g.amp[h]) || g.amp[h] < 0) g.amp[h] = 0; if (!isFinite(g.ph[h])) g.ph[h] = 0; g.ph[h] = genWrap(g.ph[h]) }
  const ea = anc.energy(), eg = g.energy();
  if (eg > 1e-9 && ea > 1e-9) {
    /* scale the unlocked harmonics so total energy matches the ancestor's */
    let el = 0; for (let h = 1; h <= lockH; h++) el += g.amp[h] * g.amp[h];
    const target = Math.max(1e-9, ea - el), have = Math.max(1e-9, eg - el), k = Math.min(4, Math.sqrt(target / have));
    for (let h = lockH + 1; h <= GEN_NH; h++) g.amp[h] *= k;
  }
}

/* ---------- DNA -> 8 band-limited cycles (Float32Array 8 x 2048) ---------- */
function genBuild(g, out) {
  out = out || new Float32Array(GEN_LEVELS * GEN_N);
  out.fill(0);
  /* the full cycle first, then each lower level just drops harmonics (sum built cumulatively from the top cap down) */
  const tmp = new Float32Array(GEN_N);
  let peak = 0;
  for (let L = GEN_LEVELS - 1; L >= 0; L--) {
    const lo = L === GEN_LEVELS - 1 ? 1 : GEN_CAPS[L + 1] + 1, hi = GEN_CAPS[L];
    for (let h = lo; h <= hi; h++) {
      const a = g.amp[h]; if (a < 1e-7) continue;
      const ph = Math.round(g.ph[h] / (2 * Math.PI) * GEN_N);
      for (let i = 0; i < GEN_N; i++) tmp[i] += a * GenSin[(h * i + ph) & (GEN_N - 1)];
    }
    out.set(tmp, L * GEN_N);
  }
  for (let i = 0; i < GEN_N; i++) peak = Math.max(peak, Math.abs(out[i]));
  /* normalise all levels by the full cycle's peak, softly: keeps the waveform's own loudness changes small */
  const k = peak > 1e-6 ? 1 / Math.max(peak, .35) : 1;
  for (let i = 0; i < out.length; i++) out[i] *= k;
  return out;
}
/* which band-limited level to play: the most harmonics that stay under ~0.45 x sample rate */
function genLevel(f0, rmax, sr) {
  const maxH = .45 * sr / Math.max(1, f0 * rmax);
  for (let L = 0; L < GEN_LEVELS; L++) if (GEN_CAPS[L] <= maxH) return L;
  return GEN_LEVELS - 1;
}

/* ---------- the organism: ancestor, current generation, history, evolution clock ---------- */
class GeneticOsc {
  constructor(seed) {
    this.seed = seed | 0 || 1; this.rng = new GenRng(this.seed);
    this.anc = new Genome(); this.anc.amp[1] = 1; this.cur = this.anc.copy();
    this.hist = [this.cur.copy()]; this.hpos = 0; /* history: up to 64 generations, for Reverse */
    this.activity = 0; this.lastType = 0; this.acc = 0; this.recent = [];
    this.table = genBuild(this.cur); this.dirty = true;
  }
  setAncestor(g, keepEvolution) {
    /* new parents: the current generation keeps evolving but is now attracted to the new ancestor */
    this.anc = g; if (!keepEvolution) this.reset();
  }
  reset() { this.recent = []; this.rng = new GenRng(this.seed); this.cur = this.anc.copy(); this.cur.gen = 0; this.hist = [this.cur.copy()]; this.hpos = 0; this.activity = 0; this.rebuild() }
  step(o) { /* one generation forward (or forward through history if we stepped back) */
    if (this.hpos < this.hist.length - 1) { this.hpos++; this.cur = this.hist[this.hpos].copy(); this.rebuild(); return }
    const r = genMutate(this.cur, this.anc, o, this.rng);
    this.activity = Math.min(1, this.activity * .5 + Genome.distance(this.cur, r.g) * 4);
    this.lastType = r.type; this.cur = r.g;
    this.hist.push(this.cur.copy()); if (this.hist.length > 64) this.hist.shift(); this.hpos = this.hist.length - 1;
    this.rebuild();
  }
  back() { if (this.hpos > 0) { this.hpos--; this.cur = this.hist[this.hpos].copy(); this.rebuild() } }
  rebuild() { this.table = genBuild(this.cur); this.dirty = true; this.recent.push(this.table); if (this.recent.length > 12) this.recent.shift() }
  /* a table object the engine's shapeX() can read (frame 0 = the full cycle) */
  readFull(p) { const T = this.table, ip = p * GEN_N, i = Math.floor(ip) & (GEN_N - 1), f = ip - Math.floor(ip); return T[i] + (T[(i + 1) & (GEN_N - 1)] - T[i]) * f }
}
