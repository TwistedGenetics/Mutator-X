// MUTATOR X genetic waveform engine. See Genetics.h. Ported from MUTATOR v0.9 genetics.js (same algorithms, same
// seeded generator), with an FFT instead of the browser's DFT, 512 genes instead of 128, three extra operators
// (Dominant crossover, Invert and Cluster mutations) and built-in parents.
#include "helix/Genetics.h"
#include "helix/FFT.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace helix {
namespace gen {

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;
inline float wrapPi(float x)
{
    x = std::fmod(x + kPi, kTwoPi);
    if (x < 0.0f) x += kTwoPi;
    return x - kPi;
}
inline float clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
}

int lockHarmonics(int c) { static const int h[] = {0, 1, 2, 3, 5, 8}; return h[c < 0 ? 0 : (c > 5 ? 5 : c)]; }

// ------------------------------------------------------------------------------------------------ genome

double Genome::energy() const { return energyFrom(1); }
double Genome::energyFrom(int h0) const
{
    double e = 0.0;
    for (int h = std::max(1, h0); h <= kHarmonics; ++h) e += (double)amp[h] * amp[h];
    return e;
}

float Genome::distance(const Genome& a, const Genome& b)
{
    double d = 0.0, t = 0.0;
    for (int h = 1; h <= kHarmonics; ++h)
    {
        const double w = 1.0 / std::sqrt((double)h);
        d += w * std::fabs(a.amp[h] - b.amp[h]);
        t += w * (a.amp[h] + b.amp[h]);
    }
    return t > 0.0 ? (float)std::min(1.0, 2.0 * d / t) : 0.0f;
}

// ---------------------------------------------------------------------------------------- analyse / rebuild

// Forward FFT bin h of x = a sin(2 pi h n / N + ph) is -i (N/2) a e^{i ph}: so a = 2|X|/N, ph = arg(i X).
void analyse(const float* cycle, Genome& out)
{
    std::vector<std::complex<double>> X((size_t)kCycle);
    double dc = 0.0;
    for (int i = 0; i < kCycle; ++i) dc += cycle[i];
    dc /= (double)kCycle;
    for (int i = 0; i < kCycle; ++i) X[(size_t)i] = std::complex<double>((double)cycle[i] - dc, 0.0);
    fft(X, false);
    out = Genome();
    for (int h = 1; h <= kHarmonics; ++h)
    {
        const std::complex<double> v = X[(size_t)h] * std::complex<double>(0.0, 1.0);
        const double a = 2.0 * std::abs(X[(size_t)h]) / (double)kCycle;
        out.amp[h] = std::isfinite(a) ? (float)a : 0.0f;
        out.ph[h] = out.amp[h] > 1e-9f ? (float)std::atan2(v.imag(), v.real()) : 0.0f;
    }
}

// X[h] = -i (a/2) e^{i ph}, X[N-h] = conj(X[h]); the unscaled inverse FFT then gives the real cycle.
void reconstruct(const Genome& g, float* cycle, int maxHarmonic)
{
    std::vector<std::complex<double>> X((size_t)kCycle, std::complex<double>(0.0, 0.0));
    const int top = std::min(std::min(maxHarmonic, kHarmonics), kCycle / 2 - 1);
    for (int h = 1; h <= top; ++h)
    {
        const double a = g.amp[h];
        if (!(a > 1e-9)) continue;
        const std::complex<double> v = std::polar(0.5 * a, (double)g.ph[h]) * std::complex<double>(0.0, -1.0);
        X[(size_t)h] = v;
        X[(size_t)(kCycle - h)] = std::conj(v);
    }
    fft(X, true);
    for (int i = 0; i < kCycle; ++i)
    {
        const double s = X[(size_t)i].real();
        cycle[i] = std::isfinite(s) ? (float)s : 0.0f;
    }
}

// ------------------------------------------------------------------------------------------ built-in parents

