// MUTATOR X virus mutator: see Virus.h. Line-for-line with MUTATOR virus.js (the v2 case) and engine.js vsUpdate.
#include "helix/Virus.h"
#include <algorithm>
#include <cmath>

namespace helix {
namespace virus {

static constexpr float kTau = 6.283185307f;

// ------------------------------------------------------------------------------------------------ cases

void Virus::reset()
{
    rng_ = gen::Rng(seed_ * 1543u + 7u);
    s_ = State{};
    hist_.clear();
    hist_.reserve(64);
    push();
}

void Virus::push()
{
    hist_.push_back(s_);
    if (hist_.size() > 64) hist_.erase(hist_.begin());
    hpos_ = (int)hist_.size() - 1;
}

void Virus::step(int mode, float variation, float wild)
{
    if (hpos_ < (int)hist_.size() - 1) { ++hpos_; s_ = hist_[(size_t)hpos_]; return; }
    const float vv = std::min(1.0f, std::max(0.0f, variation) + wild * 0.3f);
    for (int k = 0; k < 11; ++k)
        s_.cs.c[k] = std::max(0.02f, std::min(0.98f, 0.5f + (rng_.next() - 0.5f) * vv));
    s_.mode = mode;
    ++s_.gen;
    push();
}

bool Virus::back()
{
    if (hpos_ <= 0) return false;
    --hpos_;
    s_ = hist_[(size_t)hpos_];
    return true;
}

// -------------------------------------------------------------------------------------------- infection

static inline float gs(float x, float c, float w) { const float d = (x - c) / w; return std::exp(-d * d); }

void Infection::builtinDna(int dna, float* D)
{
    static const float FIB[] = {0, 1, 0, .45f, 0, .2f, 0, 0, .6f, 0, 0, 0, 0, .45f, 0, 0, 0, 0, 0, 0, 0, .32f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, .22f};
    for (int h = 0; h <= kH + 1; ++h) D[h] = 0.0f;
    for (int h = 1; h <= kH; ++h)
    {
        const float lh = std::log2((float)h), fh = (float)h;
        switch (dna)
        {
            case DNA_HOLLOW: D[h] = (h & 1) ? 1.0f / fh : 0.03f / fh; break;                                   // odd harmonics
            case DNA_BELL:   D[h] = (h < (int)(sizeof(FIB) / sizeof(FIB[0])) ? FIB[h] : (h == 55 ? 0.12f : 0.0f)) + 0.06f / fh; break;   // Fibonacci
            case DNA_VOCAL:  D[h] = std::pow(fh, -0.8f) * (0.25f + 2.0f * gs(lh, 1.7f, 0.38f) + 1.3f * gs(lh, 3.4f, 0.42f)); break;   // two formants
            case DNA_GLASS:  D[h] = h < 4 ? 0.25f / fh : 0.9f * gs(lh, 3.6f, 0.55f) * std::pow(fh, -0.2f); break;   // high, weak body
            case DNA_GROWL:  D[h] = std::pow(fh, -0.7f) * ((h & 1) ? 1.0f : 1.7f) * (0.3f + 1.6f * gs(lh, 2.5f, 1.1f)); break;   // even-heavy mids
            default: break;
        }
    }
}

Infection::Infection()
{
    for (int h = 1; h <= kH; ++h) lh_[h] = std::log2((float)h);
    reset();
}

void Infection::reset()
{
    for (float* a : {dm_, dust_, dtg_, prev_, cur_, cph_}) std::fill(a, a + kH + 2, 0.0f);
    g_ = 1.0f; nt_ = 0.0f; pu_ = 0.0f; dk_ = 0.0f; rs_ = 4242; fresh_ = true;
    cl_[0] = 0; cl_[1] = 0.25f; cl_[2] = 0.5f; cl_[3] = 0.75f;
    Case c;
    noteOn(c);
}

void Infection::noteOn(const Case& C)
{
    nt_ = 0.0f;
    cl_[0] = 0; cl_[1] = 0.25f; cl_[2] = 0.5f; cl_[3] = 0.75f;
    pu_ = 0.0f;
    std::fill(dm_, dm_ + kH + 2, 0.0f);
    std::fill(dust_, dust_ + kH + 2, 0.0f);
    dk_ = 0.0f;
    uint32_t rs = (uint32_t)((int)std::floor((C.c[10] > 0 ? C.c[10] : 0.5f) * 99991.0f) + 7);
    for (int h = 1; h <= kH; ++h)
    {
        rs = rs * 1664525u + 1013904223u;
        rnd_[h] = (0.15f + 0.85f * (float)rs / 4294967296.0f) / std::pow((float)h, 0.6f);
    }
    rs_ = rs;
}

void Infection::update(const float* hostA, const float* hostP, const float* virA, const float* virP, float vI,
                       const Case& Cs, const Settings& d, float dt, float* outA, float* outP, float* sa)
{
    const int mode = std::max(0, std::min(kNumModes - 1, d.mode));
    const float* C = Cs.c;
    float* A = A_;
    float P[kH + 2], B[kH + 2], Q[kH + 2];
    for (int h = 0; h <= kH + 1; ++h) { A[h] = h >= 1 && h <= kH ? hostA[h] : 0.0f; P[h] = h >= 1 && h <= kH ? hostP[h] : 0.0f;
                                       B[h] = h >= 1 && h <= kH ? virA[h] : 0.0f; Q[h] = h >= 1 && h <= kH ? virP[h] : 0.0f; }
    nt_ += dt;
    auto vr = [&](int k) { return C[k] > 0.001f ? (C[k] - 0.5f) * 2.0f : 0.0f; };   // this case's variation -1..1
    const float mot = d.motion, res = d.res, wid = d.width, prot = d.protect, smo = d.smooth, damp = d.damp, spr = d.spread, coh = d.coherence;
    for (int j = 0; j < 4; ++j) { cl_[j] += dt * (0.04f + mot * mot * 3.5f) * (1.0f + 0.37f * j) * (1.0f + 0.3f * vr(6)); cl_[j] -= std::floor(cl_[j]); }
    float EA = 0.0f, Amax = 1e-6f;
    for (int h = 1; h <= kH; ++h) { EA += A[h] * A[h]; Amax = std::max(Amax, A[h]); }
    // VIRUS DNA, scaled to the host's energy
    {
        float EB = 0.0f;
        for (int h = 1; h <= kH; ++h) EB += B[h] * B[h];
        const float k = EB > 1e-9f ? std::sqrt(EA / EB) : 0.0f;
        for (int h = 1; h <= kH; ++h) B[h] *= k;
    }
    // a harmonic the host doesn't have has no real phase: take the virus's, or 0
    {
        float Bm = 1e-9f;
        for (int h = 1; h <= kH; ++h) Bm = std::max(Bm, B[h]);
        for (int h = 1; h <= kH; ++h) { if (B[h] < Bm * 1e-3f) Q[h] = 0.0f; if (A[h] < Amax * 1e-3f) P[h] = Q[h]; }
    }
    // MEMORY (feedback of the last result, after the phases are settled)
    {
        const float fb = std::min(0.85f, d.memory * 0.85f);
        if (fb > 0.002f && !fresh_)
        {
            for (int h = 1; h <= kH; ++h) A[h] += (prev_[h] - A[h]) * fb;
            Amax = 1e-6f;
            for (int h = 1; h <= kH; ++h) Amax = std::max(Amax, A[h]);
        }
    }
    // CLUSTERS: 3 resonant regions, positions in octaves above the fundamental (0..6)
    float pulse = 1.0f, shift = 0.0f;
    if (mode == MD_PULSE)
    {
        static const float DIV[6] = {1, 2, 3, 4, 6, 8};
        const float rate = d.bpm / 60.0f * DIV[std::min(5, (int)std::floor(mot * 6.0f))];
        pu_ += rate * dt;
        const float ph = pu_ - std::floor(pu_);
        const int st = (int)std::floor(pu_) & 3;
        const float e = std::sin(3.141592654f * std::min(1.0f, ph / 0.7f));
        pulse = 0.12f + 0.88f * e * e;
        static const float PAT[4] = {0.0f, 0.9f, -0.5f, 1.4f};
        shift = PAT[(st + (int)std::floor((C[9] > 0 ? C[9] : 0.5f) * 4.0f)) & 3] * (0.6f + 0.4f * std::fabs(vr(9)));
    }
    const float bloom = std::min(1.0f, nt_ / (0.3f + d.incubation * 2.0f));
    if (mode == MD_ADAPTIVE) shift = bloom * 1.3f;   // ADAPTIVE: blooms upwards while the key is held
    const float sig = (0.12f + wid * 1.1f) * (1.0f - res * 0.45f), kd = 1.0f / (2.0f * sig * sig);
    const float cw[3] = {1.0f, 0.7f, 0.5f};
    for (int j = 0; j < 3; ++j)
    {
        const float mv = (mode == MD_PULSE || mode == MD_FORMANT) ? 0.0f : mot * 1.1f * std::sin(kTau * cl_[j]);
        cc_[j] = std::max(0.0f, std::min(6.2f, 0.6f + d.pos * 4.6f + (float)(j - 1) * 0.95f + vr(j) * 0.7f + mv + shift));
    }
    // INFECTION MASK
    static const float FO[12] = {.35f, .3f, 0, 0, 0, .2f, .4f, 0, .3f, .2f, 0, .3f};
    float* M = M_; float* G = G_;
    for (int h = 1; h <= kH; ++h)
    {
        const float lh = lh_[h];
        float gg = 0.0f, dmn = 9.0f;
        for (int j = 0; j < 3; ++j) { const float e = lh - cc_[j]; gg += cw[j] * std::exp(-e * e * kd); dmn = std::min(dmn, std::fabs(e)); }
        G[h] = std::min(1.5f, gg);
        dist_[h] = dmn;
        const float rd = std::exp(-((lh - 3.6f) / 1.55f) * ((lh - 3.6f) / 1.55f));
        const float R = h == 1 ? std::max(0.0f, 1.0f - prot * 2.5f) : 1.0f + (rd - 1.0f) * prot;
        const float pr = std::max(0.0f, std::min(1.0f, vI * (1.0f + 3.0f * spr) - dmn * 0.5f * spr)), pg = pr * pr * (3.0f - 2.0f * pr);
        M[h] = pg * R * (1.0f + (std::min(1.0f, gg) - 1.0f) * FO[mode]) * pulse;
    }
    M[kH + 1] = M[kH];
    if (mode == MD_DORMANT)   // each harmonic catches it slowly, the far ones last
        for (int h = 1; h <= kH; ++h) { const float tau = (0.8f + d.incubation * 3.0f) * (1.0f + 4.0f * dist_[h]); dm_[h] += (M[h] - dm_[h]) * std::min(1.0f, dt / tau); M[h] = dm_[h]; }
    if (mode == MD_ADAPTIVE)
    {
        const float kf = std::max(0.4f, std::min(1.3f, std::sqrt(130.0f / std::max(20.0f, d.noteHz))));
        for (int h = 1; h <= kH; ++h) M[h] *= std::min(1.0f, bloom * kf);
    }
    for (int pass = 0, np = 1 + (int)std::lround(smo * 5.0f); pass < np; ++pass)   // SPECTRAL SMOOTH
    {
        float pv = M[1];
        for (int h = 2; h < kH; ++h) { const float cu = M[h]; M[h] = 0.25f * pv + 0.5f * cu + 0.25f * M[h + 1]; pv = cu; }
    }
    // MODES: what the infection turns each harmonic into
    const float kres = 0.1f + 0.3f * (1.0f - res), gres = 1.0f + res * 4.0f;
    if (mode == MD_PARASITIC)   // spectral envelopes
    {
        for (int h = 1; h <= kH; ++h) { ea_[h] = A[h]; eb_[h] = B[h]; }
        ea_[kH + 1] = ea_[kH]; eb_[kH + 1] = eb_[kH];
        for (int p = 0; p < 6; ++p)
        {
            float pa = ea_[1], pb = eb_[1];
            for (int h = 2; h < kH; ++h) { const float ca = ea_[h], cb = eb_[h]; ea_[h] = 0.25f * pa + 0.5f * ca + 0.25f * ea_[h + 1]; eb_[h] = 0.25f * pb + 0.5f * cb + 0.25f * eb_[h + 1]; pa = ca; pb = cb; }
        }
    }
    if (mode == MD_AGGRESSIVE)   // host x virus spectral convolution, harmonic and energy-matched
    {
        float EY = 0.0f;
        for (int h = 1; h <= kH; ++h)
        {
            float y = 0.0f;
            for (int a = 1, n = std::min(h - 1, 32); a <= n; ++a) y += A[a] * B[h - a];
            for (int a = 1, n = std::min(kH - h, 32); a <= n; ++a) y += A[a] * B[a + h] + B[a] * A[a + h];
            tmp_[h] = y; EY += y * y;
        }
        const float k = EY > 1e-12f ? std::sqrt(EA / EY) : 0.0f;
        for (int h = 1; h <= kH; ++h) tmp_[h] *= k;
    }
    if (mode == MD_DECAYING)
    {
        dk_ += dt;
        if (dk_ > 0.09f) { dk_ = 0.0f; for (int h = 1; h <= kH; ++h) { rs_ = rs_ * 1664525u + 1013904223u; dtg_[h] = (float)rs_ / 4294967296.0f; } }
        for (int h = 1; h <= kH; ++h) dust_[h] += (dtg_[h] - dust_[h]) * 0.12f;
    }
    float F0 = 0, F1 = 0, F2 = 0, bw = 0.1f;
    if (mode == MD_FORMANT)   // vowel formants at fixed frequencies (A E I O U), Position picks the vowel
    {
        static const float VW[5][3] = {{800, 1150, 2900}, {400, 1600, 2700}, {300, 2300, 3000}, {450, 800, 2830}, {325, 700, 2530}};
        float v = d.pos * 4.0f + vr(8) * 1.2f + mot * 1.5f * std::sin(kTau * cl_[0]);
        v = std::max(0.0f, std::min(4.0f, v));
        const int i = std::min(3, (int)std::floor(v));
        const float f = v - (float)i;
        auto L = [f](float a, float b) { return std::exp(std::log(a) + (std::log(b) - std::log(a)) * f); };
        F0 = L(VW[i][0], VW[i + 1][0]); F1 = L(VW[i][1], VW[i + 1][1]); F2 = L(VW[i][2], VW[i + 1][2]);
        bw = 0.07f + wid * 0.4f;
    }
    float* X = X_; float* XP = XP_;
    for (int h = 1; h <= kH; ++h)
    {
        const float a = A[h], b = B[h], lh = lh_[h];
        float x = a;
        XP[h] = P[h];
        switch (mode)
        {
            case MD_SYMBIOTIC: case MD_DORMANT: { const float s1 = std::sqrt(a), s2 = std::sqrt(b), q = s1 + (s2 - s1) * 0.9f; x = q * q; break; }
            case MD_PARASITIC:
            {
                const float w = lh + 0.9f * std::sin(kTau * cl_[0]) * (0.4f + mot);
                const float hw = std::max(1.0f, std::min((float)kH, std::pow(2.0f, w)));
                const int i = (int)std::floor(hw); const float f = hw - (float)i;
                const float e = eb_[i] + (eb_[std::min(kH, i + 1)] - eb_[i]) * f;
                x = a * std::pow((e + 1e-4f) / (ea_[h] + 1e-4f), 1.4f) + 0.2f * b;
                break;
            }
            case MD_FORMANT:
            {
                const float fh = (float)h * d.noteHz;
                auto z = [&](float F, float k) { const float o = std::log2(fh / F) / bw; return k * std::exp(-0.5f * o * o); };
                x = (a * 0.75f + b * 0.25f) * (0.08f + 0.22f * (1.0f - res) + (1.0f + res * 2.5f) * (z(F0, 1.0f) + z(F1, 0.7f) + z(F2, 0.35f)));
                break;
            }
            case MD_RESONANT: case MD_PULSE: x = (a * 0.75f + b * 0.25f) * (kres + gres * G[h]); break;
            case MD_SUBHARMONIC: x = a + (b - a) * 0.3f; break;
            case MD_MAGNETIC:
            {
                float w = lh;
                for (int j = 0; j < 3; ++j) { const float e = cc_[j] - lh; w += (0.5f + res * 0.5f) * e * std::exp(-e * e * kd * 0.5f) * cw[j]; }
                const float hw = std::max(1.0f, std::min((float)kH, std::pow(2.0f, w)));
                const int i = (int)std::floor(hw); const float f = hw - (float)i;
                const float ai = A[i] + (A[std::min(kH, i + 1)] - A[i]) * f;
                x = (ai * 0.8f + b * 0.2f) * (1.0f + res * 1.5f * G[h]);
                break;
            }
            case MD_PHASE:
            {
                const float th = 2.4f * std::sin(kTau * cl_[0] + (float)h * (0.2f + wid * 0.8f) + vr(10) * 3.0f);
                x = a * (1.0f + 0.6f * std::cos(th + kTau * cl_[1]));
                XP[h] = P[h] + th;
                break;
            }
            case MD_ADAPTIVE: x = (a * 0.6f + b * 0.4f) * (0.3f + (1.0f + res * 3.0f) * G[h]); break;
            case MD_DECAYING: x = a * std::exp(-(0.3f + mot * 5.0f) * nt_ * std::pow((float)h, 0.75f) / 6.0f) * (1.0f - 0.4f * dust_[h]); break;
            case MD_AGGRESSIVE:
            {
                const int kk = 2 + (int)std::floor(std::min(2.99f, d.pos * 3.0f + vr(8)));
                x = (a + (tmp_[h] - a) * 0.9f) * (0.35f + res * 2.2f * G[h]) * (h % kk == 0 ? 1.7f : 0.5f);
                break;
            }
            default: break;
        }
        X[h] = x;
    }
    // DAMPING, per-harmonic limits, blend by the mask (and Mix), phases, smoothing in time
    const float kt = fresh_ ? 1.0f : 1.0f - 0.85f * smo;
    const float mix = std::max(0.0f, std::min(1.0f, d.mix));
    for (int h = 1; h <= kH; ++h)
    {
        float x = X[h] * std::exp(-damp * 2.6f * std::max(0.0f, lh_[h] - 2.3f) / 3.7f);
        const float Lm = 3.0f * A[h] + 0.35f * Amax / std::pow((float)h, 1.0f + damp);   // at most 3x what the host has
        if (x > Lm) x = Lm;
        if (!(x >= 0.0f)) x = 0.0f;
        const float m = std::min(1.0f, M[h]) * mix;
        const float o = A[h] + (x - A[h]) * m;
        float dp = XP[h] - P[h];
        dp -= kTau * std::round(dp / kTau);
        cur_[h] += (o - cur_[h]) * kt;
        cph_[h] = P[h] + dp * m * (1.0f - coh * 0.95f);
    }
    // level-match to the host
    float Eh = 0.0f, Eo = 0.0f;
    for (int h = 1; h <= kH; ++h) { Eh += A[h] * A[h]; Eo += cur_[h] * cur_[h]; }
    for (int k = 0; k < 17; ++k) sa[k] = 0.0f;
    if (mode == MD_SUBHARMONIC)   // half-harmonics: a true octave-down architecture
    {
        const float am = std::min(1.0f, vI * 1.5f * mix);
        sa[1] = am * 0.75f * A[1];
        for (int k = 3; k <= 15; k += 2) { const int j = (k - 1) >> 1; sa[k] = am * 0.55f * std::sqrt(A[j] * A[j + 1]) / (1.0f + (float)(k - 1) * 0.15f); }
        for (int k = 1; k <= 15; k += 2) Eo += sa[k] * sa[k];
    }
    float gt = Eo > 1e-12f ? std::sqrt(Eh / Eo) : 1.0f;
    if (mode == MD_DECAYING) gt = std::pow(gt, 0.25f);
    gt = std::max(0.35f, std::min(2.5f, gt));
    g_ += (gt - g_) * (fresh_ ? 1.0f : 0.3f);
    for (int h = 1; h <= kH; ++h) { outA[h] = cur_[h] * g_; outP[h] = cph_[h]; prev_[h] = cur_[h]; }
    outA[0] = outP[0] = 0.0f;
    for (int k = 0; k < 17; ++k) sa[k] *= g_;
    fresh_ = false;
}

} // namespace virus
} // namespace helix
