// MUTATOR X: the backlit MUTATOR word, simulated (the MUTATOR module's panel light).
//
// On the module only the word MUTATOR is cut through the black panel, frosted, with 6 RGB LEDs behind a diffuser
// (no baffle): neighbouring LEDs blend, so the colour flows along the word as a soft gradient, and a light-grey
// printed outline keeps it readable with the power off. Here the same thing is drawn: six LED colours become the
// gradient stops at the LED centres, a blurred copy is the glow through the frosting, and the outline sits on top.
//
// What it follows (click the word: Light source / Style / Brightness / Fade / Spread, saved with the app settings,
// like the module's Settings -> Lights page):
//   Wave pos  - Osc A's wavetable position (start of the table = colour A, end = colour B)
//   Envelope, Filter (Filter 1 cutoff), LFO 1, Performer 1, Mutation (genetic activity + splice moves)
//   Disco     - listens to the output: slow level / bass / treble followers, bass hits kick the colours along
//   Clock     - the colours scroll along the word, one cycle per beat (host tempo)
//   Fixed     - a still gradient (Fade = where on the A->B fade, Spread = how much of it across the word)
//   Off       - the unlit word with its printed outline
// Styles (for the moving sources): Slide (a front moves along the word), Pulse (changes travel M -> R),
// Whole word (one colour).
#pragma once
#include "PluginProcessor.h"
#include "Theme.h"
#include "Widgets.h"
#include <array>

namespace mutatorx {

class MutatorLight : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    enum Source { WavePos = 0, Envelope, Filter, Lfo, Performer, Mutation, Disco, Clock, Fixed, Off, kNumSources };
    static const char* sourceName(int s)
    {
        static const char* n[] = {"Wave pos", "Envelope", "Filter", "LFO 1", "Performer", "Mutation", "Disco", "Clock", "Fixed", "Off"};
        return n[juce::jlimit(0, kNumSources - 1, s)];
    }

    explicit MutatorLight(HelixProcessor& p) : proc_(p)
    {
        auto& st = proc_.settings();
        src_ = juce::jlimit(0, kNumSources - 1, st.getIntValue("lightSource", Disco));
        style_ = juce::jlimit(0, 2, st.getIntValue("lightStyle", 0));
        bri_ = (float)juce::jlimit(0.1, 1.0, st.getDoubleValue("lightBrightness", 0.85));
        fade_ = (float)juce::jlimit(0.0, 1.0, st.getDoubleValue("lightFade", 0.5));
        spread_ = (float)juce::jlimit(0.0, 1.0, st.getDoubleValue("lightSpread", 0.6));
        setTooltip("The backlit MUTATOR: click for the light source, style and brightness");
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        startTimerHz(30);
    }
    ~MutatorLight() override { stopTimer(); }

    // The LED fades of the module's themes (A -> mid -> B), in the editor's theme order.
    static const char* discoName(int s)
    {
        static const char* n[] = {"Off", "Rise", "Fly in", "Drop", "Shake", "Swirl", "Ripple", "Glitch", "Divide", "Bounce",
                                  "Melt", "Spin", "Pulse", "Scan", "Fly through", "Warp", "Tumble", "Carousel", "Slam",
                                  "Explode", "Vortex", "Quake", "Jelly", "Tornado", "Tunnel", "Cycle", "Random"};
        return n[juce::jlimit(0, 26, s)];
    }
    // "Show now" request time for Disco Mode (UI thread)
    static double& discoShowNow() { static double t = 0.0; return t; }

    static juce::Colour palette(int themeIdx, float t)
    {
        static const uint8_t P[5][3][3] = {{{126, 224, 138}, {63, 208, 216}, {46, 110, 255}},
                                           {{255, 110, 25}, {255, 155, 35}, {255, 205, 60}},
                                           {{150, 70, 255}, {210, 80, 230}, {255, 95, 170}},
                                           {{30, 220, 255}, {140, 120, 255}, {255, 60, 220}},
                                           {{245, 245, 240}, {160, 200, 255}, {50, 110, 255}}};
        const auto& p = P[juce::jlimit(0, 4, themeIdx)];
        t = juce::jlimit(0.0f, 1.0f, t);
        const uint8_t* a = t < 0.5f ? p[0] : p[1];
        const uint8_t* b = t < 0.5f ? p[1] : p[2];
        const float u = t < 0.5f ? t * 2.0f : (t - 0.5f) * 2.0f;
        auto mix = [&](int i) { return (uint8_t)juce::roundToInt((float)a[i] + ((float)b[i] - (float)a[i]) * u); };
        return juce::Colour(mix(0), mix(1), mix(2));
    }

