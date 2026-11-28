// MUTATOR X: the MUTATOR page. One organism per wavetable oscillator: its DNA (Parent A = the oscillator's table at
// its WT position, Parent B picked here), how it evolves, its clock, the generation commands and the evolution
// recorder. Included by PluginEditor.cpp (uses its Page / PanelFrame / ModChip helpers).
#pragma once
#include "Displays.h"
#include "helix/Genetics.h"

namespace mutatorx {

using namespace helix;

// The organism's DNA on a MUTATOR screen: the first 64 harmonics as bars (dB), the ancestor outlined in colour B,
// the current generation filled in colour A, the bass-locked ones capped in white; the generation, the last
// mutation, drift and activity in big type.
class DnaView : public juce::Component
{
public:
    DnaView(HelixProcessor& p, int slot) : proc_(p), slot_(slot) {}
    void refresh()
    {
        const GeneticInfo gi = proc_.engine().geneticInfo(slot_);
        if (gi.active != last_.active || gi.generation != last_.generation || std::abs(gi.activity - last_.activity) > 0.01f)
        {
            last_ = gi;
            have_ = proc_.engine().geneticState(slot_, anc_, cur_, rng_);
            repaint();
        }
    }
    void paint(juce::Graphics& g) override
    {
        const Theme& t = theme();
        auto area = getLocalBounds().toFloat();
        drawDisplayBackground(g, area);
        auto in = area.reduced(14.0f, 10.0f);
        if (!last_.active || !have_)
        {
            g.setColour(t.muted);
            g.setFont(ui::font(18.0f, true));
            g.drawFittedText("GENETIC OFF\nSwitch the organism on: Parent A (this oscillator's table at WT Pos) is bred with Parent B, then evolves.",
                             in.toNearestInt(), juce::Justification::centred, 3);
            return;
        }
        // header: generation, mutation, drift / activity meters
        auto head = in.removeFromTop(34.0f);
        g.setColour(juce::Colours::white);
        g.setFont(ui::font(28.0f, true));
        g.drawText("GEN " + juce::String(last_.generation), head.removeFromLeft(180.0f), juce::Justification::centredLeft);
        g.setColour(t.accent2);
        g.setFont(ui::font(17.0f, true));
        const auto& names = choices::genMutation;
        const juce::String mut = last_.generation > 0 && last_.lastType > 0 && last_.lastType < (int)names.size()
                                     ? juce::String(names[(size_t)last_.lastType]).toUpperCase() : juce::String("ANCESTOR");
        g.drawText(mut, head.removeFromLeft(150.0f), juce::Justification::centredLeft);
        auto meter = [&](juce::Rectangle<float> r, const char* label, float v, juce::Colour c) {
            g.setColour(t.muted);
            g.setFont(ui::font(13.0f, true));
            g.drawText(label, r.removeFromLeft(62.0f), juce::Justification::centredLeft);
            auto bar = r.withSizeKeepingCentre(r.getWidth(), 8.0f);
            g.setColour(t.track);
            g.fillRoundedRectangle(bar, 3.0f);
            g.setColour(c);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, v)), 3.0f);
        };
        auto meters = head;
        meter(meters.removeFromTop(17.0f), "DRIFT", last_.drift, t.accent);
        meter(meters, "ACTIVITY", juce::jmin(1.0f, last_.activity * 4.0f), t.accent2);
        in.removeFromTop(6.0f);
        // bars
        constexpr int kShow = 64;
        float top = 1e-6f;
        for (int h = 1; h <= kShow; ++h) top = juce::jmax(top, anc_.amp[h], cur_.amp[h]);
        auto toY = [&](float a) {
            const float db = 20.0f * std::log10(juce::jmax(a / top, 1e-4f));   // -80 .. 0 dB
            return juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
        };
        const int lock = gen::lockHarmonics(proc_.engine().params().getInt(P_GA_LOCK + slot_ * (P_GB_ON - P_GA_ON)));
        const float bw = in.getWidth() / (float)kShow;
        for (int h = 1; h <= kShow; ++h)
        {
            const float x = in.getX() + (float)(h - 1) * bw;
            const float yc = toY(cur_.amp[h]), ya = toY(anc_.amp[h]);
            auto bar = juce::Rectangle<float>(x + 1.0f, in.getBottom() - yc * in.getHeight(), bw - 2.0f, yc * in.getHeight());
            g.setGradientFill(juce::ColourGradient(t.accent, 0.0f, in.getY(), t.accent.withAlpha(0.35f), 0.0f, in.getBottom(), false));
            g.fillRect(bar);
            g.setColour(t.accent2.withAlpha(0.9f));
            g.drawHorizontalLine((int)(in.getBottom() - ya * in.getHeight()), x + 1.0f, x + bw - 1.0f);
            if (h <= lock)
            {
                g.setColour(juce::Colours::white);
                g.fillRect(bar.withHeight(3.0f));
            }
        }
        g.setColour(t.muted);
        g.setFont(ui::font(12.0f, true));
        g.drawText("HARMONICS 1-64   FILLED = NOW   LINE = ANCESTOR   WHITE = BASS LOCK", in.removeFromBottom(14.0f).translated(0, 14.0f),
                   juce::Justification::centredLeft);
    }
