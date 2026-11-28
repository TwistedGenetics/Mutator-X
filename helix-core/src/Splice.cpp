// MUTATOR X splice mutator: see Splice.h. Line-for-line with MUTATOR v1 splice.js.
#include "helix/Splice.h"
#include <algorithm>

namespace helix {
namespace splice {

void Splicer::setSlices(int n)
{
    n = std::max(2, std::min(kMaxSlices, n));
    if (n == n_) return;
    n_ = n;
    reset();
}

void Splicer::reset()
{
    rng_ = gen::Rng(seed_);
    gen_ = 0;
    for (int k = 0; k < kMaxSlices; ++k) { src_[k] = (int8_t)k; op_[k] = 0; }
    hist_.clear();
    hist_.reserve(64);
    push();
    lastStyle_ = 0;
}

void Splicer::push()
{
    hist_.push_back(state());
    if (hist_.size() > 64) hist_.erase(hist_.begin());
    hpos_ = (int)hist_.size() - 1;
}

State Splicer::state() const
{
    State s;
    std::copy(src_, src_ + kMaxSlices, s.src);
    std::copy(op_, op_ + kMaxSlices, s.op);
    s.gen = gen_;
    return s;
}

void Splicer::load(const State& s)
{
    std::copy(s.src, s.src + kMaxSlices, src_);
    std::copy(s.op, s.op + kMaxSlices, op_);
    gen_ = s.gen;
}

int Splicer::changed() const
{
    int c = 0;
    for (int k = 0; k < n_; ++k) if (!straight(k)) ++c;
    return c;
}

int Splicer::step(const Options& o)
{
    if (hpos_ < (int)hist_.size() - 1) { ++hpos_; load(hist_[(size_t)hpos_]); return lastStyle_; }
    const int n = n_, first = o.lock1 ? 1 : 0;
    gen::Rng& r = rng_;
    // Return: each altered slice may go back to straight
    for (int k = 0; k < n; ++k) if (!straight(k) && r.next() < o.ret * 0.35f) { src_[k] = (int8_t)k; op_[k] = 0; }
    // Chop: how many slices change this generation
    const int changes = std::max(1, (int)std::lround(o.chop * (float)n * 0.5f * r.range(0.5f, 1.5f)));
    for (int c = 0; c < changes; ++c)
    {
        if (n - first <= 0) break;
        const int k = first + r.below(n - first);
        const int st = o.style == ST_MIXED ? 1 + r.below(kNumStyles - 1) : std::max(1, std::min(o.style, kNumStyles - 1));
        lastStyle_ = st;
        switch (st)
        {
            case ST_SHUFFLE: { const int j = first + r.below(n - first); std::swap(src_[k], src_[j]); break; }
            case ST_REVERSE: op_[k] = op_[k] == OP_REVERSE ? 0 : OP_REVERSE; break;
            case ST_STUTTER: { const int p = (k + n - 1) % n; src_[k] = src_[p]; op_[k] = op_[p]; break; }
            case ST_GATE:    op_[k] = op_[k] == OP_DROP ? 0 : OP_DROP; break;
            case ST_INVERT:  op_[k] = op_[k] == OP_INVERT ? 0 : OP_INVERT; break;
            default:         op_[k] = (op_[k] == OP_HALF || op_[k] == OP_DOUBLE) ? 0 : (r.next() < 0.5f ? OP_HALF : OP_DOUBLE); break;
        }
    }
    // WILD (Mutations Mid / Crazy): a whole-pattern move: everything reversed, half the slices dropped, or a full shuffle
    if (o.wild > 0.0f && r.next() < o.wild * 0.6f)
    {
        const int w = r.below(3);
        for (int k = first; k < n; ++k)
        {
            if (w == 0) op_[k] = op_[k] == OP_REVERSE ? 0 : OP_REVERSE;
            else if (w == 1) { if (r.next() < 0.5f) op_[k] = OP_DROP; }
            else
            {
                const int j = first + r.below(n - first);
                std::swap(src_[k], src_[j]);
                if (r.below(6) == 0) op_[k] = OP_INVERT;
            }
        }
    }
    ++gen_;
    push();
    return lastStyle_;
}

bool Splicer::back()
{
    if (hpos_ <= 0) return false;
    --hpos_;
    load(hist_[(size_t)hpos_]);
    return true;
}

Pattern Splicer::pattern() const
{
    Pattern P;
    const int n = n_;
    P.n = n;
    // where a slice starts / ends in source slices (-1 = silent)
    auto endOf = [&](int k) -> double { const int s = src_[k], o = op_[k]; return o == OP_DROP ? -1.0 : o == OP_REVERSE ? s : o == OP_HALF ? s + 0.5 : s + 1.0; };
    auto startOf = [&](int k) -> double { const int s = src_[k], o = op_[k]; return o == OP_DROP ? -1.0 : o == OP_REVERSE ? s + 1.0 : s; };
    auto sign = [&](int k) { return op_[k] == OP_INVERT ? -1 : 1; };
    auto same = [&](double a, double b) { return a >= 0.0 && b >= 0.0 && std::fmod(a, (double)n) == std::fmod(b, (double)n); };
    for (int k = 0; k < n; ++k)
    {
        const int nx = (k + 1) % n, pv = (k + n - 1) % n;
        const bool joinNext = op_[k] != OP_DROP && op_[nx] != OP_DROP && sign(k) == sign(nx) && same(endOf(k), startOf(nx));
        const bool joinPrev = op_[k] != OP_DROP && op_[pv] != OP_DROP && sign(k) == sign(pv) && same(endOf(pv), startOf(k));
        P.src[k] = src_[k];
        P.op[k] = op_[k];
        P.fadeIn[k] = joinPrev ? 0 : 1;
        P.fadeOut[k] = joinNext ? 0 : 1;
        if (op_[k] == OP_DOUBLE) P.hasDouble = true;
    }
    return P;
}

} // namespace splice
} // namespace helix