void builtinParent(int which, Genome& g)
{
    g = Genome();
    // Vowels: a saw's harmonics (nominal 110 Hz) shaped by three formant peaks
    auto vowel = [&](const float* F, const float* A, const float* B) {
        for (int h = 1; h <= kHarmonics; ++h)
        {
            const float f = 110.0f * (float)h;
            float k = 0.02f;
            for (int i = 0; i < 3; ++i) { const float x = (f - F[i]) / B[i]; k += A[i] * std::exp(-x * x); }
            g.amp[h] = k / (float)h * 2.0f;
            g.ph[h] = 0.0f;
        }
    };
    switch (which)
    {
        case PB_SAW: for (int h = 1; h <= kHarmonics; ++h) { g.amp[h] = 0.6f / (float)h; g.ph[h] = (h & 1) ? 0.0f : kPi; } break;
        case PB_SQUARE: for (int h = 1; h <= kHarmonics; h += 2) g.amp[h] = 0.8f / (float)h; break;
        case PB_TRIANGLE:
            for (int h = 1; h <= kHarmonics; h += 2) { g.amp[h] = 0.8f / (float)(h * h); g.ph[h] = ((h - 1) / 2) & 1 ? kPi : 0.0f; }
            break;
        case PB_VOWEL_A: { const float F[3] = {800, 1150, 2900}, A[3] = {1.0f, 0.5f, 0.025f}, B[3] = {110, 130, 200}; vowel(F, A, B); break; }
        case PB_VOWEL_O: { const float F[3] = {400, 750, 2400}, A[3] = {1.0f, 0.28f, 0.089f}, B[3] = {90, 110, 180}; vowel(F, A, B); break; }
        case PB_METAL:
        {
            // prime partials, falling slowly, with fixed pseudo-random phases: a hard, bell-like spectrum
            Rng r(0xBE11u);
            for (int h = 1; h <= kHarmonics; ++h)
            {
                bool prime = h > 1;
                for (int d = 2; d * d <= h && prime; ++d) if (h % d == 0) prime = false;
                if (h == 1) g.amp[h] = 0.5f;
                else if (prime) g.amp[h] = 0.5f / std::sqrt((float)h);
                g.ph[h] = r.range(-kPi, kPi);
            }
            break;
        }
        default: g.amp[1] = 1.0f; break;   // a sine
    }
}

// ------------------------------------------------------------------------------------------------ crossover

static void spectralEnvelope(const Genome& g, float* e)
{
    for (int h = 1; h <= kHarmonics; ++h)
    {
        const int w = std::max(1, (int)std::lround(h * 0.25));
        double s = 0.0; int n = 0;
        for (int k = std::max(1, h - w); k <= std::min(kHarmonics, h + w); ++k) { s += g.amp[k]; ++n; }
        e[h] = (float)(s / n);
    }
}

void crossover(const Genome& A, const Genome& B, int mode, float amount, int split, Rng& rng, Genome& c)
{
    const float am = clamp01(amount);
    split = std::max(1, split);
    std::vector<float> eA, eB;
    if (mode == XO_ENVELOPE)
    {
        eA.assign(kHarmonics + 1, 0.0f); eB.assign(kHarmonics + 1, 0.0f);
        spectralEnvelope(A, eA.data()); spectralEnvelope(B, eB.data());
    }
    Genome out;
    for (int h = 1; h <= kHarmonics; ++h)
    {
        const float a = A.amp[h], p = A.ph[h], b = B.amp[h], q = B.ph[h];
        float fromB = 0.0f;   // 0..1: how much of this gene comes from B
        switch (mode)
        {
            case XO_BLEND: fromB = am; break;                                              // spectral morph
            case XO_BANDS: fromB = h >= split ? am : 0.0f; break;                          // A below the split, B above
            case XO_ODDEVEN: fromB = (h % 2 == 0) ? am : 0.0f; break;                      // A's odd, B's even
            case XO_ALTERNATE: fromB = ((((h - 1) / std::max(1, split / 4)) % 2) != 0) ? am : 0.0f; break;
            case XO_RANDOM: fromB = rng.next() < am ? 1.0f : 0.0f; break;                  // gene by gene
            case XO_ENVELOPE:                                                              // A's detail, B's envelope
            {
                const float k = eA[h] > 1e-6f ? eB[h] / eA[h] : 0.0f;
                out.amp[h] = a * (1.0f - am + am * std::min(8.0f, k));
                out.ph[h] = p;
                continue;
            }
            case XO_PHASE: out.amp[h] = a; out.ph[h] = p + wrapPi(q - p) * am; continue;   // A's levels, B's phases
            case XO_DOMINANT: fromB = b > a ? am : 0.0f; break;                             // the louder gene wins
            default: break;
        }
        out.amp[h] = a + (b - a) * fromB;
        out.ph[h] = p + wrapPi(q - p) * fromB;
    }
    out.generation = 0;
    c = out;
}

