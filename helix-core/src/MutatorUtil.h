// Internal helpers shared by the mutator services (GeneticService.cpp, VirusService.cpp). Not part of the API.
#pragma once
#include "helix/Genetics.h"
#include "helix/Params.h"
#include "helix/Wavetable.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace helix {
namespace mutil {

constexpr int kGenStride = P_GB_ON - P_GA_ON;
inline int gp(int slot, int param) { return param + slot * kGenStride; }   // param given as its P_GA_* index

inline uint64_t fnv(uint64_t h, uint64_t v)
{
    for (int i = 0; i < 8; ++i) { h ^= (v >> (8 * i)) & 0xffu; h *= 1099511628211ull; }
    return h;
}

// One cycle from a table at position pos (0..1), frames interpolated.
inline void cycleAt(const Wavetable& wt, float pos, float* out)
{
    const int nf = wt.numFrames();
    const float x = std::max(0.0f, std::min(1.0f, pos)) * (float)(nf - 1);
    const int f0 = std::min((int)x, nf - 1), f1 = std::min(f0 + 1, nf - 1);
    const float t = x - (float)f0;
    const float* a = wt.fullFrame(f0);
    const float* b = wt.fullFrame(f1);
    for (int i = 0; i < gen::kCycle; ++i) out[i] = a[i] + (b[i] - a[i]) * t;
}

inline float peakOf(const float* x, int n)
{
    float p = 0.0f;
    for (int i = 0; i < n; ++i) p = std::max(p, std::fabs(x[i]));
    return p;
}

} // namespace mutil
} // namespace helix
