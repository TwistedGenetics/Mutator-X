// MUTATOR X 0.3.0: DISCO MODE (from the MUTATOR proof's Settings > Lights > Disco): after a few seconds with no
// sound, Osc A's wave display turns into the word MUTATOR, animated in one of 24 styles (or Cycle / Random), in the
// backlit MUTATOR's colours. Click it (or play) and the wave comes back.
//
// Port of index.html discoFrame / discoDraw0: each letter gets a transform per frame (shift, lift, x / y scale,
// alpha) from the style; the word is drawn with a small solid 3D side, a white edge and the LED gradient; the last
// frames trail behind it as thin outlines shrinking towards a vanishing point (the "slinky"); row effects (glitch,
// tornado, quake ...) shift single pixel rows of the finished word.
//
// Coordinates are MUTATOR's screen units (the 480 x 64 home band: letters on a 282 x 44 grid, baseline at y 60),
// scaled to the display.
#pragma once
#include "Displays.h"
#include "MutatorLight.h"
#include <array>
#include <cmath>
#include <deque>

namespace mutatorx {

struct DiscoStyles
{
    static constexpr int kAnim = 24, kCycle = 25, kRandom = 26, kNum = 27;
    static const char* name(int s)
    {
        return MutatorLight::discoName(s);
    }
};

class DiscoView : public juce::Component, private juce::Timer
{
public:
    explicit DiscoView(HelixProcessor& p) : proc_(p)
    {
        setInterceptsMouseClicks(true, false);
        setVisible(false);
        startTimerHz(30);
    }
    ~DiscoView() override { stopTimer(); }

    // the settings (stored with the app settings, set from the MUTATOR light's menu)
    static int style(HelixProcessor& p) { return juce::jlimit(0, DiscoStyles::kNum - 1, p.settings().getIntValue("discoStyle", 1)); }
    static int after(HelixProcessor& p) { return juce::jlimit(2, 30, p.settings().getIntValue("discoAfter", 4)); }
    static float speed(HelixProcessor& p) { return (float)juce::jlimit(0.25, 3.0, p.settings().getDoubleValue("discoSpeed", 1.0)); }

    void mouseDown(const juce::MouseEvent&) override { touch_ = juce::Time::getMillisecondCounterHiRes(); hide(); }

    // for the snapshot tool
    void timerTick() { timerCallback(); }

private:
    struct Tf { int ch; float x, oy, sx, sy, a; };
    struct Frame { std::vector<Tf> tf; std::array<float, 44> shift{}; int rowMax = 44; };
    static constexpr int R = 44, P = 282;
    static constexpr float X0 = 4.0f, YB = 60.0f, LW = 290.0f, LH = 64.0f;

    void hide() { if (isVisible()) setVisible(false); on_ = false; }

    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        auto& eng = proc_.engine();
        const helix::LightMonitor m = eng.lightMonitor();
        if (eng.activeVoices() > 0 || m.level > 1e-4f) lastSound_ = now;
        const int st = style(proc_);
        const double force = MutatorLight::discoShowNow();
        const bool forced = force > 0.0 && touch_ <= force && now - force < 600000.0;
        const bool want = st > 0 && (eng.activeVoices() == 0) &&
                          (std::min(now - lastSound_, now - touch_) > after(proc_) * 1000.0 || forced);
        if (want && !on_) { on_ = true; t0_ = now; cur_ = 0; trails_.clear(); setVisible(true); }
        else if (!want && on_) { MutatorLight::discoShowNow() = 0.0; hide(); }
        if (on_) repaint();
    }