// --------------------------------------------------------------------------------------------------- mutate

void sanitise(Genome& g, const Genome& anc, int lock)
{
    for (int h = 1; h <= kHarmonics; ++h)
    {
        if (!std::isfinite(g.amp[h]) || g.amp[h] < 0.0f) g.amp[h] = 0.0f;
        if (!std::isfinite(g.ph[h])) g.ph[h] = 0.0f;
        g.ph[h] = wrapPi(g.ph[h]);
    }
    lock = std::max(0, std::min(lock, kHarmonics));
    const double ea = anc.energy(), eg = g.energy();
    if (eg > 1e-12 && ea > 1e-12)
    {
        // scale the unlocked harmonics so the total energy matches the ancestor's (ceiling x4 in amplitude)
        double el = 0.0;
        for (int h = 1; h <= lock; ++h) el += (double)g.amp[h] * g.amp[h];
        const double target = std::max(1e-12, ea - el), have = std::max(1e-12, eg - el);
        const float k = (float)std::min(4.0, std::sqrt(target / have));
        for (int h = lock + 1; h <= kHarmonics; ++h) g.amp[h] *= k;
    }
}

int mutate(const Genome& cur, const Genome& anc, const MutateOptions& o, Rng& rng, Genome& n)
{
    n = cur;
    n.generation = cur.generation + 1;
    const float depth = std::max(0.0f, std::min(3.0f, o.depth));   // > 1 only with Mutations = Mid / Crazy
    float* A = n.amp;
    float* P = n.ph;
    const int type = o.type == MU_MIXED ? 1 + rng.below(kNumMutations - 1) : std::max(1, std::min(o.type, kNumMutations - 1));
    float peak = 1e-6f;
    for (int h = 1; h <= kHarmonics; ++h) peak = std::max(peak, A[h]);
    std::vector<float> src;
    switch (type)
    {
        case MU_DRIFT:   // every harmonic's level wanders, up to +-9 dB per generation at full depth (v0.2), and missing ones grow back
            for (int h = 1; h <= kHarmonics; ++h)
                A[h] = std::max(0.0f, A[h] * std::pow(2.0f, depth * rng.range(-1.5f, 1.5f)) + depth * peak * 0.04f * rng.next() / (float)h);
            break;
        case MU_SHIFT:   // a band of harmonics moves up or down by one
        {
            const int lo = 1 + rng.below(24), hi = std::min(kHarmonics, lo + 4 + rng.below((int)std::lround(8 + depth * 60)));
            const int dir = rng.next() < 0.5f ? -1 : 1;
            const float mix = 0.3f + 0.7f * depth;
            src.assign(A, A + kHarmonics + 1);
            for (int h = lo; h <= hi; ++h) { const int s = h - dir; if (s >= 1 && s <= kHarmonics) A[h] = src[(size_t)h] * (1.0f - mix) + src[(size_t)s] * mix; }
            break;
        }
        case MU_THIN:    // some harmonics die
            for (int h = 2; h <= kHarmonics; ++h) if (rng.next() < depth * 0.4f) A[h] *= rng.range(0.0f, 0.12f);
            break;
        case MU_CLONE:   // a strong harmonic copies itself to its octave, fifth-above and neighbours
        {
            int best = 1;
            for (int h = 2; h <= 32; ++h) if (A[h] * rng.range(0.5f, 1.5f) > A[best]) best = h;
            const int t[4] = {best * 2, best * 3, best + 1, best - 1};
            for (int k = 0; k < 4; ++k) if (t[k] >= 2 && t[k] <= kHarmonics) A[t[k]] = std::max(A[t[k]], A[best] * depth * rng.range(0.3f, 0.8f));
            break;
        }
        case MU_ODDEVEN: // tip the balance between odd (hollow) and even (bright) harmonics
        {
            const float k = rng.next() < 0.5f ? -1.0f : 1.0f;
            for (int h = 2; h <= kHarmonics; ++h) A[h] *= std::pow(2.0f, k * ((h % 2) ? 1.0f : -1.0f) * depth * 1.5f);
            break;
        }
        case MU_STRETCH: // squeeze or spread the spectrum, redistributed onto harmonic bins so the pitch stays put
        {
            const float s = 1.0f + depth * rng.range(-0.25f, 0.25f);
            src.assign(A, A + kHarmonics + 1);
            std::fill(A + 1, A + kHarmonics + 1, 0.0f);
            for (int h = 1; h <= kHarmonics; ++h)
            {
                const float t = h == 1 ? 1.0f : 1.0f + (float)(h - 1) * s;
                const int i = (int)std::floor(t);
                const float f = t - (float)i;
                if (i >= 1 && i <= kHarmonics) A[i] += src[(size_t)h] * (1.0f - f);
                if (i + 1 >= 1 && i + 1 <= kHarmonics) A[i + 1] += src[(size_t)h] * f;
            }
            break;
        }
        case MU_FORMANT: // (v0.2, replaces Phase) a resonant vowel-like peak appears or moves; phases shift a little with it
        {
            const float c = 2.0f + rng.range(0.0f, 22.0f), bw = 1.5f + rng.range(0.0f, 3.0f), g = depth * rng.range(1.5f, 4.0f);
            for (int h = 2; h <= kHarmonics; ++h)
            {
                const float x = ((float)h - c) / bw;
                A[h] *= 1.0f + g * std::exp(-x * x);
                P[h] += depth * 0.3f * rng.range(-1.0f, 1.0f);
            }
            break;
        }
        case MU_CORRUPT: // a few harmonics spike, the rest drop to quantised steps
        {
            const int steps = std::max(2, (int)std::lround(10.0f - depth * 8.0f));
            for (int h = 2; h <= kHarmonics; ++h)
            {
                if (rng.next() < depth * 0.2f) A[h] = peak * rng.range(0.2f, 0.8f) / std::sqrt((float)h);
                A[h] = std::round(A[h] / peak * (float)steps) / (float)steps * peak;
            }
            break;
        }
        case MU_INVERT:  // spectral inversion: a band's levels are mirrored end to end
        {
            const int lo = 2 + rng.below(16), hi = std::min(kHarmonics, lo + 6 + rng.below((int)std::lround(6 + depth * 40)));
            src.assign(A, A + kHarmonics + 1);
            const float mix = 0.25f + 0.75f * depth;
            for (int h = lo; h <= hi; ++h) A[h] = src[(size_t)h] * (1.0f - mix) + src[(size_t)(lo + hi - h)] * mix;
            break;
        }
        default:         // MU_CLUSTER: energy gathers round a moving centre (a formant-like bump)
        {
            const float c = rng.range(2.0f, 48.0f), w = 2.0f + (1.0f - depth) * 24.0f;
            for (int h = 2; h <= kHarmonics; ++h)
            {
                const float x = ((float)h - c) / w;
                A[h] *= (1.0f - depth) + depth * (0.15f + 1.6f * std::exp(-x * x));
            }
            break;
        }
    }
    // WILD moves (Mutations = Mid sometimes, Crazy often): big jumps you can't miss
    if (o.wild > 0.0f && rng.next() < o.wild)
    {
        const int w = rng.below(5);
        if (w == 0)        // octave leap: the odd harmonics fall away (it jumps up an octave), or come back
        {
            const bool up = A[1] > A[2] * 0.3f;
            for (int h = 1; h <= kHarmonics; h += 2) A[h] *= up ? 0.05f : 8.0f;
        }
        else if (w == 1)   // hollow: every Nth harmonic removed (nasal, comb-like)
        {
            const int k = 2 + rng.below(4), off = rng.below(k);
            for (int h = 2; h <= kHarmonics; ++h) if (h % k == off) A[h] *= 0.02f;
        }
        else if (w == 2)   // tilt: very bright or very dark
        {
            const float t = rng.next() < 0.5f ? -1.2f : 1.2f;
            for (int h = 2; h <= kHarmonics; ++h) A[h] *= std::pow((float)h, t * 0.5f);
        }
        else if (w == 3)   // scream: one mid harmonic shoots up
        {
            const int h0 = 3 + rng.below(14);
            A[h0] = peak * rng.range(1.0f, 2.5f);
            if (h0 + 1 <= kHarmonics) A[h0 + 1] = peak * 0.6f;
        }
        else               // scramble: a band's levels are shuffled
        {
            const int lo = 2 + rng.below(6), hi = std::min(kHarmonics, lo + 6 + rng.below(18));
            for (int h = hi; h > lo; --h) { const int j = lo + rng.below(h - lo + 1); std::swap(A[h], A[j]); P[h] += rng.range(-3.0f, 3.0f); }
        }
    }
    // Stability: pull every gene back towards the ancestor (gentler since v0.2, so it can wander far enough to hear)
    const float st = clamp01(o.stability) * 0.3f;
    for (int h = 1; h <= kHarmonics; ++h) { A[h] += (anc.amp[h] - A[h]) * st; P[h] += wrapPi(anc.ph[h] - P[h]) * st; }
    // Bass protection: locked harmonics are exactly the ancestor's
    const int lock = std::max(0, std::min(o.lock, kHarmonics));
    for (int h = 1; h <= lock; ++h) { A[h] = anc.amp[h]; P[h] = anc.ph[h]; }
    sanitise(n, anc, lock);
    return type;
}

