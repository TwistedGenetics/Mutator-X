// MUTATOR X 0.3.0: the MITOSIS page (MUTATOR's third mutator). Included by PluginEditor.cpp after SplicePage.h.
//
// The target oscillator becomes a colony of up to 8 cells (copies of it, each with its own detune, stereo place and
// level) that divide, drift, pulse or scatter a little on each tick of the mitosis clock; Merge pulls them back to
// one centred cell; every cell glides to its new place.
#pragma once
#include "Displays.h"
#include "helix/Mitosis.h"

namespace mutatorx {

// The colony as MUTATOR draws it: a dish. Left-right = stereo position, up-down = pitch (the centre line is the
// played note), each cell a circle (the first, the anchor, in white), sliding to its new place at the Glide speed.
class DishView : public juce::Component
{
public:
    explicit DishView(HelixProcessor& p) : proc_(p) {}
    void refresh()
    {
        info_ = proc_.engine().mitosisInfo();
        repaint();
    }
    void paint(juce::Graphics& g) override
    {
        const Theme& t = theme();
        auto area = getLocalBounds().toFloat();
        drawDisplayBackground(g, area);
        auto in = area.reduced(16.0f, 10.0f);
        if (!info_.active)
        {
            g.setColour(t.muted);
            g.setFont(ui::font(20.0f, true));
            g.drawFittedText("MITOSIS OFF\nSwitch it on: the target oscillator splits into cells that divide, drift apart "
                             "and merge on a clock.", in.toNearestInt(), juce::Justification::centred, 4);
            return;
        }
        static const char* styles[] = {"MIXED", "DIVIDE", "DRIFT", "PULSE", "SCATTER"};
        const auto& P = proc_.engine().params();
        auto head = in.removeFromTop(34.0f);
        g.setColour(juce::Colours::white);
        g.setFont(ui::font(28.0f, true));
        g.drawText(juce::String(info_.cells) + (info_.cells == 1 ? " CELL" : " CELLS"), head.removeFromLeft(200.0f), juce::Justification::centredLeft);
        g.setColour(t.accent2);
        g.setFont(ui::font(18.0f, true));
        g.drawText("GEN " + juce::String(info_.generation) + "   " + (P.getInt(P_MT_TARGET) == 0 ? "OSC A" : "OSC B"),
                   head.removeFromLeft(240.0f), juce::Justification::centredLeft);
        const bool frozen = P.getBool(P_MT_FREEZE);
        g.setColour(frozen ? juce::Colour(0xffff7a66) : t.accent);
        const int st = info_.generation ? info_.lastStyle : P.getInt(P_MT_STYLE);
        g.drawText(frozen ? juce::String("FROZEN") : juce::String(styles[juce::jlimit(0, 4, st)]), head, juce::Justification::centredRight);
        in.removeFromTop(8.0f);
        // the dish
        float span = 0.25f;
        for (int i = 0; i < mitosis::kMaxCells; ++i) if (info_.now.lvl[i] > 0.05f) span = juce::jmax(span, std::abs(info_.now.det[i]));
        g.setColour(t.track);
        g.drawHorizontalLine((int)in.getCentreY(), in.getX() + 4.0f, in.getRight() - 4.0f);
        g.drawVerticalLine((int)in.getCentreX(), in.getY() + 3.0f, in.getBottom() - 3.0f);
        g.setColour(t.muted);
        g.setFont(ui::font(14.0f, true));
        g.drawText("L", in.withTrimmedLeft(4.0f).withTrimmedTop(in.getHeight() - 20.0f), juce::Justification::bottomLeft);
        g.drawText("R", in.withTrimmedRight(4.0f).withTrimmedTop(in.getHeight() - 20.0f), juce::Justification::bottomRight);
        g.drawText("+" + (span >= 1.0f ? juce::String(span, 1) + " st" : juce::String(juce::roundToInt(span * 100.0f)) + " c"),
                   in.withHeight(18.0f).withTrimmedRight(4.0f), juce::Justification::topRight);
        const float rx = in.getWidth() * 0.5f - 20.0f, ry = in.getHeight() * 0.5f - 16.0f;
        for (int i = mitosis::kMaxCells - 1; i >= 0; --i)
        {
            const float lv = info_.now.lvl[i];
            if (lv < 0.03f) continue;
            const float x = in.getCentreX() + info_.now.pan[i] * rx, y = in.getCentreY() - info_.now.det[i] / span * ry;
            const float rad = 7.0f + 10.0f * lv;
            const juce::Colour c = i == 0 ? juce::Colours::white : t.accent2;
            juce::Path cell;
            cell.addEllipse(x - rad, y - rad, 2.0f * rad, 2.0f * rad);
            juce::DropShadow(c.withAlpha(0.6f * lv), 10, {0, 0}).drawForPath(g, cell);
            g.setColour(c.withAlpha(0.35f + 0.65f * lv));
            g.fillPath(cell);
        }
        g.setColour(t.muted);
        g.setFont(ui::font(12.0f, true));
        g.drawText("LEFT / RIGHT = STEREO   UP / DOWN = PITCH (CENTRE = THE NOTE PLAYED)   WHITE = THE FIRST CELL",
                   in.removeFromBottom(14.0f).translated(0, 14.0f), juce::Justification::centredLeft);
    }
private:
    HelixProcessor& proc_;
    MitosisInfo info_;
};

} // namespace mutatorx

