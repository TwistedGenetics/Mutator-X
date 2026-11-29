// MUTATOR X 0.4.0: the VIRUS, SPORES and SWARM pages (MUTATOR's mutators 4-6). Included by PluginEditor.cpp after
// MitosisPage.h (uses its Page / PanelFrame / layoutRow helpers). Each page: a MUTATOR screen showing what the mutator
// is doing, its settings, its clock (Clock, Every, Rate / Div, Chance, Freeze, Seed) and Step / Back / Reset /
// Mutate All.
#pragma once
#include "Displays.h"
#include "helix/Spores.h"
#include "helix/Swarm.h"
#include "helix/Virus.h"

namespace mutatorx {

static void screenTitle(juce::Graphics& g, juce::Rectangle<float>& in, const juce::String& big, const juce::String& mid, const juce::String& right, juce::Colour rc)
{
    const Theme& t = theme();
    auto head = in.removeFromTop(34.0f);
    g.setColour(juce::Colours::white);
    g.setFont(ui::font(28.0f, true));
    g.drawText(big, head.removeFromLeft(330.0f), juce::Justification::centredLeft);
    g.setColour(t.accent2);
    g.setFont(ui::font(18.0f, true));
    g.drawText(mid, head.removeFromLeft(320.0f), juce::Justification::centredLeft);
    g.setColour(rc);
    g.drawText(right, head, juce::Justification::centredRight);
    in.removeFromTop(6.0f);
}

static void offScreen(juce::Graphics& g, juce::Rectangle<float> in, const juce::String& text)
{
    g.setColour(theme().muted);
    g.setFont(ui::font(20.0f, true));
    g.drawFittedText(text, in.toNearestInt(), juce::Justification::centred, 4);
}

// VIRUS: the host's harmonics (dim) and the infected ones (bright), 64 bars, the infection meter and its stage
class VirusView : public juce::Component
{
public:
    explicit VirusView(HelixProcessor& p) : proc_(p) {}
    void refresh() { info_ = proc_.engine().virusInfo(); repaint(); }
    void paint(juce::Graphics& g) override
    {
        const Theme& t = theme();
        auto area = getLocalBounds().toFloat();
        drawDisplayBackground(g, area);
        auto in = area.reduced(16.0f, 10.0f);
        if (!info_.active)
        {
            offScreen(g, in, "VIRUS OFF\nSwitch it on: a virus DNA infects the target oscillator's harmonics, spreads with each "
                             "key press and the sound recovers (or never does).");
            return;
        }
        static const char* stages[] = {"HEALTHY", "SPREADING", "RECOVERING", "CHRONIC", "INFECTED"};
        const auto& P = proc_.engine().params();
        screenTitle(g, in, choices::virMode[(size_t)juce::jlimit(0, 11, P.getInt(P_VI_MODE))].c_str() + juce::String(" ") +
                    juce::String(juce::roundToInt(info_.infection * 100.0f)) + "%",
                    "CASE " + juce::String(info_.generation) + "   " + (P.getInt(P_VI_TARGET) == 0 ? "OSC A" : "OSC B"),
                    stages[juce::jlimit(0, 4, info_.stage)], info_.stage == 1 ? juce::Colour(0xffff7a66) : t.accent);
        // infection meter
        auto meter = in.removeFromTop(12.0f);
        g.setColour(t.track);
        g.fillRoundedRectangle(meter, 4.0f);
        g.setColour(t.accent);
        g.fillRoundedRectangle(meter.withWidth(meter.getWidth() * juce::jlimit(0.0f, 1.0f, info_.infection)), 4.0f);
        in.removeFromTop(8.0f);
        auto lab = in.removeFromBottom(16.0f);
        // the spectrum, in dB (the top 60 dB)
        float mx = 1e-6f;
        for (int h = 1; h <= virus::kH; ++h) mx = std::max({mx, info_.hostA[h], info_.infectedA[h]});
        const float bw = in.getWidth() / (float)virus::kH;
        auto y = [&](float a) { const float db = 20.0f * std::log10(std::max(1e-9f, a / mx)); return juce::jlimit(0.0f, 1.0f, 1.0f + db / 60.0f); };
        for (int h = 1; h <= virus::kH; ++h)
        {
            const float x = in.getX() + (float)(h - 1) * bw;
            const float hh = y(info_.hostA[h]) * in.getHeight(), ih = y(info_.infectedA[h]) * in.getHeight();
            g.setColour(t.accent2.withAlpha(0.3f));
            g.fillRect(x + 1.0f, in.getBottom() - hh, bw - 2.0f, hh);
            g.setColour(juce::Colours::white.withAlpha(0.9f));
            g.fillRect(x + bw * 0.3f, in.getBottom() - ih, bw * 0.4f, ih);
        }
        g.setColour(t.muted);
        g.setFont(ui::font(12.0f, true));
        g.drawText("HARMONICS 1-64: TEAL = THE HOST, WHITE = INFECTED", lab, juce::Justification::centredLeft);
    }
private:
    HelixProcessor& proc_;
    VirusInfo info_;
};

// SPORES: a picture of the cloud: grains as dots (size, scatter, width, pitch, reverse from the current genes)
class SporesView : public juce::Component
{
public:
    explicit SporesView(HelixProcessor& p) : proc_(p) {}
    void refresh() { info_ = proc_.engine().sporesInfo(); repaint(); }
    void paint(juce::Graphics& g) override
    {
        const Theme& t = theme();
        auto area = getLocalBounds().toFloat();
        drawDisplayBackground(g, area);
        auto in = area.reduced(16.0f, 10.0f);
        if (!info_.active)
        {
            offScreen(g, in, "SPORES OFF\nSwitch it on: the oscillator (or the whole voice) bursts into a cloud of tiny grains "
                             "that change on every tick of the clock.");
            return;
        }
        static const char* styles[] = {"MIXED", "CLOUD", "SHIMMER", "STUTTER", "SCATTER", "SUB", "GLITCH"};
        const spores::Grains& G = info_.grains;
        screenTitle(g, in, juce::String(juce::roundToInt(G.density)) + " GRAINS / S",
                    "GEN " + juce::String(info_.generation) + "   " + juce::String(juce::roundToInt(G.size * 1000.0f)) + " MS",
                    styles[juce::jlimit(0, 6, info_.generation ? info_.lastStyle : proc_.engine().params().getInt(P_SO_STYLE))], t.accent);
        // time runs right to left (now = right edge, Scatter reaches back), up = pitched up
        juce::Random rnd(info_.generation * 7919 + 13);
        const int n = juce::jlimit(6, 80, juce::roundToInt(G.density * 0.8f));
        const float back = juce::jlimit(0.05f, 1.0f, G.scatter / 2.4f + 0.05f);
        for (int i = 0; i < n; ++i)
        {
            const float age = rnd.nextFloat() * back;
            float semi = 0.0f;
            if (G.pitchSet && rnd.nextFloat() < G.pitchChance)
            {
                static const float sets[6][4] = {{0, 0, 0, 0}, {12, -12, 12, -12}, {12, 19, 7, 24}, {7, -5, 5, 12}, {-12, -24, -12, -5}, {-12, 5, 9, 14}};
                semi = sets[G.pitchSet][rnd.nextInt(4)];
            }
            const float x = in.getRight() - age * in.getWidth();
            const float yy = in.getCentreY() - semi / 26.0f * in.getHeight() * 0.9f + (rnd.nextFloat() - 0.5f) * G.width * in.getHeight() * 0.25f;
            const float r = 3.0f + 22.0f * std::sqrt(G.size / 0.9f);
            const bool rev = rnd.nextFloat() < G.reverse;
            g.setColour((rev ? juce::Colour(0xffff9a66) : t.accent2).withAlpha(0.35f));
            g.fillEllipse(x - r, yy - r * 0.45f, 2.0f * r, 0.9f * r);
        }
        g.setColour(t.muted);
        g.setFont(ui::font(12.0f, true));
        g.drawText("NOW", in.removeFromBottom(14.0f), juce::Justification::centredRight);
    }
private:
    HelixProcessor& proc_;
    SporesInfo info_;
};

// SWARM: the voices as circles (left / right = stereo, up / down = pitch ratio, size = level) and who modulates whom
class SwarmView : public juce::Component
{
public:
    explicit SwarmView(HelixProcessor& p) : proc_(p) {}
    void refresh() { info_ = proc_.engine().swarmInfo(); repaint(); }
    void paint(juce::Graphics& g) override
    {
        const Theme& t = theme();
        auto area = getLocalBounds().toFloat();
        drawDisplayBackground(g, area);
        auto in = area.reduced(16.0f, 10.0f);
        if (!info_.active)
        {
            offScreen(g, in, "SWARM OFF\nSwitch it on: the oscillator becomes 2-8 voices that modulate each other: a cluster, "
                             "a chord, a bell, chaos.");
            return;
        }
        static const char* styles[] = {"MIXED", "CLUSTER", "CHORD", "HARMONIC", "BELL", "CHAOS", "DRONE"};
        const auto& P = proc_.engine().params();
        int n = 0;
        for (int k = 0; k < swarm::kMaxVoices; ++k) if (info_.target.level[k] > 0.0005f) ++n;
        screenTitle(g, in, juce::String(n) + " VOICES", "GEN " + juce::String(info_.generation) + "   " + (P.getInt(P_SW_TARGET) == 0 ? "OSC A" : "OSC B"),
                    styles[juce::jlimit(0, 6, info_.generation ? info_.lastStyle : P.getInt(P_SW_STYLE))], t.accent);
        float lo = 0.0f, hi = 0.0f;
        for (int k = 0; k < swarm::kMaxVoices; ++k) if (info_.now.level[k] > 0.01f) { const float o = std::log2(std::max(0.05f, info_.now.ratio[k])); lo = std::min(lo, o); hi = std::max(hi, o); }
        const float span = std::max(0.5f, std::max(-lo, hi));
        g.setColour(t.track);
        g.drawHorizontalLine((int)in.getCentreY(), in.getX(), in.getRight());
        auto pt = [&](int k) {
            return juce::Point<float>(in.getCentreX() + info_.now.pan[k] * (in.getWidth() * 0.5f - 24.0f),
                                      in.getCentreY() - std::log2(std::max(0.05f, info_.now.ratio[k])) / span * (in.getHeight() * 0.5f - 20.0f));
        };
        for (int k = 0; k < swarm::kMaxVoices; ++k)   // modulation lines
        {
            if (info_.now.level[k] < 0.03f) continue;
            const int s = info_.target.src[k] & 7;
            if (s == k || info_.now.level[s] < 0.03f) continue;
            g.setColour(t.accent2.withAlpha(0.35f));
            g.drawArrow(juce::Line<float>(pt(s), pt(k)), 1.4f, 7.0f, 7.0f);
        }
        for (int k = swarm::kMaxVoices - 1; k >= 0; --k)
        {
            const float lv = info_.now.level[k];
            if (lv < 0.03f) continue;
            const auto c = pt(k);
            const float r = 6.0f + 12.0f * lv;
            const juce::Colour col = k == 0 ? juce::Colours::white : t.accent;
            g.setColour(col.withAlpha(0.35f + 0.6f * lv));
            g.fillEllipse(c.x - r, c.y - r, 2.0f * r, 2.0f * r);
        }
        g.setColour(t.muted);
        g.setFont(ui::font(12.0f, true));
        g.drawText("LEFT / RIGHT = STEREO   UP / DOWN = PITCH   ARROWS = WHO MODULATES WHOM   WHITE = THE ROOT",
                   in.removeFromBottom(14.0f).translated(0, 10.0f), juce::Justification::centredLeft);
    }
private:
    HelixProcessor& proc_;
    SwarmInfo info_;
};

} // namespace mutatorx

