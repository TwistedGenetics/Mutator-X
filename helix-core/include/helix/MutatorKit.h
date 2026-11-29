// MUTATOR X: shared plumbing for the mutators (0.4.0 clean-up, matching MUTATOR's own tidy-up).
//
//  * MutatorId: one number per mutator, used by the clocks, Replay and the Ecosystem.
//  * MutClockParams: where each mutator keeps its clock settings, so one clock routine serves all of them.
//  * Handover<T>: the lock-free triple buffer every mutator uses to hand its newest state (a slice pattern, a colony,
//    a swarm ...) from the non-real-time service to the audio thread. The writer never blocks, the reader always gets
//    the newest complete value, nothing is allocated.
#pragma once
#include "helix/Params.h"
#include <atomic>

namespace helix {

enum MutatorId : int
{
    MUT_GENETIC_A = 0, MUT_GENETIC_B, MUT_SPLICE, MUT_MITOSIS, MUT_VIRUS, MUT_SPORES, MUT_SWARM, kNumMutators
};
inline const char* mutatorName(int m)
{
    static const char* n[] = {"Genetic A", "Genetic B", "Splice", "Mitosis", "Virus", "Spores", "Swarm"};
    return m >= 0 && m < kNumMutators ? n[m] : "";
}

// The clock settings of one mutator (parameter ids; -1 = the mutator has no such setting)
struct MutClockParams { int on, clock, rate, div, every, chance, freeze; };
inline const MutClockParams& mutClockParams(int m)
{
    static const MutClockParams t[kNumMutators] = {
        {P_GA_ON, P_GA_CLOCK, P_GA_RATE, P_GA_DIV, P_GA_EVERY, P_GA_CHANCE, P_GA_FREEZE},
        {P_GB_ON, P_GB_CLOCK, P_GB_RATE, P_GB_DIV, P_GB_EVERY, P_GB_CHANCE, P_GB_FREEZE},
        {P_SP_ON, P_SP_CLOCK, P_SP_RATE, P_SP_DIV, P_SP_EVERY, P_SP_CHANCE, P_SP_FREEZE},
        {P_MT_ON, P_MT_CLOCK, P_MT_RATE, P_MT_DIV, P_MT_EVERY, P_MT_CHANCE, P_MT_FREEZE},
        {P_VI_ON, P_VI_CLOCK, P_VI_RATE, P_VI_DIV, P_VI_EVERY, P_VI_CHANCE, P_VI_FREEZE},
        {P_SO_ON, P_SO_CLOCK, P_SO_RATE, P_SO_DIV, P_SO_EVERY, P_SO_CHANCE, P_SO_FREEZE},
        {P_SW_ON, P_SW_CLOCK, P_SW_RATE, P_SW_DIV, P_SW_EVERY, P_SW_CHANCE, P_SW_FREEZE},
    };
    return t[m];
}

template <typename T>
class Handover
{
public:
    // writer (non-real-time, one thread at a time)
    void publish(const T& v)
    {
        buf_[back_] = v;
        back_ = middle_.exchange(back_ | kFresh, std::memory_order_acq_rel) & 3;
    }
    // reader (the audio thread): true and the newest value when there is a new one
    bool take(T& out)
    {
        if (!(middle_.load(std::memory_order_acquire) & kFresh)) return false;
        front_ = middle_.exchange(front_, std::memory_order_acq_rel) & 3;
        out = buf_[front_];
        return true;
    }
private:
    static constexpr int kFresh = 4;
    T buf_[3];
    int back_ = 0, front_ = 2;
    std::atomic<int> middle_{1};
};

} // namespace helix
