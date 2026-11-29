// MUTATOR X swarm mutator: see Swarm.h. Line-for-line with MUTATOR swarm.js v0.1.
#include "helix/Swarm.h"
#include <algorithm>
#include <cmath>

namespace helix {
namespace swarm {

static const float kBell[8] = {1.0f, 2.756f, 5.404f, 8.933f, 1.414f, 3.17f, 4.16f, 6.8f};

Genes Swarm::zero()
{
    Genes g;
    for (int k = 0; k < kMaxVoices; ++k) { g.o[k] = 0; g.h[k] = 1; g.w[k] = 0; g.l[k] = 1; g.p[k] = 0; g.s[k] = (int8_t)((k + 1) % 8); }
    return g;
}

void Swarm::reset()
{
    rng_ = gen::Rng(seed_ * 977u + 5u);
    s_ = State{};
    s_.g = zero();
    for (int k = 1; k < kMaxVoices; ++k)
    {
        const float sgn = (k & 1) ? 1.0f : -1.0f;
        s_.g.o[k] = sgn * std::ceil((float)k / 2.0f) / 4.0f;
        s_.g.p[k] = sgn * std::min(1.0f, (float)k / 4.0f);
        s_.g.h[k] = (float)(k + 1);
        s_.g.l[k] = 1.0f - (float)k * 0.06f;
    }
    hist_.clear();
    hist_.reserve(64);
    push();
}

void Swarm::push()
{
    hist_.push_back(s_);
    if (hist_.size() > 64) hist_.erase(hist_.begin());
    hpos_ = (int)hist_.size() - 1;
}

int Swarm::step(const Options& o)
{
    if (hpos_ < (int)hist_.size() - 1) { ++hpos_; s_ = hist_[(size_t)hpos_]; return s_.lastStyle; }
    gen::Rng& r = rng_;
    const int st = o.style == ST_MIXED ? 1 + r.below(kNumStyles - 1) : std::max(1, std::min(o.style, kNumStyles - 1));
    const float v = o.var;
    const Genes b = s_.g;
    Genes g = zero();
    g.style = st;
    auto nv = [v](float x, float a) { return x + (a - x) * (0.25f + 0.75f * v); };   // Variation: how far from the last
    for (int k = 0; k < kMaxVoices; ++k)
    {
        const float sgn = r.next() < 0.5f ? -1.0f : 1.0f;
        float off = 0, h = 1, l = 0.55f + 0.45f * r.next(), w = r.range(-1, 1), p = r.range(-1, 1);
        int s = (k + 1) % 8;
        switch (st)
        {
            case ST_CLUSTER:  off = sgn * r.range(0.05f, 1.0f); break;
            case ST_CHORD:    off = sgn * (float)(1 + r.below(4)) / 4.0f; break;
            case ST_HARMONIC: h = (float)(1 + r.below(8)); off = 0; break;
            case ST_BELL:     h = kBell[r.below(8)]; off = 0; w = r.range(-1.0f, -0.3f); break;
            case ST_CHAOS:    off = sgn * r.next(); s = r.below(8); l = 0.4f + 0.6f * r.next(); break;
            default:          { const float c[3] = {0.0f, 0.5f, 1.0f}; off = sgn * c[r.below(3)]; l = k ? 0.35f + 0.4f * r.next() : 1.0f; w = r.range(-0.6f, 0.4f); break; }
        }
        if (k == 0) { off = 0; h = 1; l = 1; }
        g.o[k] = nv(b.o[k], off);
        g.h[k] = (st == ST_HARMONIC || st == ST_BELL) ? h : nv(b.h[k], h);
        g.w[k] = nv(b.w[k], w);
        g.l[k] = nv(b.l[k], l);
        g.p[k] = nv(b.p[k], p);
        g.s[k] = (int8_t)s;
    }
    // WILD (Mutations Mid / Crazy): routing scrambled, voices thrown wider
    if (o.wild > 0.0f && r.next() < o.wild * 0.6f)
        for (int k = 1; k < kMaxVoices; ++k) { g.s[k] = (int8_t)r.below(8); g.o[k] = std::max(-1.0f, std::min(1.0f, g.o[k] * 1.6f)); }
    s_.g = g;
    s_.lastStyle = st;
    ++s_.gen;
    push();
    return st;
}

bool Swarm::back()
{
    if (hpos_ <= 0) return false;
    --hpos_;
    s_ = hist_[(size_t)hpos_];
    return true;
}

Voices Swarm::voices(const Knobs& k) const
{
    static const int sc1[] = {0, 2, 4, 5, 7, 9, 11}, sc2[] = {0, 2, 3, 5, 7, 8, 10}, sc3[] = {0, 3, 5, 7, 10}, sc4[] = {0, 7};
    const int* scl = nullptr; int nsc = 0;
    switch (k.scale) { case SC_MAJOR: scl = sc1; nsc = 7; break; case SC_MINOR: scl = sc2; nsc = 7; break; case SC_PENTA: scl = sc3; nsc = 5; break; case SC_OCT5: scl = sc4; nsc = 2; break; default: break; }
    const Genes& g = s_.g;
    const int st = g.style, n = std::max(1, std::min(kMaxVoices, k.voices));
    const float sp = (k.span - 0.5f) * 2.0f, as = std::fabs(sp);
    Voices v;
    for (int i = 0; i < kMaxVoices; ++i)
    {
        if (i >= n) { v.ratio[i] = 1; v.level[i] = 0; v.src[i] = 0; continue; }
        float ratio;
        if (st == ST_HARMONIC || st == ST_BELL) ratio = 1.0f + (g.h[i] - 1.0f) * as * (sp < 0 && st == ST_HARMONIC ? 0.5f : 1.0f);
        else
        {
            float semi = g.o[i] * 12.0f * as * (sp < 0 ? -1.0f : 1.0f);
            if (st == ST_DRONE)
                semi = std::round(g.o[i] * 2.0f) * (sp < 0 ? -12.0f : 12.0f) * std::min(1.0f, as * 1.5f) / 2.0f + (g.o[i] > 0.7f ? 7.0f * as : 0.0f);
            if (scl && i)
            {
                const float oc = std::floor(semi / 12.0f), rr = semi - oc * 12.0f;
                float best = (float)scl[0], bd = 99.0f;
                for (int j = 0; j <= nsc; ++j) { const float d = j < nsc ? (float)scl[j] : 12.0f; if (std::fabs(d - rr) < bd) { bd = std::fabs(d - rr); best = d; } }
                semi = oc * 12.0f + best;
            }
            ratio = std::pow(2.0f, semi / 12.0f);
        }
        v.ratio[i] = ratio;
        v.level[i] = std::max(0.0f, std::min(1.0f, g.l[i]));
        v.pan[i] = std::max(-1.0f, std::min(1.0f, g.p[i] * (0.15f + 0.85f * std::max(0.0f, sp))));
        v.wave[i] = std::max(0.0f, std::min(1.0f, k.wave + g.w[i] * 0.35f));
        v.src[i] = (int8_t)(((g.s[i] % n) + n) % n);
    }
    return v;
}

} // namespace swarm
} // namespace helix
