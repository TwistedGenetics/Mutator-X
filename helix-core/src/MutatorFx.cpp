// MUTATOR X: MUTATOR's Motion effects (see MutatorFx.h). A line-for-line port of fx.js MutMotion, cases 2, 3, 4, 8.
#include "helix/MutatorFx.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace helix {

namespace {
constexpr float kPiF = 3.14159265f;
const double kDivBeats[13] = {0.125, 1.0 / 6.0, 0.25, 1.0 / 3.0, 0.375, 0.5, 2.0 / 3.0, 0.75, 1.0, 4.0 / 3.0, 1.5, 2.0, 3.0};
const char* kDivNames[13] = {"1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8", "1/4T", "1/8D", "1/4", "1/2T", "1/4D", "1/2", "1/2D"};
const int kSpiral[8] = {-12, -7, -5, -3, 3, 5, 7, 12};
inline int divIndex(float v) { return std::min(12, (int)(std::max(0.0f, v) * 12.999f)); }
}

const char* MutatorMotion::typeName(int t)
{
    static const char* n[kNumTypes] = {"Reverse Echo", "Pitch Spiral", "Tape Stop", "Grain Cloud"};
    return t >= 0 && t < kNumTypes ? n[t] : "";
}

std::string MutatorMotion::knobName(int t, int k)
{
    switch (k)
    {
        case 0: return t == TapeStop ? "Slice" : "Time";
        case 1: return t == TapeStop ? "Chance" : (t == GrainCloud ? "Density" : "Feedback");
        case 2: return t == TapeStop ? "" : "Tone";
        case 3: return t == PitchSpiral ? "Interval" : (t == TapeStop ? "Stop" : (t == GrainCloud ? "Pitch" : "Mod"));
        case 5: return "Sync";
        default: return "";
    }
}

std::string MutatorMotion::knobText(int t, int k, float v, const float* knobs, double bpm)
{
    char b[32];
    v = std::min(1.0f, std::max(0.0f, v));
    const bool sync = knobs && knobs[5] >= 0.5f;
    switch (k)
    {
        case 0:
            if (sync) return kDivNames[divIndex(v)];
            std::snprintf(b, sizeof b, "%.0f ms", 10.0 + (double)(v * v) * 2690.0);
            return b;
        case 3:
            if (t == PitchSpiral) { const int st = kSpiral[std::min(7, (int)(v * 7.999f))]; std::snprintf(b, sizeof b, "%+d st", st); return b; }
            break;
        case 5: return v >= 0.5f ? "On" : "Off";
        default: break;
    }
    (void)bpm;
    std::snprintf(b, sizeof b, "%.0f%%", (double)v * 100.0);
    return b;
}

float MutatorMotion::knobDefault(int t, int k)
{
    switch (k)
    {
        case 0: return t == TapeStop ? 0.25f : 0.4f;
        case 1: return 0.4f;
        case 2: return 0.3f;
        case 3: return t == PitchSpiral ? 0.8f : 0.3f;    // Pitch Spiral: +7 st
        default: return 0.0f;
    }
}

void MutatorMotion::prepare(double sampleRate)
{
    sr_ = sampleRate;
    bl_.assign(kN, 0.0f);
    br_.assign(kN, 0.0f);
    psL_.init();
    psR_.init();
    reset();
}

void MutatorMotion::reset()
{
    std::fill(bl_.begin(), bl_.end(), 0.0f);
    std::fill(br_.begin(), br_.end(), 0.0f);
    std::fill(psL_.b.begin(), psL_.b.end(), 0.0f);
    std::fill(psR_.b.begin(), psR_.b.end(), 0.0f);
    lp_[0] = lp_[1] = 0.0f;
    w_ = 0; t_ = 0; seg_ = 0; rep_ = false; rs_ = 0; rr_ = 1; rpos_ = 0;
    for (Grain& g : g_) g = Grain();
    rnd_ = 12345u;
}

float MutatorMotion::PShift::run(float x, float ratio)
{
    const float W = 2000.0f;
    b[(size_t)w] = x;
    p += (1.0f - ratio) / W;
    p -= std::floor(p);
    float y = 0.0f;
    for (int k = 0; k < 2; ++k)
    {
        float ph = p + (float)k * 0.5f;
        ph -= std::floor(ph);
        const float d = 1.0f + ph * W, r = (float)w - d + 4096.0f;
        const int i = (int)std::floor(r);
        const float f = r - (float)i;
        const float a = b[(size_t)(i & 4095)], c = b[(size_t)((i + 1) & 4095)];
        y += (a + (c - a) * f) * std::sin(kPiF * ph);
    }
    w = (w + 1) & 4095;
    return y * 0.7071f;
}

float MutatorMotion::rd(const std::vector<float>& buf, float d) const
{
    const float r = (float)w_ - d + (float)kN * 2.0f;
    const int i = (int)std::floor(r);
    const float f = r - (float)i;
    const float a = buf[(size_t)(i % kN)], b = buf[(size_t)((i + 1) % kN)];
    return a + (b - a) * f;
}

float MutatorMotion::rand01()
{
    rnd_ = rnd_ * 1103515245u + 12345u;
    return (float)(rnd_ >> 8) * (1.0f / 16777216.0f);
}

float MutatorMotion::timeSamples(const float* k, double bpm) const
{
    const double ms = k[5] >= 0.5f ? 60000.0 / std::max(40.0, bpm) * kDivBeats[divIndex(k[0])]
                                   : 10.0 + (double)(k[0] * k[0]) * 2690.0;
    return (float)std::max(8.0, std::min((double)kN - 4.0, ms * 0.001 * sr_));
}