    // the LED colours of the last frame (UI thread), for Disco Mode's word; empty when the light is off
    // (where each LED sits on the theme's fade, 0..1: Disco Mode paints its word in these at full brightness)
    static std::vector<juce::Colour>& currentLeds() { static std::vector<juce::Colour> v; return v; }

    void paint(juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        juce::Path word = wordPath(r);
        const auto wb = word.getBounds();
        const juce::Colour unlit(0xff151515);
        const juce::Colour printed(0xffa7aeaa);
        // (0.3.0, as on the module) the printed outline is its own layer BEHIND the letters, twice as thick: the
        // letters cover its inner half, so the font's overlapping strokes inside A, M and R never show as lines
        auto edge = [&] {
            g.setColour(printed);
            g.strokePath(word, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        if (src_ != Off && !led_.empty())
        {
            // the diffuser: each LED is a gradient stop at its centre
            juce::ColourGradient grad(led_.front(), wb.getX(), 0.0f, led_.back(), wb.getRight(), 0.0f, false);
            for (size_t k = 0; k < led_.size(); ++k)
                grad.addColour(((double)k + 0.5) / (double)led_.size(), led_[k]);
            // glow through the frosting: a blurred copy
            if (glow_.isNull() || glow_.getWidth() != getWidth() || glow_.getHeight() != getHeight())
                glow_ = juce::Image(juce::Image::ARGB, juce::jmax(1, getWidth()), juce::jmax(1, getHeight()), true);
            glow_.clear(glow_.getBounds());
            {
                juce::Graphics gg(glow_);
                gg.setGradientFill(grad);
                gg.fillPath(word);
                gg.strokePath(word, juce::PathStrokeType(3.0f));
            }
            juce::ImageConvolutionKernel k(9);
            k.createGaussianBlur(3.2f);
            k.applyToImage(glow_, glow_, glow_.getBounds());
            g.setOpacity(0.85f * juce::jmin(1.0f, briNow_ * 1.4f));
            g.drawImageAt(glow_, 0, 0);
            g.setOpacity(1.0f);
            edge();
            g.setGradientFill(grad);
        }
        else { edge(); g.setColour(unlit); }
        g.fillPath(word);
    }

    void mouseUp(const juce::MouseEvent&) override { showMenu(); }

private:
    juce::Path wordPath(juce::Rectangle<float> r) const
    {
        // MUTATOR in Montserrat Bold, letter-spaced like the panel
        juce::GlyphArrangement ga;
        const juce::Font f = ui::font(r.getHeight() * 0.86f, true).withExtraKerningFactor(0.12f);
        ga.addLineOfText(f, "MUTATOR", 0.0f, 0.0f);
        juce::Path p;
        ga.createPath(p);
        const auto b = p.getBounds();
        const float s = juce::jmin((r.getWidth() - 8.0f) / b.getWidth(), (r.getHeight() - 6.0f) / b.getHeight());
        p.applyTransform(juce::AffineTransform::translation(-b.getX(), -b.getY()).scaled(s).translated(r.getX() + 4.0f, r.getCentreY() - b.getHeight() * s * 0.5f));
        return p;
    }

    float sourceT(const helix::LightMonitor& m)
    {
        auto& e = proc_.engine();
        auto bip = [](float x) { return juce::jlimit(0.0f, 1.0f, (x + 1.0f) * 0.5f); };
        switch (src_)
        {
            case WavePos:  return e.liveNormalised(helix::P_A_POS);
            case Envelope: return 1.0f - juce::jlimit(0.0f, 1.0f, m.voice ? m.env : 0.0f);
            case Filter:   return 1.0f - e.liveNormalised(helix::P_F1_CUTOFF);
            case Lfo:      return 1.0f - bip(m.voice ? m.lfo : 0.0f);
            case Performer:return 1.0f - bip(m.voice ? m.perf : 0.0f);
            case Mutation:
            {
                const float a = juce::jmax(e.geneticInfo(0).activity, e.geneticInfo(1).activity);
                const int sg = spliceGen_;
                const int now = e.spliceInfo().generation;
                if (now != sg) { spliceGen_ = now; spliceKick_ = 1.0f; }
                spliceKick_ *= 0.9f;
                return 1.0f - juce::jlimit(0.0f, 1.0f, juce::jmax(a * 4.0f, spliceKick_));
            }
            default: return 0.0f;
        }
    }

    void timerCallback() override
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        const float dt = (float)juce::jlimit(0.0, 0.1, (now - (last_ > 0.0 ? last_ : now)) / 1000.0);
        last_ = now;
        const int th = themeIndex();
        const helix::LightMonitor m = proc_.engine().lightMonitor();
        std::vector<float> T((size_t)kLeds, 0.0f);
        float bri = bri_;
        if (src_ == Off) { led_.clear(); currentLeds().clear(); repaint(); return; }
        if (src_ == Disco)
        {
            // slow, not-in-a-straight-line followers of level / bass / treble, auto-gain, bass-hit kicks
            auto fol = [dt](float cur, float x, float up, float dn) { return cur + (x - cur) * (1.0f - std::exp(-dt / (x > cur ? up : dn))); };
            pk_ = juce::jmax(m.level, pk_ * std::exp(-dt / 8.0f), 0.02f);
            lv_ = fol(lv_, juce::jlimit(0.0f, 1.0f, m.level / pk_), 0.4f, 2.0f);
            const float lo = juce::jlimit(0.0f, 1.0f, m.low * 3.0f), hi = juce::jlimit(0.0f, 1.0f, m.high * 6.0f);
            lo_ = fol(lo_, lo, 0.35f, 1.6f);
            hi_ = fol(hi_, hi, 0.5f, 2.2f);
            loF_ = fol(loF_, lo, 0.03f, 0.15f);
            if (loF_ > lo_ * 1.35f + 0.04f && now - kickT_ > 350.0) { kickT_ = now; kick_ += 0.12f + 0.1f * lv_; }
            const float k = kick_ * (1.0f - std::exp(-dt / 0.6f));
            kick_ -= k;
            const float drive = lv_ * lv_;
            ph_ += dt * (0.015f + 0.22f * drive) + k;
            bri *= 0.3f + 0.7f * std::pow(lv_, 0.7f);
            for (int i = 0; i < kLeds; ++i)
            {
                const float x = (float)i / (float)(kLeds - 1);
                const float w = ph_ + x * (0.35f + 0.4f * lo_) + 0.06f * hi_ * std::sin((float)now / 240.0f + (float)i * 1.7f);
                T[(size_t)i] = 0.5f + 0.5f * std::sin(6.2832f * w + 1.3f * std::sin(6.2832f * ph_ * 0.37f + x * 2.0f));
            }
        }
        else if (src_ == Clock)
        {
            ph_ += dt * m.bpm / 60.0f;
            for (int i = 0; i < kLeds; ++i) T[(size_t)i] = 0.5f + 0.5f * std::sin(6.2832f * ((float)i / (float)(kLeds - 1) * 0.75f - ph_));
        }
        else if (src_ == Fixed)
        {
            for (int i = 0; i < kLeds; ++i) T[(size_t)i] = juce::jlimit(0.0f, 1.0f, fade_ + ((float)i / (float)(kLeds - 1) - 0.5f) * spread_);
        }
        else
        {
            const float t = sourceT(m);
            if (now - histT_ >= 35.0) { histT_ = now; hp_ = (hp_ + 1) % 64; hist_[(size_t)hp_] = t; }
            for (int i = 0; i < kLeds; ++i)
            {
                const float x = (float)i / (float)(kLeds - 1);
                if (style_ == 0) { const float edge = t * 1.5f - 0.25f; T[(size_t)i] = juce::jlimit(0.0f, 1.0f, (edge - x) / 0.45f + 0.5f); }
                else if (style_ == 1) T[(size_t)i] = hist_[(size_t)((hp_ - i * 2 + 64) % 64)];
                else T[(size_t)i] = t;
            }
        }
        briNow_ = bri;
        const juce::Colour unlit(0xff151515);
        std::vector<juce::Colour> leds;
        for (float t : T) leds.push_back(unlit.interpolatedWith(palette(th, t), juce::jlimit(0.0f, 1.0f, bri)));
        currentLeds().clear();
        for (float t : T) currentLeds().push_back(palette(th, t));
        if (leds != led_) { led_ = std::move(leds); repaint(); }
    }

    void save()
    {
        auto& st = proc_.settings();
        st.setValue("lightSource", src_);
        st.setValue("lightStyle", style_);
        st.setValue("lightBrightness", (double)bri_);
        st.setValue("lightFade", (double)fade_);
        st.setValue("lightSpread", (double)spread_);
    }

    void showMenu()
    {
        juce::PopupMenu m, srcM, styM, briM, fadeM, sprM;
        for (int s = 0; s < kNumSources; ++s) srcM.addItem(100 + s, sourceName(s), true, s == src_);
        const char* styles[] = {"Slide", "Pulse", "Whole word"};
        for (int s = 0; s < 3; ++s) styM.addItem(200 + s, styles[s], true, s == style_);
        for (int k = 1; k <= 10; ++k)
        {
            briM.addItem(300 + k, juce::String(k * 10) + "%", true, juce::roundToInt(bri_ * 10.0f) == k);
            fadeM.addItem(400 + k, juce::String(k * 10) + "%", true, juce::roundToInt(fade_ * 10.0f) == k);
            sprM.addItem(500 + k, juce::String(k * 10) + "%", true, juce::roundToInt(spread_ * 10.0f) == k);
        }
        m.addSectionHeader("MUTATOR LIGHT");
        m.addSubMenu(juce::String("Source: ") + sourceName(src_), srcM);
        m.addSubMenu(juce::String("Style: ") + styles[style_], styM, src_ < Disco);
        m.addSubMenu("Brightness", briM);
        m.addSubMenu("Fixed: fade", fadeM, src_ == Fixed);
        m.addSubMenu("Fixed: spread", sprM, src_ == Fixed);
        // DISCO MODE: after a few seconds of silence Osc A's display turns into the word MUTATOR, animated
        juce::PopupMenu discoM, styleM, afterM, speedM;
        const int dst = proc_.settings().getIntValue("discoStyle", 1);
        for (int k = 0; k < 27; ++k) styleM.addItem(600 + k, discoName(k), true, k == dst);
        const int da = proc_.settings().getIntValue("discoAfter", 4);
        for (int a : {2, 4, 6, 10, 15, 20, 30}) afterM.addItem(700 + a, juce::String(a) + " s", true, a == da);
        const double ds = proc_.settings().getDoubleValue("discoSpeed", 1.0);
        const double speeds[] = {0.5, 0.75, 1.0, 1.5, 2.0, 3.0};
        for (int k = 0; k < 6; ++k) speedM.addItem(800 + k, juce::String(speeds[k], 2) + "x", true, std::abs(ds - speeds[k]) < 0.01);
        discoM.addSubMenu(juce::String("Style: ") + discoName(dst), styleM);
        discoM.addSubMenu("After silence", afterM, dst > 0);
        discoM.addSubMenu("Speed", speedM, dst > 0);
        discoM.addItem(900, "Show now", dst > 0);
        m.addSeparator();
        m.addSubMenu("Disco Mode (Osc A's screen when idle)", discoM);
        m.addSeparator();
        m.addItem(1, "Colours follow the theme (GLOBAL > Theme)", false, false);
        m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [this](int r) {
            if (r >= 100 && r < 100 + kNumSources) src_ = r - 100;
            else if (r >= 200 && r < 203) style_ = r - 200;
            else if (r > 300 && r <= 310) bri_ = (float)(r - 300) / 10.0f;
            else if (r > 400 && r <= 410) fade_ = (float)(r - 400) / 10.0f;
            else if (r > 500 && r <= 510) spread_ = (float)(r - 500) / 10.0f;
            else if (r >= 600 && r < 627) { proc_.settings().setValue("discoStyle", r - 600); return; }
            else if (r > 700 && r <= 730) { proc_.settings().setValue("discoAfter", r - 700); return; }
            else if (r >= 800 && r < 806) { const double sp[] = {0.5, 0.75, 1.0, 1.5, 2.0, 3.0}; proc_.settings().setValue("discoSpeed", sp[r - 800]); return; }
            else if (r == 900) { discoShowNow() = juce::Time::getMillisecondCounterHiRes(); return; }
            else return;
            save();
            led_.clear();
            repaint();
        });
    }

    static constexpr int kLeds = 6;
    HelixProcessor& proc_;
    int src_ = Disco, style_ = 0;
    float bri_ = 0.85f, fade_ = 0.5f, spread_ = 0.6f, briNow_ = 0.85f;
    std::vector<juce::Colour> led_;
    juce::Image glow_;
    double last_ = 0.0, histT_ = 0.0, kickT_ = 0.0;
    std::array<float, 64> hist_{};
    int hp_ = 0, spliceGen_ = 0;
    float spliceKick_ = 0.0f;
    float ph_ = 0.0f, lv_ = 0.0f, lo_ = 0.0f, hi_ = 0.0f, loF_ = 0.0f, pk_ = 0.05f, kick_ = 0.0f;
};

} // namespace mutatorx
