// MUTATOR X spores mutator: see Spores.h. Genes line-for-line with MUTATOR spores.js v0.1, the cloud with the
// engine's spProc (v2: windows, spray, chord, position, scan, tone, lo-fi, duck, feedback, tail).
#include "helix/Spores.h"
#include <algorithm>
#include <cmath>

namespace helix {
namespace spores {

// ------------------------------------------------------------------------------------------------ genes

void Spores::reset()
{
    rng_ = gen::Rng(seed_ * 613u + 11u);
    s_ = State{};
    hist_.clear();
    hist_.reserve(64);
    push();
}

void Spores::push()
{
    hist_.push_back(s_);
    if (hist_.size() > 64) hist_.erase(hist_.begin());
    hpos_ = (int)hist_.size() - 1;
}

int Spores::step(const Options& o)
{
    if (hpos_ < (int)hist_.size() - 1) { ++hpos_; s_ = hist_[(size_t)hpos_]; return s_.lastStyle; }
    gen::Rng& r = rng_;
    const int st = o.style == ST_MIXED ? 1 + r.below(kNumStyles - 1) : std::max(1, std::min(o.style, kNumStyles - 1));
    const float p = o.pitch, v = o.var;
    auto vr = [&](float a, float b) { const float m = (a + b) * 0.5f; return m + (r.range(a, b) - m) * (0.3f + 0.7f * v); };
    Genes g;
    switch (st)
    {
        case ST_CLOUD:   g = {vr(1.1f, 1.7f), vr(0.8f, 1.2f), vr(0.4f, 0.9f), r.next() < 0.5f ? 1 : 0, p * 0.35f, 0.05f, vr(0.7f, 1.0f), 0.5f, 0}; break;
        case ST_SHIMMER: g = {vr(1.2f, 1.8f), vr(0.8f, 1.1f), vr(0.5f, 1.0f), 2, 0.3f + 0.6f * p, 0.0f, vr(0.8f, 1.0f), 0.5f, 0}; break;
        case ST_STUTTER: { const float ks = vr(0.25f, 0.6f), kd = vr(1.0f, 1.6f), kc = vr(0.0f, 0.05f); const int ps = r.next() < p ? 1 : 0;
                           const float rv = r.next() < 0.3f ? 0.3f : 0.0f; g = {ks, kd, kc, ps, p * 0.3f, rv, vr(0.3f, 0.7f), 0.05f, 1}; break; }
        case ST_SCATTER: g = {vr(0.6f, 1.2f), vr(0.9f, 1.4f), vr(1.3f, 2.0f), 3, p * 0.5f, 0.3f, 1.0f, 0.9f, 0}; break;
        case ST_SUB:     g = {vr(1.0f, 1.5f), vr(0.7f, 1.0f), vr(0.3f, 0.8f), 4, 0.4f + 0.5f * p, 0.05f, vr(0.5f, 0.9f), 0.4f, 0}; break;
        default:         { const float ks = vr(0.15f, 0.4f), kd = vr(1.2f, 2.0f), kc = vr(0.6f, 1.6f); const int an = r.next() < 0.5f ? 1 : 0;
                           g = {ks, kd, kc, 5, p * 0.6f, 0.5f, 1.0f, 1.0f, an}; break; }
    }
    // WILD (Mutations Mid / Crazy): a burst of chaos
    if (o.wild > 0.0f && r.next() < o.wild * 0.5f) { g.kc *= 2.0f; g.ps = 5; g.pp = std::max(g.pp, 0.6f); g.rv = std::max(g.rv, 0.4f); g.jt = 1.0f; }
    s_.g = g;
    s_.lastStyle = st;
    ++s_.gen;
    push();
    return st;
}

bool Spores::back()
{
    if (hpos_ <= 0) return false;
    --hpos_;
    s_ = hist_[(size_t)hpos_];
    return true;
}

Grains Spores::grains(const Knobs& k) const
{
    const Genes& g = s_.g;
    auto c = [](float x) { return std::max(0.0f, std::min(1.0f, x)); };
    Grains o;
    o.size = std::min(0.9f, 0.015f * std::pow(33.0f, k.size) * g.ks);
    o.density = std::min(120.0f, 3.0f * std::pow(30.0f, k.density) * g.kd);
    o.scatter = std::min(2.4f, 1.5f * k.scatter * k.scatter * g.kc + 0.002f);
    o.pitchSet = k.pitch < 0.01f ? 0 : g.ps;
    o.pitchChance = c(g.pp);
    o.reverse = c(g.rv + k.reverse);
    o.width = c(k.width * g.kw);
    o.jitter = c(g.jt);
    o.anchor = g.an;
    return o;
}

// ------------------------------------------------------------------------------------------------ cloud

void Cloud::prepare(double sr)
{
    sr_ = sr;
    buf_.assign(kLen, 0.0f);
    for (int w = 0; w < 4; ++w)
    {
        win_[w].assign(1025, 0.0f);
        for (int i = 0; i <= 1024; ++i)
        {
            const float t = (float)i / 1024.0f;
            float v;
            if (w == 0) v = std::pow(std::sin(3.141592654f * t), 2.0f);                                   // Soft (Hann)
            else if (w == 1) v = std::min(1.0f, t / 0.04f) * std::exp(-4.5f * std::max(0.0f, t - 0.04f)) * (1.0f - std::pow(t, 8.0f));   // Pluck
            else if (w == 2) v = std::pow(t, 1.6f) * std::min(1.0f, (1.0f - t) / 0.08f);                  // Swell
            else v = std::min({1.0f, t / 0.12f, (1.0f - t) / 0.12f});                                      // Flat
            win_[w][(size_t)i] = v;
        }
    }
    clear();
}

void Cloud::clear()
{
    std::fill(buf_.begin(), buf_.end(), 0.0f);
    for (bool& o : on_) o = false;
    w_ = 0; ns_ = 0; long_ = false; cnt_ = 0; aset_ = true; anc_ = 0;
    fl_ = fr_ = tl_ = tr_ = hl_ = hr_ = fbm_ = scp_ = 0.0f; tg_ = 1.0f; er_ = 1.0f; dk_ = 1.0f; lc_ = 0; tf_ = false; gp_ = false;
}

void Cloud::process(float x, bool gate, float env, const Grains& G, const CloudSettings& d, float& outL, float& outR)
{
    if (buf_.empty()) { outL = outR = 0.0f; return; }
    const float sr = (float)sr_;
    float* B = buf_.data();
    const int M = kLen - 1;
    // size, density, scatter glide; the rest switch
    gSize_ += (G.size - gSize_) * 0.0005f;
    gDens_ += (G.density - gDens_) * 0.0005f;
    gScat_ += (G.scatter - gScat_) * 0.0005f;
    // TAIL: when the key goes up the buffer freezes (the cloud keeps replaying the last moment) and fades over Tail s
    if (gate) { tf_ = false; tg_ += (1.0f - tg_) * 0.01f; }
    else   // (MUTATOR X: always; the cloud runs after the voices, so it has to end with the notes' release itself)
    {
        if (gp_)
        {
            tf_ = true;
            er_ = std::max(1e-4f, env);
            // grains still playing would run past the frozen write head into old audio: continue the buffer there with a
            // copy of the last cycles (a whole number of periods back), so they carry on smoothly
            const int span = d.period > 8.0f ? (int)(std::ceil(9000.0f / d.period) * d.period) : 9000;
            for (int j = 0; j < 9000; ++j) B[(w_ + j) & M] = B[(w_ - span + j) & M];
        }
        if (!(d.tail > 0.01f)) tg_ = std::min(1.0f, env / er_);   // Tail Off: the cloud follows the amp envelope's release
        else tg_ *= std::exp(-1.0f / (0.1f * std::pow(200.0f, d.tail) * sr));
    }
    gp_ = gate;
    // FEEDBACK: the cloud is written back into the buffer (grains of grains), soft-limited.
    // Frozen (Dormant or a Tail): the write head stops too.
    if (!d.dormant && !tf_)
    {
        float v = x + d.feedback * 0.92f * fbm_;
        if (v > 1.5f || v < -1.5f) v = std::tanh(v / 1.5f) * 1.5f;
        B[w_] = v;
        w_ = (w_ + 1) & M;
        if (w_ == ns_) long_ = true;
    }
    // SCAN: the play position travels back through the buffer (0..1x speed)
    scp_ += d.scan * d.scan / sr;
    if (scp_ > 2.2f) scp_ -= 2.2f;
    if (--cnt_ <= 0.0f)
    {
        static const int kDiv[7] = {0, 1, 2, 3, 4, 6, 8};
        const int div = kDiv[std::max(0, std::min(6, d.sync))];
        const float iv = div ? 60.0f / std::max(40.0f, d.bpm) / (float)div * sr : sr / std::max(1.0f, gDens_);
        cnt_ = std::max(16.0f, iv * (1.0f + (div ? 0.08f : 1.0f) * G.jitter * (rnd() - 0.5f)));
        int k = -1;
        for (int j = 0; j < kMaxGrains; ++j) if (!on_[j]) { k = j; break; }
        if (k >= 0)
        {
            const float len = std::max(96.0f, std::min(43000.0f, gSize_ * sr));
            float semi = 0.0f;
            static const float CH[6][6] = {{0, 0, 0, 0, 0, 0}, {0, 4, 7, 12, 16, 19}, {0, 3, 7, 12, 15, 19}, {0, 5, 7, 12, 17, 19}, {0, 2, 4, 7, 9, 12}, {0, 4, 7, 10, 12, 16}};
            const int ch = std::max(0, std::min(5, d.chord)), ps = G.pitchSet;
            if ((ps || ch) && rnd() < (ch ? std::max(G.pitchChance, 0.5f) : G.pitchChance))
            {
                const float r = rnd();
                if (ch) semi = CH[ch][std::min(5, (int)(r * 6.0f))];
                else
                {
                    static const float P1[] = {12, -12}, P2[] = {12, 19, 7, 24}, P3[] = {7, -5, 5, -7, 12}, P4[] = {-12, -24, -12, -5};
                    switch (ps)
                    {
                        case PS_OCTAVES: semi = P1[std::min(1, (int)(r * 2))]; break;
                        case PS_SHIMMER: semi = P2[std::min(3, (int)(r * 4))]; break;
                        case PS_FIFTHS:  semi = P3[std::min(4, (int)(r * 5))]; break;
                        case PS_SUB:     semi = P4[std::min(3, (int)(r * 4))]; break;
                        default:         semi = std::round(r * 24.0f - 12.0f); break;
                    }
                }
            }
            float ratio = std::pow(2.0f, semi / 12.0f);
            const bool rev = rnd() < G.reverse;
            // SMOOTH: pure intervals, so pitched grains stay on the harmonics
            if (d.smooth > 0.25f && semi != 0.0f)
            {
                static const float J[] = {0.25f, 1.0f / 3, 0.5f, 2.0f / 3, 0.75f, 1.0f, 1.2f, 1.25f, 4.0f / 3, 1.5f, 1.6f, 5.0f / 3, 1.8f, 2.0f, 2.4f, 2.5f, 3.0f, 4.0f};
                float b = J[0];
                for (float j : J) if (std::fabs(std::log(j / ratio)) < std::fabs(std::log(b / ratio))) b = j;
                ratio = b;
            }
            if (d.spray > 0.005f) ratio *= std::pow(2.0f, (rnd() * 2.0f - 1.0f) * d.spray * 0.75f / 12.0f);   // SPRAY: +-75 cents
            if (aset_ || (G.anchor && anc_ == 0)) { anc_ = w_; aset_ = false; }
            const bool frz = d.dormant || tf_;
            const float need = 64.0f + (rev || frz ? len * ratio : std::max(0.0f, len * (ratio - 1.0f)));
            const bool freeAge = d.fxPlace || d.dormant || tf_;
            const float nage = (float)(((w_ - ns_) & M) + (long_ ? kLen : 0));
            const float age = freeAge ? 1e9f : nage;
            // POSITION: where the cloud reads from (now ... 2 s back) plus Scan; Scatter spreads grains around it
            const float pos = (d.position * 2.0f + scp_) * sr;
            const float avail = std::max(0.0f, std::min(126000.0f, tf_ ? std::max(nage, 4800.0f) : age) - need);
            const float back = need + std::min(avail, std::fmod(pos, std::max(1.0f, avail + 1.0f)) + rnd() * gScat_ * sr);
            double st = G.anchor ? (double)std::min((float)w_ - (float)((w_ - anc_) & M), (float)w_ - need) - rnd() * gScat_ * sr * 0.05f
                                 : (double)w_ - back;
            if (d.smooth > 0.05f && d.period > 8.0f && rnd() < std::min(1.0f, d.smooth * 2.0f))   // pitch-synchronous grains
            {
                const double P = d.period, D = (double)w_ - st;
                st = (double)w_ - std::ceil(D / P) * P;
            }
            if (G.anchor && ((w_ - anc_) & M) > 110000) anc_ = w_;
            if (rev) st += len * ratio;
            const float pan = (rnd() * 2.0f - 1.0f) * G.width, a = (pan + 1.0f) * 0.7853981634f;
            const float ov = std::max(1.0f, gDens_ * gSize_), amp = 2.2f / std::pow(ov, 0.5f + 0.35f * std::min(1.0f, d.smooth * 2.0f));
            on_[k] = true;
            pos_[k] = std::fmod(std::fmod(st, (double)kLen) + (double)kLen, (double)kLen);
            inc_[k] = rev ? -ratio : ratio;
            len_[k] = len;
            age_[k] = 0.0f;
            gl_[k] = std::cos(a) * amp;
            gr_[k] = std::sin(a) * amp;
            gw_[k] = (uint8_t)std::max(0, std::min(3, d.window));
        }
    }
    float L = 0.0f, R = 0.0f;
    for (int k = 0; k < kMaxGrains; ++k)
    {
        if (!on_[k]) continue;
        const float ph = age_[k] / len_[k];
        if (ph >= 1.0f) { on_[k] = false; continue; }
        const std::vector<float>& W = win_[gw_[k]];
        const float wi = ph * 1024.0f;
        const int wj = (int)wi;
        const float w = W[(size_t)wj] + (W[(size_t)wj + 1] - W[(size_t)wj]) * (wi - (float)wj);
        const double p = pos_[k];
        const int i0 = (int)std::floor(p);
        const float f = (float)(p - (double)i0);
        const float v = B[i0 & M] + (B[(i0 + 1) & M] - B[i0 & M]) * f;
        const float y = v * w;
        L += y * gl_[k];
        R += y * gr_[k];
        pos_[k] = p + (double)inc_[k];
        if (pos_[k] < 0.0) pos_[k] += kLen; else if (pos_[k] >= kLen) pos_[k] -= kLen;
        age_[k] += 1.0f;
    }
    fbm_ = (L + R) * 0.5f;
    if (d.smooth > 0.01f)   // a gentle low-pass on the cloud
    {
        const float k = 1.0f - std::exp(-6.283185307f * 18000.0f * std::pow(0.2f, d.smooth) / sr);
        fl_ += (L - fl_) * k; fr_ += (R - fr_) * k; L = fl_; R = fr_;
    }
    // TONE: 50 % flat; down = darker (low-pass to ~550 Hz), up = thinner (high-pass to ~4 kHz)
    if (d.tone < 0.48f)
    {
        const float k = 1.0f - std::exp(-6.283185307f * 18000.0f * std::pow(0.03f, (0.5f - d.tone) * 2.0f) / sr);
        tl_ += (L - tl_) * k; tr_ += (R - tr_) * k; L = tl_; R = tr_;
    }
    else if (d.tone > 0.52f)
    {
        const float k = 1.0f - std::exp(-6.283185307f * 20.0f * std::pow(200.0f, (d.tone - 0.5f) * 2.0f) / sr);
        tl_ += (L - tl_) * k; tr_ += (R - tr_) * k; L -= tl_; R -= tr_;
    }
    // LOFI: fewer bits and a lower sample rate on the cloud only (x8 first, so quiet clouds still crunch)
    if (d.lofi > 0.01f)
    {
        if (++lc_ >= 1.0f + d.lofi * 20.0f)
        {
            lc_ = 0;
            const float q = std::pow(2.0f, 15.0f - d.lofi * 10.0f);
            hl_ = std::round(L * 8.0f * q) / q / 8.0f;
            hr_ = std::round(R * 8.0f * q) / q / 8.0f;
        }
        L = hl_; R = hr_;
    }
    // DUCK: the cloud dips while a key is held and swells up in the gaps
    dk_ += ((gate ? 1.0f - d.duck : 1.0f) - dk_) * 0.0008f;
    const float gn = tg_ * dk_;
    outL = L * gn;
    outR = R * gn;
}

} // namespace spores
} // namespace helix