    // ---------------------------------------------------------------------------------------------- maths
    static float ease(float t) { return t <= 0 ? 0 : t >= 1 ? 1 : 1.0f - std::pow(1.0f - t, 3.0f); }
    static float back(float t) { if (t <= 0) return 0; if (t >= 1) return 1; const float c = 1.9f; return 1 + (c + 1) * std::pow(t - 1, 3.0f) + c * std::pow(t - 1, 2.0f); }
    static float hash(double a) { a = std::sin(a * 127.1 + 311.7) * 43758.5453; return (float)(a - std::floor(a)); }
    static float bounce(float t)
    {
        if (t <= 0) return 0; if (t >= 1) return 1;
        const float n = 7.5625f, d = 2.75f;
        if (t < 1 / d) return n * t * t;
        if (t < 2 / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
        if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
        t -= 2.625f / d; return n * t * t + 0.984375f;
    }
    static float intro(int st)
    {
        static const float D[] = {0, 1.5f, 2.2f, 2.7f, .4f, 2.7f, 0, 0, 1.6f, 0, 0, 0, 0, 1.4f, 3.2f, 1.6f, 3.2f, 4.8f, 1.6f, 0, 0, 0, 0, 0, 0};
        return st >= 0 && st <= 24 ? D[st] : 0.0f;
    }
    static float loopLen(int st) { return intro(st) + 2.0f + 0.75f; }

    // which animation and how far into it (Cycle: each plays one loop, then the next; Random: a new one each loop)
    std::pair<int, float> segment(int setting, float t)
    {
        if (setting <= DiscoStyles::kAnim) return {setting, t};
        if (setting == DiscoStyles::kCycle)
        {
            float tot = 0; for (int k = 1; k <= DiscoStyles::kAnim; ++k) tot += loopLen(k);
            float u = std::fmod(t, tot);
            int k = 1;
            while (k < DiscoStyles::kAnim && u >= loopLen(k)) { u -= loopLen(k); ++k; }
            return {k, u};
        }
        if (!cur_ || t < rt0_ || t - rt0_ >= loopLen(cur_)) { cur_ = 1 + juce::Random::getSystemRandom().nextInt(DiscoStyles::kAnim); rt0_ = t; }
        return {cur_, t - rt0_};
    }

    void build()
    {
        if (built_) return;
        built_ = true;
        const juce::Font f = ui::font(54.0f, true);
        const juce::String word = "MUTATOR";
        float tw = 0;
        std::vector<float> adv;
        for (int i = 0; i < word.length(); ++i)
        {
            juce::GlyphArrangement ga;
            ga.addLineOfText(f, word.substring(i, i + 1), 0.0f, 0.0f);
            const float w = ga.getBoundingBox(0, -1, true).getWidth() > 0 ? juce::GlyphArrangement::getStringWidth(f, word.substring(i, i + 1)) : 0.0f;
            adv.push_back(w);
            tw += w;
        }
        sc_ = std::min(2.2f, 268.0f / tw);
        const float x0 = ((float)P - tw * sc_) * 0.5f;
        float ox = 0;
        for (int i = 0; i < word.length(); ++i)
        {
            Letter L;
            L.cx = x0 + (ox + adv[(size_t)i] * 0.5f) * sc_;
            L.left = std::floor(x0 + ox * sc_) - 1.0f;
            // the glyph centred on x 0, baseline on y 0 (textAlign centre, alphabetic)
            juce::GlyphArrangement ga;
            ga.addLineOfText(f, word.substring(i, i + 1), -adv[(size_t)i] * 0.5f, 0.0f);
            ga.createPath(L.path);
            letters_.push_back(L);
            ox += adv[(size_t)i];
        }
        cap_ = letters_[0].path.getBounds().getHeight();   // M: the cap height
    }

    Frame frame(int style, float T, float Tabs, float bpm)
    {
        const int n = (int)letters_.size();
        Frame F;
        const float cx = P * 0.5f, LP = loopLen(style), t = std::fmod(T, LP), so = 1 - 0.94f * ease((t - (LP - 0.75f)) / 0.75f);
        const double fr = std::floor(Tabs * 30.0);
        const float U = P / 150.0f, V = R / 18.0f;
        const float kPi = juce::MathConstants<float>::pi;
        auto persp = [&](const Letter& L, float s) { return std::make_pair((cx - L.cx) * (1 - s), (1 - s) * (R - 1)); };
        for (int i = 0; i < n; ++i)
        {
            float ox = 0, oy = 0, sx = 1, sy = 1, a = 1;
            const Letter& L = letters_[(size_t)i];
            const float fi = (float)i;
            switch (style)
            {
                case 1: { const float e = back((t - fi * .07f) / 1.1f); oy = -R * (1 - e); a = t > fi * .07f ? 1.f : 0.f; break; }
                case 2: { const float e = back((t - fi * .28f) / .55f); ox = (P + 20 - L.left) * (1 - e); a = e > 0 ? 1.f : 0.f;
                          if (t > n * .28f + .8f) oy = std::sin(t * 3 - fi * .7f) * .8f * V; break; }
                case 3: { const float e = bounce((t - fi * .3f) / .9f); oy = R * 1.3f * (1 - e); a = t > fi * .3f ? 1.f : 0.f; break; }
                case 4: { const float k = .25f + .75f * std::pow(std::max(0.f, std::sin(t * 2.1f)), 6.f) + (hash(std::floor(t * 1.3f)) < .3f ? 1.f : 0.f);
                          ox = (hash(fr * 31 + i * 7) - .5f) * 7 * U * k; oy = (hash(fr * 17 + i * 3) - .5f) * 3 * V * k; a = std::min(1.f, t / .4f); break; }
                case 5: { const float p = ease((t - fi * .14f) / 1.9f), r = (1 - p) * 70 * U, th = (1 - p) * 4.5f * kPi + fi * .9f;
                          ox = (1 - p) * (cx - L.cx) + r * std::cos(th) + p * 2.2f * U * std::sin(t * 2.4f + fi * .9f);
                          oy = r * std::sin(th) * .12f * V + p * 1.3f * V * std::cos(t * 2.4f + fi * .9f); sx = .4f + .6f * p + (1 - p) * .6f * std::cos(th); a = std::min(1.f, t * 2); break; }
                case 6: a = .75f + .25f * std::sin(t * 3 - fi * .9f); break;
                case 7: { const double sl = std::floor(t * 11); a = hash(sl * 7 + i) < .12f ? 0.f : 1.f; if (hash(sl * 3 + i * 5) < .15f) ox = (hash(sl + i) - .5f) * 14 * U; break; }
                case 8: { const float e = back((t - .5f) / 1.1f); ox = (cx - L.cx) * (1 - e); a = std::min(1.f, t / .4f); break; }
                case 9: oy = std::abs(std::sin(t * 4.2f - fi * .55f)) * 4 * V * std::max(.35f, 1 - t * .08f); break;
                case 10: { const float ph = std::fmod(t * .55f - fi * .12f + 24.0f, 2.4f);
                           oy = -R * (ph < 1 ? 0.f : ph < 1.6f ? ease((ph - 1) / .6f) : 1 - ease((ph - 1.6f) / .8f)); break; }
                case 11: sx = std::cos(t * 2.2f - fi * .45f); break;
                case 12: { const float bp = std::fmod(t * bpm / 60.0f, 1.0f); a = .45f + .55f * std::exp(-bp * 5); break; }
                case 13: break;
                case 14: { const float t0 = fi * .32f, p = ease((t - t0) / 1.25f), s = .06f + .94f * p, th = (1 - p) * 3 * kPi; auto q = persp(L, s);
                           ox = q.first; oy = q.second; sx = s * std::cos(th); sy = s; a = t < t0 ? 0.f : std::min(1.f, (t - t0) * 5); break; }
                case 15: { const float p = back((t - .15f) / 1.4f), s = std::max(.03f, .03f + .97f * p + (t > 2 ? .05f * std::sin((t - 2) * 2.2f) : 0.f)); auto q = persp(L, s);
                           ox = q.first; oy = q.second; sx = sy = s; break; }
                case 16: { const float t0 = fi * .3f, p = ease((t - t0) / 1.4f), s = .06f + .94f * p, th = (1 - p) * 4 * kPi; auto q = persp(L, s);
                           ox = q.first; oy = q.second; sx = s; sy = s * std::cos(th); a = t < t0 ? 0.f : 1.f; break; }
                case 17: { const float ph = t * 1.3f + fi * 2 * kPi / n, d = (1 - std::cos(ph)) / 2, s = 1 - .72f * d, m = ease((t - 3.2f) / 1.6f);
                           const float rx = cx + 62 * U * std::sin(ph);
                           ox = ((rx - L.cx) + (cx - rx) * (1 - s)) * (1 - m); oy = (1 - s) * (R - 1) * (1 - m); sx = sy = s + (1 - s) * m; break; }
                case 18: { const float t0 = fi * .2f, p = std::min(1.f, std::max(0.f, (t - t0) / .42f)), s = 1 + 1.8f * (1 - p * p), hit = t - t0 - .42f;
                           ox = (cx - L.cx) * (1 - s); oy = (1 - s) * 3 * V; sx = sy = s; a = t < t0 ? 0.f : 1.f;
                           if (hit > 0 && hit < .3f) { ox += (hash(fr * 9 + i) - .5f) * 6 * U * (1 - hit / .3f); oy += (hash(fr * 4 + i) - .5f) * 2 * V * (1 - hit / .3f); } break; }
                case 19: { const float ph = std::fmod(t, 2.6f) / 2.6f, bl = ph < .45f ? ease(ph / .45f) : 1 - ease((ph - .45f) / .55f);
                           const float an = hash(fi * 7.3f + std::floor(t / 2.6f)) * kPi * 2;
                           ox = std::cos(an) * 70 * U * bl; oy = std::sin(an) * 14 * V * bl; sx = std::cos(bl * kPi * 3 * (i % 2 ? 1.f : -1.f)); sy = 1 - .4f * bl; break; }
                case 20: { const float ph = std::fmod(t, 3.2f) / 3.2f, su = ph < .5f ? ease(ph / .5f) : 1 - back((ph - .5f) / .5f), th = su * kPi * 4 + fi * kPi * 2 / n;
                           const float rr = su * 40 * U * (1 - su) * 2, s = 1 - .9f * su;
                           ox = (cx - L.cx) * su + std::cos(th) * rr; oy = std::sin(th) * rr * .15f * V / U + (1 - s) * (R - 1) * .5f; sx = s * std::cos(th * .5f); sy = s; break; }
                case 21: { const float k = .5f + .5f * std::abs(std::sin(t * 1.7f)); ox = (hash(fr * 13 + i) - .5f) * 16 * U * k; oy = (hash(fr * 29 + i * 5) - .5f) * 8 * V * k;
                           sy = 1 + (hash(fr + i * 3) - .5f) * .5f * k; break; }
                case 22: { const float w = std::sin(t * 7 - fi * .8f), e = std::exp(-(std::fmod(t, 1.6f) / 1.6f) * 2.5f); sx = 1 + .55f * w * e + .08f * w; sy = 1 - .5f * w * e - .08f * w; break; }
                case 23: { const float tw = std::min(1.f, t / 1.5f); sx = std::cos(t * 5 + fi * .5f) * .9f * tw + (1 - tw); break; }
                case 24: { const float z = std::fmod(t * .55f + fi * .04f, 1.f), s = .05f + z * z * 2.4f; auto q = persp(L, std::min(1.f, s));
                           ox = (cx - L.cx) * (1 - s); oy = s < 1 ? q.second : (1 - s) * 2 * V; sx = sy = s; a = z < .92f ? 1.f : 0.f; break; }
                default: break;
            }
            // never still: every letter floats on its own little orbit
            ox += 1.6f * U * std::sin(Tabs * 1.7f + fi * .8f);
            oy += .7f * V * std::sin(Tabs * 2.3f + fi * .6f);
            // outro: the word flies away to the back
            if (so < 1) { ox = ox * so + (cx - L.cx) * (1 - so); oy = oy * so + (1 - so) * (R - 1); sx *= so; sy *= so; }
            {
                const float k = L.cx + ox, r = R / 2.0f;
                float ad = 0;
                if (style == 5) ad = .5f * std::max(0.f, 1 - t / 2.4f) * std::sin(std::hypot((k - cx) / U, (r - R / 2.0f) * 6 / V) * .12f - t * 7);
                else if (style == 6) ad = .28f * std::sin(k * .09f / U - t * 5 + r * .45f / V) * 2;
                else if (style == 15 && t < 1.6f) ad = .6f * (1 - t / 1.6f) * std::sin((k - cx) * .05f * (r + 2) - t * 9) * .5f;
                oy += ad * 3;
            }
            F.tf.push_back({i, L.cx + ox, oy, sx, sy, juce::jlimit(0.f, 1.f, a)});
        }
        auto& sh = F.shift;
        if (style == 4) { const float k = .25f + .75f * std::pow(std::max(0.f, std::sin(t * 2.1f)), 6.f); for (int r = 0; r < R; ++r) sh[(size_t)r] = (hash(fr * 5 + r) - .5f) * 4 * k; }
        if (style == 7) { const double sl = std::floor(t * 11); for (int r = 0; r < R; ++r) if (hash(sl * 13 + r) < .18f) sh[(size_t)r] = (hash(sl + r * 3) - .5f) * 18; }
        if (style == 12) { const float bp = std::fmod(t * bpm / 60.0f, 1.0f); for (int r = 0; r < R; ++r) sh[(size_t)r] = -std::exp(-bp * 6) * r * .25f; }
        if (style == 13) F.rowMax = std::min(R, (int)std::floor(t / 1.4f * R) + 1);
        if (style == 21) { const float k = .5f + .5f * std::abs(std::sin(t * 1.7f)); for (int r = 0; r < R; ++r) sh[(size_t)r] = (hash(fr * 3 + (r >> 2)) - .5f) * 12 * k; }
        if (style == 23) { const float tw = std::min(1.f, t / 1.5f); for (int r = 0; r < R; ++r) sh[(size_t)r] = std::sin(r * .22f - t * 7) * 11 * tw; }
        if (style == 18)
        {
            float s = 0;
            for (int i = 0; i < n; ++i) { const float h = t - i * .2f - .42f; if (h > 0 && h < .3f) s = std::max(s, 1 - h / .3f); }
            for (int r = 0; r < R; ++r) sh[(size_t)r] = (hash(fr * 7 + r) - .5f) * 5 * s;
        }
        return F;
    }

    // one letter's outline in screen units (MUTATOR's dLetter transform)
    juce::Path letterPath(const Tf& L) const
    {
        juce::Path p = letters_[(size_t)L.ch].path;
        if (std::abs(L.sx) < .02f || std::abs(L.sy) < .02f || L.a <= .01f) return {};
        const float ty = L.sy >= 0 ? YB - L.oy : YB - L.oy - cap_ * -L.sy;
        p.applyTransform(juce::AffineTransform::scale(L.sx * sc_, L.sy).translated(X0 + L.x, ty));
        return p;
    }

    // the LED gradient across the word (the logo's 6 LEDs), darkened towards the unlit panel
    juce::ColourGradient ledGradient(float dark, float x0, float x1, float s) const
    {
        x0 *= s; x1 *= s;
        const auto& leds = MutatorLight::currentLeds();
        const Theme& t = theme();
        auto shade = [dark](juce::Colour c) {
            return juce::Colour::fromFloatRGBA(c.getFloatRed() * (1 - dark) + 0.047f * dark, c.getFloatGreen() * (1 - dark) + 0.047f * dark,
                                               c.getFloatBlue() * (1 - dark) + 0.047f * dark, 1.0f);
        };
        if (leds.empty()) return juce::ColourGradient(shade(t.accent), 0, YB * s, shade(t.accent2), 0, (YB - R) * s, false);
        juce::ColourGradient g(shade(leds.front()), x0, 0, shade(leds.back()), x1, 0, false);
        for (size_t k = 0; k < leds.size(); ++k) g.addColour(((double)k + 0.5) / (double)leds.size(), shade(leds[k]));
        return g;
    }

    void paint(juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        drawDisplayBackground(g, area);
        if (!on_) return;
        build();
        const double now = juce::Time::getMillisecondCounterHiRes();
        const float spd = speed(proc_);
        const float tt = (float)((now - t0_) / 1000.0) * spd, Tabs = (float)(now / 1000.0) * spd;
        const int setting = style(proc_);
        const auto [st, tl] = segment(setting, tt);
        const float bpm = std::max(20.0f, proc_.engine().lightMonitor().bpm);
        Frame cur = frame(st, tl, Tabs, bpm);
        if (now - trailT_ > 40.0) { trailT_ = now; trails_.push_front(cur); while (trails_.size() > 10) trails_.pop_back(); }
        else if (!trails_.empty()) trails_.front() = cur;

        // screen units -> pixels: the 290 x 64 band, centred in the display
        auto inner = area.reduced(10.0f, 8.0f);
        const float s = std::min(inner.getWidth() / LW, inner.getHeight() / (LH + 6.0f));
        const float ox = inner.getCentreX() - LW * s * 0.5f, oy = inner.getCentreY() - (LH + 6.0f) * s * 0.5f + 6.0f * s;
        const int W = std::max(1, (int)std::ceil(LW * s)), H = std::max(1, (int)std::ceil(LH * s));
        const juce::AffineTransform toPx = juce::AffineTransform::scale(s);
        const float x0 = X0, x1 = X0 + P;
        const float vx = X0 + P * 0.5f, vy = 2.0f;

        // ---- slinky trails: earlier frames as thin outlines, smaller towards the vanishing point, rippling ----
        juce::Image rings(juce::Image::ARGB, W, H, true);
        for (int d = (int)trails_.size() - 1; d >= 1; --d)
        {
            const float fd = (float)d / 10.0f, ks = 1 - d * .075f;
            const float wx = std::sin(Tabs * 5 - d * .75f) * 5 * d * .35f, wy = std::cos(Tabs * 5 - d * .75f) * 2 * d * .3f;
            const juce::AffineTransform ring = juce::AffineTransform::translation(-vx, -vy).scaled(ks).translated(vx + wx, vy + wy);
            juce::Image edge(juce::Image::ARGB, W, H, true), fill(juce::Image::SingleChannel, W, H, true);
            {
                juce::Graphics ge(edge), gf(fill);
                ge.setGradientFill(ledGradient(.15f + fd * .4f, x0, x1, s));
                gf.setColour(juce::Colours::white);
                for (const Tf& L : trails_[(size_t)d].tf)
                {
                    juce::Path p = letterPath(L);
                    if (p.isEmpty()) continue;
                    p.applyTransform(ring.followedBy(toPx));
                    ge.setOpacity(L.a);
                    const float r = 0.9f * s;
                    for (int q = 0; q < 8; ++q)
                    {
                        const float an = q * juce::MathConstants<float>::pi / 4;
                        ge.fillPath(p, juce::AffineTransform::translation(std::cos(an) * r, std::sin(an) * r));
                    }
                    gf.fillPath(p);
                }
            }
            // outline only: the letters' own area is cut away (the font's overlapping strokes never show)
            {
                juce::Image::BitmapData e(edge, juce::Image::BitmapData::readWrite), m(fill, juce::Image::BitmapData::readOnly);
                juce::Image::BitmapData out(rings, juce::Image::BitmapData::readWrite);
                const float ga = .85f * (1 - fd) + .1f;
                for (int y = 0; y < H; ++y)
                    for (int x = 0; x < W; ++x)
                    {
                        const juce::Colour c = e.getPixelColour(x, y);
                        if (c.getAlpha() == 0) continue;
                        const float keep = 1.0f - m.getPixelColour(x, y).getFloatAlpha();
                        const float a = c.getFloatAlpha() * keep * ga;
                        if (a <= 0.004f) continue;
                        const juce::Colour o = out.getPixelColour(x, y);
                        out.setPixelColour(x, y, o.overlaidWith(c.withAlpha(a)));
                    }
            }
        }
        g.drawImageAt(rings, (int)ox, (int)oy);

        // ---- the word: a small solid 3D side, a white edge, the LED gradient ----
        juce::Image word(juce::Image::ARGB, W, H, true);
        {
            juce::Graphics gw(word);
            std::vector<juce::Path> paths;
            for (const Tf& L : cur.tf) { juce::Path p = letterPath(L); p.applyTransform(toPx); paths.push_back(p); }
            for (int e = 8; e >= 1; --e)
            {
                const float dd = e / 8.0f * 4.0f;
                gw.setGradientFill(ledGradient(.35f + .12f * dd, x0, x1, s));
                for (size_t i = 0; i < paths.size(); ++i)
                {
                    if (paths[i].isEmpty()) continue;
                    gw.setOpacity(cur.tf[i].a);
                    gw.fillPath(paths[i], juce::AffineTransform::translation(dd * s, -dd * s));
                }
            }
            gw.setColour(juce::Colours::white);
            for (size_t i = 0; i < paths.size(); ++i)
            {
                if (paths[i].isEmpty()) continue;
                gw.setOpacity(cur.tf[i].a * .6f);
                for (int q = 0; q < 8; ++q)
                {
                    const float an = q * juce::MathConstants<float>::pi / 4;
                    gw.fillPath(paths[i], juce::AffineTransform::translation(std::cos(an) * .55f * s, std::sin(an) * .55f * s));
                }
            }
            gw.setGradientFill(ledGradient(0.0f, x0, x1, s));
            for (size_t i = 0; i < paths.size(); ++i)
            {
                if (paths[i].isEmpty()) continue;
                gw.setOpacity(cur.tf[i].a);
                gw.fillPath(paths[i]);
            }
        }
        // copy to the screen: rows inside the word band can be shifted (row effects) or hidden (Scan)
        bool any = false;
        for (float v : cur.shift) if (v != 0.0f) any = true;
        if (!any && cur.rowMax >= R) g.drawImageAt(word, (int)ox, (int)oy);
        else
        {
            const int top = (int)std::floor((YB - R) * s), base = (int)std::ceil(YB * s);
            g.drawImage(word, (int)ox, (int)oy, W, top, 0, 0, W, top);
            g.drawImage(word, (int)ox, (int)oy + base, W, H - base, 0, base, W, H - base);
            for (int r = 0; r < cur.rowMax; ++r)
            {
                const int y0 = (int)std::floor((YB - 1 - r) * s), y1 = (int)std::floor((YB - r) * s);
                if (y1 <= y0) continue;
                g.drawImage(word, (int)(ox + cur.shift[(size_t)r] * s), (int)oy + y0, W, y1 - y0, 0, y0, W, y1 - y0);
            }
        }
        // the style, small, top right (as on the module)
        const Theme& t = theme();
        g.setColour(t.muted);
        g.setFont(ui::font(12.0f, true));
        g.drawText("DISCO", area.reduced(12.0f, 8.0f).removeFromTop(14.0f), juce::Justification::topRight);
        g.setColour(juce::Colours::white);
        g.setFont(ui::font(15.0f, true));
        g.drawText(juce::String(DiscoStyles::name(st)).toUpperCase(), area.reduced(12.0f, 8.0f).withTrimmedTop(14.0f).removeFromTop(18.0f),
                   juce::Justification::topRight);
    }

    struct Letter { float cx = 0, left = 0; juce::Path path; };
    HelixProcessor& proc_;
    bool on_ = false, built_ = false;
    double t0_ = 0, lastSound_ = juce::Time::getMillisecondCounterHiRes(), touch_ = 0, trailT_ = 0;
    int cur_ = 0;
    float rt0_ = 0, sc_ = 1, cap_ = 38;
    std::vector<Letter> letters_;
    std::deque<Frame> trails_;
};

} // namespace mutatorx