class MitosisPanel : public PanelFrame
{
public:
    explicit MitosisPanel(Page& pg) : PanelFrame("Mitosis"), page_(pg)
    {
        setPower(std::make_unique<ParamToggle>(pg.proc, P_MT_ON));
        dish_ = pg.own(std::make_unique<mutatorx::DishView>(pg.proc), this);
        target_ = pg.combo(P_MT_TARGET, this, "Target");
        cells_ = pg.combo(P_MT_CELLS, this, "Cells");
        style_ = pg.combo(P_MT_STYLE, this, "Style");
        spread_ = pg.knob(P_MT_SPREAD, this, "Spread");
        width_ = pg.knob(P_MT_WIDTH, this, "Width");
        merge_ = pg.knob(P_MT_MERGE, this, "Merge");
        glide_ = pg.knob(P_MT_GLIDE, this, "Glide");
        seed_ = pg.knob(P_MT_SEED, this, "Seed");
        clock_ = pg.combo(P_MT_CLOCK, this, "Clock");
        every_ = pg.combo(P_MT_EVERY, this, "Every");
        div_ = pg.combo(P_MT_DIV, this, "Div");
        rate_ = pg.knob(P_MT_RATE, this, "Rate");
        chance_ = pg.knob(P_MT_CHANCE, this, "Chance");
        oct_ = pg.toggle(P_MT_OCT, this, "Octaves");
        freeze_ = pg.toggle(P_MT_FREEZE, this, "Freeze");
        spread_->setTooltip("Spread: how far cells drift in pitch (up to 2 semitones)");
        width_->setTooltip("Width: how far cells spread across the stereo field");
        merge_->setTooltip("Merge: how hard cells are pulled back to one centred cell");
        glide_->setTooltip("Glide: how slowly cells move to their new places");
        style_->box().setTooltip("Divide (1 > 2 > 4 > 8, then merge), Drift (cells wander), Pulse (one cell, then many), "
                                 "Scatter (the colony jumps), Mixed");
        target_->box().setTooltip("The oscillator that becomes a colony (its cells replace its unison voices)");
        auto cmd = [this](int c) { return [this, c] { page_.proc.engine().mitosisCommand(c); }; };
        for (auto [text, c] : {std::pair<const char*, int>{"STEP", MC_STEP}, {"BACK", MC_BACK}, {"ONE CELL", MC_RESET}})
        {
            auto* b = buttons_.add(new juce::TextButton(text));
            b->onClick = cmd(c);
            addAndMakeVisible(b);
        }
    }
    void resized() override
    {
        PanelFrame::resized();
        auto c = content();
        dish_->setBounds(c.removeFromTop(330));
        c.removeFromTop(8);
        const int rh = (c.getHeight() - 44) / 2;
        auto r1 = c.removeFromTop(rh);
        for (auto* cb : {target_, cells_, style_}) cb->setBounds(r1.removeFromLeft(150).withSizeKeepingCentre(140, 44));
        layoutRow(r1, {spread_, width_, merge_, glide_, seed_});
        auto r2 = c.removeFromTop(rh);
        clock_->setBounds(r2.removeFromLeft(150).withSizeKeepingCentre(140, 44));
        every_->setBounds(r2.removeFromLeft(120).withSizeKeepingCentre(110, 44));
        auto rr = r2.removeFromLeft(120);
        rate_->setBounds(rr);
        div_->setBounds(rr.withSizeKeepingCentre(112, 44));
        chance_->setBounds(r2.removeFromLeft(120));
        auto tg = r2.removeFromLeft(150);
        oct_->setBounds(tg.removeFromTop(tg.getHeight() / 2).withSizeKeepingCentre(130, 24));
        freeze_->setBounds(tg.withSizeKeepingCentre(130, 24));
        c.removeFromTop(8);
        auto br = c.removeFromTop(34);
        const int bw = br.getWidth() / buttons_.size();
        for (auto* b : buttons_) b->setBounds(br.removeFromLeft(bw).reduced(3, 2));
    }
    void tick()
    {
        dish_->refresh();
        const int clk = page_.proc.engine().params().getInt(P_MT_CLOCK);
        div_->setVisible(clk == gen::CK_TEMPO);
        rate_->setVisible(clk != gen::CK_TEMPO);
        rate_->setEnabled(clk == gen::CK_FREE || clk == gen::CK_RANDOM);
    }
private:
    Page& page_;
    mutatorx::DishView* dish_;
    ParamCombo *target_, *cells_, *style_, *clock_, *every_, *div_;
    ParamKnob *spread_, *width_, *merge_, *glide_, *seed_, *rate_, *chance_;
    ParamToggle *oct_, *freeze_;
    juce::OwnedArray<juce::TextButton> buttons_;
};

class MitosisTab : public Page
{
public:
    explicit MitosisTab(HelixProcessor& p) : Page(p) { panel_ = own(std::make_unique<MitosisPanel>(*this)); }
    void resized() override { panel_->setBounds(0, 0, 1184, 708); }
    void tick() override { Page::tick(); panel_->tick(); }
private:
    MitosisPanel* panel_;
};