// -------------------------------------------------------------------------------------------------- organism

void Organism::pushHistory()
{
    hist_.push_back(cur_);
    if ((int)hist_.size() > kHistory) hist_.erase(hist_.begin());
    hpos_ = (int)hist_.size() - 1;
}

void Organism::setAncestor(const Genome& g, bool keepEvolution)
{
    anc_ = g;
    anc_.generation = 0;
    if (!keepEvolution) reset();
}

void Organism::reset()
{
    rng_ = Rng(seed_);
    cur_ = anc_;
    cur_.generation = 0;
    hist_.clear();
    hist_.reserve(kHistory + 1);
    pushHistory();
    lastDist_ = 0.0f;
    lastType_ = 0;
}

int Organism::step(const MutateOptions& o)
{
    if (hpos_ < (int)hist_.size() - 1)
    {
        ++hpos_;
        lastDist_ = Genome::distance(cur_, hist_[(size_t)hpos_]);
        cur_ = hist_[(size_t)hpos_];
        return lastType_;
    }
    Genome next;
    lastType_ = mutate(cur_, anc_, o, rng_, next);
    lastDist_ = Genome::distance(cur_, next);
    cur_ = next;
    pushHistory();
    return lastType_;
}

bool Organism::back()
{
    if (hpos_ <= 0) return false;
    --hpos_;
    lastDist_ = Genome::distance(cur_, hist_[(size_t)hpos_]);
    cur_ = hist_[(size_t)hpos_];
    return true;
}

void Organism::restore(const Genome& ancestor, const Genome& current, uint32_t rngState)
{
    anc_ = ancestor;
    cur_ = current;
    rng_.s = rngState ? rngState : 1u;
    hist_.clear();
    hist_.reserve(kHistory + 1);
    pushHistory();
    lastDist_ = 0.0f;
}

} // namespace gen
} // namespace helix