private:
    HelixProcessor& proc_;
    int slot_;
    GeneticInfo last_;
    bool have_ = false;
    gen::Genome anc_, cur_;
    uint32_t rng_ = 1;
};

} // namespace mutatorx

// One organism (lives in PluginEditor.cpp's anonymous namespace: uses Page, PanelFrame, layoutRow).
class OrganismPanel : public PanelFrame
{
public:
    OrganismPanel(Page& pg, int slot)
        : PanelFrame(slot == 0 ? "Organism A  -  Osc A" : "Organism B  -  Osc B"), page_(pg), slot_(slot)
    {
        const int o = slot * (P_GB_ON - P_GA_ON);
        setPower(std::make_unique<ParamToggle>(pg.proc, P_GA_ON + o));
        dna_ = pg.own(std::make_unique<mutatorx::DnaView>(pg.proc, slot), this);
        parent_ = pg.combo(P_GA_PARENT + o, this, "Parent B");
        xmode_ = pg.combo(P_GA_XMODE + o, this, "Crossover");
        xamt_ = pg.knob(P_GA_XAMT + o, this, "Cross Amt");
        split_ = pg.knob(P_GA_SPLIT + o, this, "Split");
        seed_ = pg.knob(P_GA_SEED + o, this, "Seed");
        type_ = pg.combo(P_GA_TYPE + o, this, "Mutation");
        lock_ = pg.combo(P_GA_LOCK + o, this, "Bass Lock");
        evolve_ = pg.knob(P_GA_EVOLVE + o, this, "Evolve");
        stab_ = pg.knob(P_GA_STAB + o, this, "Stability");
        morph_ = pg.knob(P_GA_MORPH + o, this, "Gen Morph");
        clock_ = pg.combo(P_GA_CLOCK + o, this, "Evo Clock");
        div_ = pg.combo(P_GA_DIV + o, this, "Evo Div");
        rate_ = pg.knob(P_GA_RATE + o, this, "Evo Rate");
        maxgen_ = pg.knob(P_GA_MAXGEN + o, this, "Max Gens");
        every_ = pg.combo(slot == 0 ? P_GA_EVERY : P_GB_EVERY, this, "Every");
        chance_ = pg.knob(slot == 0 ? P_GA_CHANCE : P_GB_CHANCE, this, "Chance");
        every_->box().setTooltip("Every: only each Nth clock event breeds a generation");
        chance_->setTooltip("Chance: each clock event breeds with this probability");
        recall_ = pg.combo(P_GA_RECALL + o, this, "Recall");
        freeze_ = pg.toggle(P_GA_FREEZE + o, this, "Freeze");
        autocap_ = pg.toggle(P_GA_AUTOCAP + o, this, "Auto");
        parent_->box().setTooltip("Parent B: the other oscillator's table (at its WT Pos), this table's last frame, a built-in spectrum, or none");
        xmode_->box().setTooltip("How the child inherits: Blend (morph), Bands (A below Split, B above), Odd/Even, Alternate groups, Random genes, "
                                 "Envelope (A's detail, B's spectral envelope), Phase (B's phases), Dominant (the louder gene wins)");
        lock_->box().setTooltip("Bass lock: these harmonics keep the ancestor's level and phase exactly, so the sub never moves");
        recall_->box().setTooltip("Original: a saved sound starts its evolution again from generation 0. Frozen: it comes back exactly as saved");
        auto button = [this](const char* text, const char* tip, std::function<void()> fn) {
            auto* b = buttons_.add(new juce::TextButton(text));
            b->setTooltip(tip);
            b->onClick = std::move(fn);
            addAndMakeVisible(b);
            return b;
        };
        auto cmd = [this](int c) { return [this, c] { page_.proc.engine().geneticCommand(slot_, c); }; };
        button("STEP", "One generation now (also when frozen)", cmd(GC_STEP));
        button("BACK", "One generation back through the history", cmd(GC_BACK));
        button("RESET", "Back to generation 0 (the same seed evolves the same way again)", cmd(GC_RESET));
        button("CAPTURE", "Add the current generation to the evolution recorder", cmd(GC_CAPTURE));
        button("SAVE", "Save the captured generations as a wavetable (Wavetables/Genetic) for any synth", [this] { saveCapture(); });
        button("CLEAR", "Empty the evolution recorder", cmd(GC_CLEAR_CAPTURE));
        info_.setFont(ui::font(14.0f, true));
        info_.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(info_);
    }