// One mutator page: power, screen, rows of settings, the clock row and the buttons.
class NewMutatorPanel : public PanelFrame
{
public:
    struct Spec
    {
        const char* title; int mutator; int onParam;
        std::vector<int> combos;                // first row: combos (target, mode, style ...)
        std::vector<int> row1, row2;            // knobs
        std::vector<std::pair<int, const char*>> toggles;
        int clock, rate, div, every, chance, freeze, seed;
    };
    NewMutatorPanel(Page& pg, Spec s, std::unique_ptr<juce::Component> view, std::function<void()> refresh)
        : PanelFrame(s.title), page_(pg), spec_(std::move(s)), refresh_(std::move(refresh))
    {
        setPower(std::make_unique<ParamToggle>(pg.proc, spec_.onParam));
        view_ = pg.own(std::move(view), this);
        for (int p : spec_.combos) combos_.push_back(pg.combo(p, this));
        for (int p : spec_.row1) row1_.push_back(pg.knob(p, this));
        for (int p : spec_.row2) row2_.push_back(pg.knob(p, this));
        for (auto& [p, name] : spec_.toggles) toggles_.push_back(pg.toggle(p, this, name));
        clock_ = pg.combo(spec_.clock, this, "Clock");
        every_ = pg.combo(spec_.every, this, "Every");
        div_ = pg.combo(spec_.div, this, "Div");
        rate_ = pg.knob(spec_.rate, this, "Rate");
        chance_ = pg.knob(spec_.chance, this, "Chance");
        seed_ = pg.knob(spec_.seed, this, "Seed");
        freeze_ = pg.toggle(spec_.freeze, this, "Freeze");
        const int m = spec_.mutator;
        auto cmd = [this, m](int c) { return [this, m, c] { page_.proc.engine().mutatorCommand(m, c); }; };
        for (auto [text, c] : {std::pair<const char*, int>{"STEP", MCMD_STEP}, {"BACK", MCMD_BACK}, {"RESET", MCMD_RESET}})
        {
            auto* b = buttons_.add(new juce::TextButton(text));
            b->onClick = cmd(c);
            addAndMakeVisible(b);
        }
        auto* all = buttons_.add(new juce::TextButton("MUTATE ALL"));
        all->setTooltip("Every mutator that is on makes one move now");
        all->onClick = [this] { page_.proc.engine().mutateAll(); };
        addAndMakeVisible(all);
    }
    void resized() override
    {
        PanelFrame::resized();
        auto c = content();
        view_->setBounds(c.removeFromTop(250));
        c.removeFromTop(6);
        const int rh = (c.getHeight() - 44) / 3;
        auto r1 = c.removeFromTop(rh);
        for (auto* cb : combos_) cb->setBounds(r1.removeFromLeft(150).withSizeKeepingCentre(140, 44));
        std::vector<juce::Component*> k1(row1_.begin(), row1_.end());
        layoutRow(r1, k1);
        auto r2 = c.removeFromTop(rh);
        if (!toggles_.empty())
        {
            auto tg = r2.removeFromRight(150);
            const int th = tg.getHeight() / (int)toggles_.size();
            for (auto* t : toggles_) t->setBounds(tg.removeFromTop(th).withSizeKeepingCentre(140, 24));
        }
        std::vector<juce::Component*> k2(row2_.begin(), row2_.end());
        layoutRow(r2, k2);
        auto r3 = c.removeFromTop(rh);
        clock_->setBounds(r3.removeFromLeft(150).withSizeKeepingCentre(140, 44));
        every_->setBounds(r3.removeFromLeft(120).withSizeKeepingCentre(110, 44));
        auto rr = r3.removeFromLeft(120);
        rate_->setBounds(rr);
        div_->setBounds(rr.withSizeKeepingCentre(112, 44));
        chance_->setBounds(r3.removeFromLeft(120));
        seed_->setBounds(r3.removeFromLeft(120));
        freeze_->setBounds(r3.removeFromLeft(150).withSizeKeepingCentre(130, 24));
        c.removeFromTop(6);
        auto br = c.removeFromTop(34);
        const int bw = br.getWidth() / buttons_.size();
        for (auto* b : buttons_) b->setBounds(br.removeFromLeft(bw).reduced(3, 2));
    }
    void tick()
    {
        refresh_();
        const int clk = page_.proc.engine().params().getInt(spec_.clock);
        div_->setVisible(clk == gen::CK_TEMPO);
        rate_->setVisible(clk != gen::CK_TEMPO);
        rate_->setEnabled(clk == gen::CK_FREE || clk == gen::CK_RANDOM);
    }
private:
    Page& page_;
    Spec spec_;
    std::function<void()> refresh_;
    juce::Component* view_;
    std::vector<ParamCombo*> combos_;
    std::vector<ParamKnob*> row1_, row2_;
    std::vector<ParamToggle*> toggles_;
    ParamCombo *clock_, *every_, *div_;
    ParamKnob *rate_, *chance_, *seed_;
    ParamToggle* freeze_;
    juce::OwnedArray<juce::TextButton> buttons_;
};

