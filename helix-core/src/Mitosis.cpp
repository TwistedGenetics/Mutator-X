// MUTATOR X mitosis mutator: see Mitosis.h. Line-for-line with MUTATOR mitosis.js v0.1.
#include "helix/Mitosis.h"
#include <algorithm>
#include <cmath>

namespace helix {
namespace mitosis {

static inline float clamp1(float x) { return std::max(-1.0f, std::min(1.0f, x)); }

void Cells::reset()
{
    rng_ = gen::Rng(seed_ * 977u + 3u);
    s_ = State{};
    lastStyle_ = 0;
    hist_.clear();
    hist_.reserve(64);
    push();
}

void Cells::push()
{
    hist_.push_back(s_);
    if (hist_.size() > 64) hist_.erase(hist_.begin());
    hpos_ = (int)hist_.size() - 1;
}

// split cell k into k and k+n: the new one starts beside its parent
void Cells::divide(float spread, float width)
{
    gen::Rng& r = rng_;
    const int n = s_.n;
    for (int k = 0; k < n && n + k < kMaxCells; ++k)
    {
        const float d = spread * r.range(0.15f, 0.5f), w = width * r.range(0.2f, 0.6f);
        s_.det[n + k] = s_.det[k] + d;
        s_.det[k] -= d * 0.5f;
        s_.pan[n + k] = clamp1(s_.pan[k] + w);
        s_.pan[k] = clamp1(s_.pan[k] - w);
    }
    s_.n = std::min(kMaxCells, n * 2);
}

int Cells::step(const Options& o)
{
    if (hpos_ < (int)hist_.size() - 1) { ++hpos_; s_ = hist_[(size_t)hpos_]; return lastStyle_; }
    gen::Rng& r = rng_;
    const int mx = std::max(1, std::min(kMaxCells, o.max));
    const int st = o.style == ST_MIXED ? 1 + r.below(kNumStyles - 1) : std::max(1, std::min(o.style, kNumStyles - 1));
    lastStyle_ = st;
    switch (st)
    {
        case ST_DIVIDE:   // grow to the maximum, then merge back down, and again
            if (s_.up) { if (s_.n < mx) divide(o.spread, o.width); if (s_.n >= mx) s_.up = false; }
            else { merge(); if (s_.n <= 1) s_.up = true; }
            break;
        case ST_DRIFT:    // every cell wanders
            if (s_.n < 2) divide(o.spread, o.width);
            for (int k = 0; k < s_.n; ++k)
            {
                s_.det[k] += o.spread * r.range(-0.45f, 0.45f);
                s_.pan[k] = clamp1(s_.pan[k] + o.width * r.range(-0.5f, 0.5f));
            }
            break;
        case ST_PULSE:    // one cell, then the whole colony
            if (s_.n > 1) s_.n = 1;
            else while (s_.n < mx) divide(o.spread, o.width);
            break;
        default:          // Scatter: the colony jumps to new places
            s_.n = mx;
            for (int k = 0; k < kMaxCells; ++k) { s_.det[k] = o.spread * r.range(-1.0f, 1.0f); s_.pan[k] = o.width * r.range(-1.0f, 1.0f); }
            break;
    }
    // octaves: a cell may jump an octave up or down
    if (o.oct)
        for (int k = 1; k < s_.n; ++k)
            if (r.next() < 0.25f) s_.det[k] = (r.next() < 0.5f ? -12.0f : 12.0f) + r.range(-0.1f, 0.1f) * o.spread;
    // WILD (Mutations): the whole colony flies apart
    if (o.wild > 0.0f && r.next() < o.wild * 0.5f)
    {
        s_.n = mx;
        for (int k = 1; k < kMaxCells; ++k)
        {
            s_.det[k] = r.range(-1.0f, 1.0f) * (o.spread * 2.0f + (r.next() < 0.3f ? 12.0f : 0.0f));
            s_.pan[k] = r.range(-1.0f, 1.0f);
        }
    }
    // Merge: pull every cell back towards the centre (cell 1 stays the anchor)
    for (int k = 0; k < kMaxCells; ++k) { s_.det[k] -= s_.det[k] * o.merge * 0.3f; s_.pan[k] -= s_.pan[k] * o.merge * 0.3f; }
    if (r.next() < o.merge * 0.15f && s_.n > 1) merge();
    s_.det[0] *= 0.5f;   // the first cell stays close to the played pitch
    for (int k = 0; k < kMaxCells; ++k) s_.det[k] = std::max(-24.0f, std::min(24.0f, s_.det[k]));
    s_.n = std::min(s_.n, mx);
    ++s_.gen;
    push();
    return st;
}

bool Cells::back()
{
    if (hpos_ <= 0) return false;
    --hpos_;
    s_ = hist_[(size_t)hpos_];
    return true;
}

Colony Cells::colony() const
{
    Colony c;
    for (int k = 0; k < kMaxCells; ++k) { c.det[k] = s_.det[k]; c.pan[k] = s_.pan[k]; c.lvl[k] = k < s_.n ? 1.0f : 0.0f; }
    return c;
}

} // namespace mitosis
} // namespace helix