    void resized() override
    {
        PanelFrame::resized();
        auto c = content();
        dna_->setBounds(c.removeFromTop(214));
        c.removeFromTop(6);
        const int rh = (c.getHeight() - 44) / 3;
        auto row = [&](juce::Rectangle<int> r, ParamCombo* a, ParamCombo* b, std::initializer_list<juce::Component*> rest) {
            const int cw = 138;
            a->setBounds(r.removeFromLeft(cw).withSizeKeepingCentre(cw - 8, 44));
            if (b) b->setBounds(r.removeFromLeft(cw).withSizeKeepingCentre(cw - 8, 44));
            layoutRow(r, rest);
        };
        row(c.removeFromTop(rh), parent_, xmode_, {xamt_, split_, seed_});
        row(c.removeFromTop(rh), type_, lock_, {evolve_, stab_, morph_});
        auto r3 = c.removeFromTop(rh);
        clock_->setBounds(r3.removeFromLeft(138).withSizeKeepingCentre(130, 44));
        every_->setBounds(r3.removeFromLeft(104).withSizeKeepingCentre(96, 44));
        const int kw = r3.getWidth() / 4;
        {   // Rate (Free / Random) and Div (Tempo) share a place
            auto rr = r3.removeFromLeft(kw);
            rate_->setBounds(rr);
            div_->setBounds(rr.withSizeKeepingCentre(kw - 4, 44));
        }
        chance_->setBounds(r3.removeFromLeft(kw));
        maxgen_->setBounds(r3.removeFromLeft(kw));
        recall_->setBounds(r3.removeFromTop(r3.getHeight() / 2 + 6).withSizeKeepingCentre(kw - 6, 44));
        freeze_->setBounds(r3.withSizeKeepingCentre(kw - 6, 24));
        c.removeFromTop(6);
        auto br = c.removeFromTop(34);
        info_.setBounds(br.removeFromRight(96));
        autocap_->setBounds(br.removeFromRight(64).withSizeKeepingCentre(62, 24));
        const int bw = br.getWidth() / buttons_.size();
        for (auto* b : buttons_) b->setBounds(br.removeFromLeft(bw).reduced(2, 2));
    }