template <typename View>
class NewMutatorTab : public Page
{
public:
    NewMutatorTab(HelixProcessor& p, NewMutatorPanel::Spec spec) : Page(p)
    {
        auto v = std::make_unique<View>(p);
        View* raw = v.get();
        panel_ = own(std::make_unique<NewMutatorPanel>(*this, std::move(spec), std::move(v), [raw] { raw->refresh(); }));
    }
    void resized() override { panel_->setBounds(0, 0, 1184, 708); }
    void tick() override { Page::tick(); panel_->tick(); }
private:
    NewMutatorPanel* panel_;
};

inline std::unique_ptr<Page> makeVirusTab(HelixProcessor& p)
{
    NewMutatorPanel::Spec s{"Virus   (spectral infection)", MUT_VIRUS, P_VI_ON,
        {P_VI_TARGET, P_VI_MODE, P_VI_DNA, P_VI_COURSE},
        {P_VI_INFECT, P_VI_VAR, P_VI_INC, P_VI_REC, P_VI_PACE, P_VI_MIX},
        {P_VI_POS, P_VI_WIDTH, P_VI_RES, P_VI_MOTION, P_VI_PROTECT, P_VI_SMOOTH, P_VI_DAMP, P_VI_SPREAD, P_VI_COHERENCE, P_VI_MEMORY},
        {},
        P_VI_CLOCK, P_VI_RATE, P_VI_DIV, P_VI_EVERY, P_VI_CHANCE, P_VI_FREEZE, P_VI_SEED};
    return std::make_unique<NewMutatorTab<mutatorx::VirusView>>(p, std::move(s));
}