void MutatorMotion::process(float* L, float* R, int n, int type, const float* k, double bpm)
{
    if (type != type_) { reset(); type_ = type; }
    const float sr = (float)sr_;
    const float fb = std::min(1.0f, std::max(0.0f, k[1])), tone = std::min(1.0f, std::max(0.0f, k[2])),
                mod = std::min(1.0f, std::max(0.0f, k[3]));
    float D = timeSamples(k, bpm);
    if (type == ReverseEcho) D = std::min(D, (float)(kN - 8) * 0.5f);
    const float lpA = std::min(1.0f, std::exp(-6.2832f * (800.0f + std::sqrt(std::max(0.0f, 1.0f - tone)) * 14000.0f) / sr));
    for (int i = 0; i < n; ++i)
    {
        const float xl = L[i], xr = R[i];
        float yl = 0.0f, yr = 0.0f;
        ++t_;
        switch (type)
        {
            case ReverseEcho:
            {
                for (int q = 0; q < 2; ++q)
                {
                    float ph = (float)std::fmod((double)t_ / (double)D + 0.5 * q, 1.0);
                    const float dd = 2.0f * ph * D + 1.0f, wv = std::sin(kPiF * ph);
                    yl += rd(bl_, dd) * wv;
                    yr += rd(br_, std::min((float)kN - 4.0f, dd * 1.003f)) * wv;
                }
                yl *= 0.75f; yr *= 0.75f;
                lp_[0] = yl + (lp_[0] - yl) * lpA; lp_[1] = yr + (lp_[1] - yr) * lpA;
                bl_[(size_t)w_] = xl + lp_[0] * fb * 0.85f;
                br_[(size_t)w_] = xr + lp_[1] * fb * 0.85f;
                yl = lp_[0]; yr = lp_[1];
                break;
            }
            case PitchSpiral:
            {
                const float ratio = std::exp2((float)kSpiral[std::min(7, (int)(mod * 7.999f))] / 12.0f);
                const float al = rd(bl_, D), ar = rd(br_, std::min((float)kN - 4.0f, D * 1.01f));
                yl = al; yr = ar;
                const float sl = psL_.run(al, ratio), s2 = psR_.run(ar, ratio);
                lp_[0] = sl + (lp_[0] - sl) * lpA; lp_[1] = s2 + (lp_[1] - s2) * lpA;
                bl_[(size_t)w_] = std::tanh(xl + lp_[1] * fb);
                br_[(size_t)w_] = std::tanh(xr + lp_[0] * fb);
                break;
            }
            case TapeStop:
            {
                bl_[(size_t)w_] = xl; br_[(size_t)w_] = xr;
                if (++seg_ >= (int)D) { seg_ = 0; rep_ = rand01() < fb; if (rep_) { rs_ = D; rr_ = 1.0f; rpos_ = 0.0f; } }
                if (rep_)
                {
                    rr_ = std::max(0.05f, rr_ - mod * mod * 4.0f / sr);
                    rpos_ += rr_;
                    const float dd = std::max(2.0f, std::min((float)kN - 4.0f, rs_ + (float)seg_ - rpos_));
                    const float e = std::min(1.0f, std::min(rpos_ / 64.0f, (D - (float)seg_) / 64.0f));
                    yl = rd(bl_, dd) * e; yr = rd(br_, dd) * e;
                }
                else { yl = xl; yr = xr; }
                break;
            }
            default:   // GrainCloud
            {
                bl_[(size_t)w_] = xl + lp_[0] * 0.3f * fb;
                br_[(size_t)w_] = xr + lp_[1] * 0.3f * fb;
                for (Grain& g : g_)
                {
                    if (g.pos >= g.len)
                    {
                        if (rand01() < 0.02f + fb * 0.3f)
                        {
                            static const int st[6] = {0, 0, 12, -12, 7, 19};
                            g.len = (0.03f + rand01() * 0.12f) * sr;
                            g.pos = 0.0f;
                            g.p = 4.0f + rand01() * D;
                            const int pick = (int)(rand01() * std::min(6.0f, 1.0f + mod * 6.0f));
                            g.rate = std::exp2((mod > 0.15f ? (float)st[std::min(5, pick)] : 0.0f) / 12.0f + (rand01() - 0.5f) * mod * 0.04f);
                            g.pan = rand01();
                        }
                        else continue;
                    }
                    g.pos += 1.0f;
                    const float wv = std::sin(kPiF * g.pos / g.len);
                    const float dd = std::max(2.0f, std::min((float)kN - 4.0f, g.p + g.pos * (1.0f - g.rate)));
                    const float s = (rd(bl_, dd) + rd(br_, dd)) * 0.5f * wv;
                    yl += s * (1.0f - g.pan); yr += s * g.pan;
                }
                yl *= 0.7f; yr *= 0.7f;
                lp_[0] = yl + (lp_[0] - yl) * lpA; lp_[1] = yr + (lp_[1] - yr) * lpA;
                yl = lp_[0]; yr = lp_[1];
                break;
            }
        }
        w_ = (w_ + 1) % kN;
        if (!std::isfinite(yl)) yl = 0.0f;
        if (!std::isfinite(yr)) yr = 0.0f;
        L[i] = yl; R[i] = yr;
    }
}

} // namespace helix