    void tick()
    {
        dna_->refresh();
        const GeneticInfo gi = page_.proc.engine().geneticInfo(slot_);
        info_.setText(juce::String(gi.captured) + " FRAMES", juce::dontSendNotification);
        info_.setColour(juce::Label::textColourId, gi.captured > 0 ? theme().accent : theme().muted);
        // the divider only matters on the Tempo clock, the rate only on Free
        const int clk = page_.proc.engine().params().getInt(P_GA_CLOCK + slot_ * (P_GB_ON - P_GA_ON));
        div_->setVisible(clk == gen::CK_TEMPO);
        rate_->setVisible(clk != gen::CK_TEMPO);
        rate_->setEnabled(clk == gen::CK_FREE || clk == gen::CK_RANDOM);
    }

private:
    void saveCapture()
    {
        auto dir = HelixProcessor::userWavetableFolder().getChildFile("Genetic");
        dir.createDirectory();
        auto file = dir.getNonexistentChildFile(juce::String("Genetic ") + (slot_ == 0 ? "A " : "B ") +
                                                    juce::Time::getCurrentTime().formatted("%Y-%m-%d %H%M"), ".wav");
        std::string err;
        const bool ok = page_.proc.engine().exportGeneticCapture(slot_, file.getFullPathName().toStdString(), &err);
        if (ok) page_.proc.library().rescan();
        juce::AlertWindow::showMessageBoxAsync(ok ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, "MUTATOR X",
                                               ok ? "Saved " + file.getFileName() + " (Wavetables/Genetic): a standard 2048-sample wavetable."
                                                  : juce::String("Nothing saved: ") + err + ". Capture some generations first.");
    }
    Page& page_;
    int slot_;
    mutatorx::DnaView* dna_ = nullptr;
    ParamCombo *parent_, *xmode_, *type_, *lock_, *clock_, *div_, *recall_;
    ParamKnob *xamt_, *split_, *seed_, *evolve_, *stab_, *morph_, *rate_, *maxgen_, *chance_;
    ParamCombo* every_;
    ParamToggle *freeze_, *autocap_;
    juce::OwnedArray<juce::TextButton> buttons_;
    juce::Label info_;
};

class MutatorTab : public Page
{
public:
    explicit MutatorTab(HelixProcessor& p) : Page(p)
    {
        a_ = own(std::make_unique<OrganismPanel>(*this, 0));
        b_ = own(std::make_unique<OrganismPanel>(*this, 1));
        for (int s : {SRC_GEN_A_ACT, SRC_GEN_B_ACT, SRC_GEN_A_DRIFT, SRC_GEN_B_DRIFT})
            chips_.push_back(own(std::make_unique<ModChip>(s, modSourceShortName(s))));
        hint_.setText("Drag a genetic source onto any knob: mutation activity spikes on each new generation, drift is how far "
                      "the organism has wandered from its ancestor.", juce::dontSendNotification);
        hint_.setFont(ui::font(14.0f));
        hint_.setColour(juce::Label::textColourId, theme().muted);
        addAndMakeVisible(hint_);
    }
    void resized() override
    {
        a_->setBounds(0, 0, 588, 652);
        b_->setBounds(596, 0, 588, 652);
        auto strip = juce::Rectangle<int>(0, 660, 1184, 40);
        for (auto* c : chips_) c->setBounds(strip.removeFromLeft(120).withSizeKeepingCentre(112, 26));
        hint_.setBounds(strip.reduced(8, 0));
    }
    void tick() override
    {
        Page::tick();
        a_->tick();
        b_->tick();
    }
private:
    OrganismPanel *a_, *b_;
    std::vector<ModChip*> chips_;
    juce::Label hint_;
};