inline std::unique_ptr<Page> makeSporesTab(HelixProcessor& p)
{
    NewMutatorPanel::Spec s{"Spores   (grain cloud)", MUT_SPORES, P_SO_ON,
        {P_SO_SOURCE, P_SO_STYLE, P_SO_SYNC, P_SO_WINDOW, P_SO_CHORD},
        {P_SO_MIX, P_SO_SIZE, P_SO_DENSITY, P_SO_SCATTER, P_SO_PITCH, P_SO_WIDTH},
        {P_SO_REVERSE, P_SO_VAR, P_SO_SPRAY, P_SO_POSITION, P_SO_SCAN, P_SO_TONE, P_SO_LOFI, P_SO_DUCK, P_SO_FEEDBACK, P_SO_SMOOTH, P_SO_TAIL},
        {{P_SO_DORMANT, "Dormant"}},
        P_SO_CLOCK, P_SO_RATE, P_SO_DIV, P_SO_EVERY, P_SO_CHANCE, P_SO_FREEZE, P_SO_SEED};
    return std::make_unique<NewMutatorTab<mutatorx::SporesView>>(p, std::move(s));
}

inline std::unique_ptr<Page> makeSwarmTab(HelixProcessor& p)
{
    NewMutatorPanel::Spec s{"Swarm   (cross-modulating cluster)", MUT_SWARM, P_SW_ON,
        {P_SW_TARGET, P_SW_VOICES, P_SW_STYLE, P_SW_SCALE},
        {P_SW_MIX, P_SW_SPAN, P_SW_WAVE, P_SW_WARP, P_SW_CHAOS},
        {P_SW_RING, P_SW_GLIDE, P_SW_VAR},
        {},
        P_SW_CLOCK, P_SW_RATE, P_SW_DIV, P_SW_EVERY, P_SW_CHANCE, P_SW_FREEZE, P_SW_SEED};
    return std::make_unique<NewMutatorTab<mutatorx::SwarmView>>(p, std::move(s));
}
