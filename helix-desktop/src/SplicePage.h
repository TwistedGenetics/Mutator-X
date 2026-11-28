// MUTATOR X 0.2.0: the SPLICE / REPLAY page (the MUTATOR v1 mutators). Included by PluginEditor.cpp after
// MutatorPage.h (uses its Page / PanelFrame / layoutRow helpers).
//
//   SPLICE  - the target oscillator's single cycle cut into 2-32 slices that are reordered, reversed, dropped,
//             inverted or played at half / double speed, a little more each generation of its clock.
//   REPLAY  - record what the mutators do during one note and play it back the same on every key press.
//   MUTATIONS - how hard every mutator works (Normal / Mid / Crazy).
#pragma once
#include "Displays.h"
#include "helix/Splice.h"

namespace mutatorx {

// The slice pattern on a MUTATOR screen: the cycle drawn through the pattern (white, glowing) over the plain cycle
// (dim), slice boundaries, and each slice's source number / op underneath.
class SpliceView : public juce::Component
{
public:
    explicit SpliceView(HelixProcessor& p) : proc_(p) {}
    void refresh()
    {
        const SpliceInfo si = proc_.engine().spliceInfo();
        const int tgt = proc_.engine().params().getInt(P_SP_TARGET);
        const float pos = proc_.engine().liveNormalised(tgt == 0 ? P_A_POS : P_B_POS);
        if (si.active != info_.active || si.generation != info_.generation || si.slices != info_.slices || tgt != tgt_ ||
            std::abs(pos - pos_) > 0.004f || proc_.engine().uiTable(tgt).get() != table_)
        {
            info_ = si;
            tgt_ = tgt;
            pos_ = pos;
            auto t = proc_.engine().uiTable(tgt);
            table_ = t.get();
            cycle_.assign(512, 0.0f);
            if (t && t->numFrames() > 0)
            {
                const int f = t->numFrames() == 2 ? 1 : juce::jlimit(0, t->numFrames() - 1, juce::roundToInt(pos * (float)(t->numFrames() - 1)));
                const float* fr = t->frame(0, f);
                const int n = t->levelSize(0);
                for (int i = 0; i < 512; ++i) cycle_[(size_t)i] = fr[(size_t)((i * n) / 512)];
            }
            repaint();
        }
    }
    void paint(juce::Graphics& g) override
    {
        const Theme& t = theme();
        auto area = getLocalBounds().toFloat();
        drawDisplayBackground(g, area);
        auto in = area.reduced(16.0f, 10.0f);
        auto head = in.removeFromTop(34.0f);
        if (!info_.active)
        {
            g.setColour(t.muted);
            g.setFont(ui::font(20.0f, true));
            g.drawFittedText("SPLICE OFF\nSwitch it on: the target oscillator's cycle is cut into slices that are reordered, reversed, "
                             "dropped, inverted or sped up a little more on every tick of its clock.",
                             in.toNearestInt(), juce::Justification::centred, 4);
            return;
        }
        static const char* styles[] = {"MIXED", "SHUFFLE", "REVERSE", "STUTTER", "GATE", "INVERT", "SPEED"};
        g.setColour(juce::Colours::white);
        g.setFont(ui::font(28.0f, true));
        g.drawText("PATTERN " + juce::String(info_.generation), head.removeFromLeft(260.0f), juce::Justification::centredLeft);
        g.setColour(t.accent2);
        g.setFont(ui::font(18.0f, true));
        g.drawText(juce::String(info_.changed) + " OF " + juce::String(info_.slices) + " CHANGED", head.removeFromLeft(220.0f), juce::Justification::centredLeft);
        g.setColour(t.accent);
        g.drawText(info_.generation > 0 ? styles[juce::jlimit(0, 6, info_.lastStyle)] : "STRAIGHT", head, juce::Justification::centredRight);
        auto labels = in.removeFromBottom(28.0f);
        in.removeFromBottom(4.0f);
        const splice::Pattern& P = info_.pattern;
        const int n = juce::jmax(1, P.n);
        // slice boundaries
        g.setColour(t.displayGrid);
        for (int k = 1; k < n; ++k) { const float x = in.getX() + in.getWidth() * (float)k / (float)n; g.drawVerticalLine((int)x, in.getY(), in.getBottom()); }
        g.drawHorizontalLine((int)in.getCentreY(), in.getX(), in.getRight());
        auto read = [this](float q) { const int i = juce::jlimit(0, 511, (int)(q * 512.0f)); return cycle_.empty() ? 0.0f : cycle_[(size_t)i]; };
        auto trace = [&](bool spliced) {
            juce::Path p;
            for (int i = 0; i <= 600; ++i)
            {
                const float q = (float)i / 600.0f;
                const float y = spliced ? P.play(q, proc_.engine().params().get(P_SP_SMOOTH), read) : read(q);
                const float px = in.getX() + q * in.getWidth(), py = in.getCentreY() - y * in.getHeight() * 0.44f;
                if (i == 0) p.startNewSubPath(px, py); else p.lineTo(px, py);
            }
            return p;
        };
        g.setColour(t.accent2.withAlpha(0.35f));
        g.strokePath(trace(false), juce::PathStrokeType(1.4f));
        const juce::Path sp = trace(true);
        juce::DropShadow(t.accent.withAlpha(0.7f), 8, {0, 0}).drawForPath(g, sp);
        g.setColour(juce::Colours::white);
        g.strokePath(sp, juce::PathStrokeType(2.4f));
        // per-slice labels: source number and op (R reverse, - drop, +- invert, 1/2 half, x2 double)
        static const char* ops[] = {"", "R", "-", " +-", " 1/2", " x2"};
        const float sw = labels.getWidth() / (float)n;
        g.setFont(ui::font(n > 16 ? 11.0f : 15.0f, true));
        for (int k = 0; k < n; ++k)
        {
            const bool straight = P.src[k] == k && P.op[k] == 0;
            const juce::String txt = P.op[k] == splice::OP_DROP ? juce::String("-") : juce::String(P.src[k] + 1) + ops[juce::jlimit(0, 5, (int)P.op[k])];
            g.setColour(straight ? t.muted : t.accent);
            g.drawText(txt, juce::Rectangle<float>(labels.getX() + sw * (float)k, labels.getY(), sw, labels.getHeight()), juce::Justification::centred);
        }
    }
private:
    HelixProcessor& proc_;
    SpliceInfo info_;
    int tgt_ = -1;
    float pos_ = -1.0f;
    const Wavetable* table_ = nullptr;
    std::vector<float> cycle_;
};

// Replay status on a MUTATOR screen: OFF / ARMED / RECORDING / LOCKED, the recording's length and changes, and
// where playback is.
class ReplayView : public juce::Component
{
public:
    explicit ReplayView(HelixProcessor& p) : proc_(p) {}
    void refresh()
    {
        const ReplayInfo ri = proc_.engine().replayInfo();
        if (ri.on != ri_.on || ri.armed != ri_.armed || ri.recording != ri_.recording || ri.events != ri_.events ||
            std::abs(ri.position - ri_.position) > 0.01f || std::abs(ri.length - ri_.length) > 0.05f || ri.haveLastNote != ri_.haveLastNote)
        {
            ri_ = ri;
            repaint();
        }
    }
    void paint(juce::Graphics& g) override
    {
        const Theme& t = theme();
        auto area = getLocalBounds().toFloat();
        drawDisplayBackground(g, area);
        auto in = area.reduced(16.0f, 12.0f);
        const juce::Colour rec(0xffff5a46);   // red always means record
        juce::String state = "LIVE";
        juce::Colour c = t.muted;
        if (ri_.recording) { state = "RECORDING"; c = rec; }
        else if (ri_.armed) { state = "ARMED: PLAY A NOTE"; c = rec; }
        else if (ri_.on) { state = "LOCKED: REPLAYING"; c = t.accent; }
        g.setColour(c);
        g.setFont(ui::font(26.0f, true));
        g.drawText(state, in.removeFromTop(36.0f), juce::Justification::centredLeft);
        g.setColour(juce::Colours::white);
        g.setFont(ui::font(19.0f, true));
        g.drawText(ri_.on || ri_.recording ? juce::String(ri_.length, 1) + " s   " + juce::String(ri_.events) + " CHANGES"
                                           : juce::String(ri_.haveLastNote ? "LAST NOTE STORED: LOCK IT" : "EVERY NOTE IS STORED"),
                   in.removeFromTop(30.0f), juce::Justification::centredLeft);
        in.removeFromTop(10.0f);
        auto bar = in.removeFromTop(12.0f);
        g.setColour(t.track);
        g.fillRoundedRectangle(bar, 4.0f);
        if (ri_.on && ri_.length > 0.0f)
        {
            g.setColour(t.accent);
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, ri_.position / ri_.length)), 4.0f);
        }
        in.removeFromTop(10.0f);
        g.setColour(t.muted);
        g.setFont(ui::font(14.0f, true));
        g.drawFittedText("LOCK replays the last note's mutations on every key press. RECORD arms: the next note records "
                         "until its key goes up (or RECORD again).", in.toNearestInt(), juce::Justification::topLeft, 3);
    }
private:
    HelixProcessor& proc_;
    ReplayInfo ri_;
};

} // namespace mutatorx

class SplicePanel : public PanelFrame
{
public:
    explicit SplicePanel(Page& pg) : PanelFrame("Splice"), page_(pg)
    {
        setPower(std::make_unique<ParamToggle>(pg.proc, P_SP_ON));
        view_ = pg.own(std::make_unique<mutatorx::SpliceView>(pg.proc), this);
        target_ = pg.combo(P_SP_TARGET, this, "Target");
        slices_ = pg.combo(P_SP_SLICES, this, "Slices");
        style_ = pg.combo(P_SP_STYLE, this, "Style");
        chop_ = pg.knob(P_SP_CHOP, this, "Chop");
        smooth_ = pg.knob(P_SP_SMOOTH, this, "Smooth");
        mix_ = pg.knob(P_SP_MIX, this, "Mix");
        ret_ = pg.knob(P_SP_RETURN, this, "Return");
        glide_ = pg.knob(P_SP_GLIDE, this, "Glide");
        clock_ = pg.combo(P_SP_CLOCK, this, "Clock");
        every_ = pg.combo(P_SP_EVERY, this, "Every");
        div_ = pg.combo(P_SP_DIV, this, "Div");
        rate_ = pg.knob(P_SP_RATE, this, "Rate");
        chance_ = pg.knob(P_SP_CHANCE, this, "Chance");
        seed_ = pg.knob(P_SP_SEED, this, "Seed");
        lock1_ = pg.toggle(P_SP_LOCK1, this, "Lock 1st");
        freeze_ = pg.toggle(P_SP_FREEZE, this, "Freeze");
        chop_->setTooltip("Chop: how many slices change each generation");
        smooth_->setTooltip("Smooth: soft edges where slices don't join (Hard = clicky, rhythmic)");
        ret_->setTooltip("Return: altered slices drift back to straight");
        glide_->setTooltip("Glide: how long each new pattern takes to fade in");
        style_->box().setTooltip("Mixed, Shuffle (swap places), Reverse, Stutter (repeat the one before), Gate (drop out), Invert, Speed (half / double)");
        auto cmd = [this](int c) { return [this, c] { page_.proc.engine().spliceCommand(c); }; };
        for (auto [text, c] : {std::pair<const char*, int>{"STEP", SC_STEP}, {"BACK", SC_BACK}, {"STRAIGHT", SC_RESET}})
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
        view_->setBounds(c.removeFromTop(300));
        c.removeFromTop(8);
        const int rh = (c.getHeight() - 44) / 3;
        auto r1 = c.removeFromTop(rh);
        for (auto* cb : {target_, slices_, style_}) cb->setBounds(r1.removeFromLeft(140).withSizeKeepingCentre(132, 44));
        layoutRow(r1, {chop_, smooth_});
        auto r2 = c.removeFromTop(rh);
        layoutRow(r2, {mix_, ret_, glide_, seed_});
        auto r3 = c.removeFromTop(rh);
        clock_->setBounds(r3.removeFromLeft(140).withSizeKeepingCentre(132, 44));
        every_->setBounds(r3.removeFromLeft(110).withSizeKeepingCentre(102, 44));
        const int kw = 110;
        auto rr = r3.removeFromLeft(kw);
        rate_->setBounds(rr);
        div_->setBounds(rr.withSizeKeepingCentre(kw - 6, 44));
        chance_->setBounds(r3.removeFromLeft(kw));
        auto tg = r3.removeFromLeft(130);
        lock1_->setBounds(tg.removeFromTop(tg.getHeight() / 2).withSizeKeepingCentre(120, 24));
        freeze_->setBounds(tg.withSizeKeepingCentre(120, 24));
        c.removeFromTop(8);
        auto br = c.removeFromTop(34);
        const int bw = br.getWidth() / buttons_.size();
        for (auto* b : buttons_) b->setBounds(br.removeFromLeft(bw).reduced(3, 2));
    }
    void tick()
    {
        view_->refresh();
        const int clk = page_.proc.engine().params().getInt(P_SP_CLOCK);
        div_->setVisible(clk == gen::CK_TEMPO);
        rate_->setVisible(clk != gen::CK_TEMPO);
        rate_->setEnabled(clk == gen::CK_FREE || clk == gen::CK_RANDOM);
    }
private:
    Page& page_;
    mutatorx::SpliceView* view_;
    ParamCombo *target_, *slices_, *style_, *clock_, *every_, *div_;
    ParamKnob *chop_, *smooth_, *mix_, *ret_, *glide_, *rate_, *chance_, *seed_;
    ParamToggle *lock1_, *freeze_;
    juce::OwnedArray<juce::TextButton> buttons_;
};

class ReplayPanel : public PanelFrame
{
public:
    explicit ReplayPanel(Page& pg) : PanelFrame("Replay"), page_(pg)
    {
        view_ = pg.own(std::make_unique<mutatorx::ReplayView>(pg.proc), this);
        timing_ = pg.combo(P_RP_TIMING, this, "Timing");
        play_ = pg.combo(P_RP_PLAY, this, "Play");
        sync_ = pg.combo(P_RP_SYNC, this, "Sync");
        until_ = pg.combo(P_RP_UNTIL, this, "Record until");
        timing_->box().setTooltip("As Played: the changes come back at the same times. Clock Steps: one change per tick of each mutator's clock");
        sync_->box().setTooltip("Off: the loop is as long as the recording. Otherwise that many beats at the host tempo");
        auto cmd = [this](int c) { return [this, c] { page_.proc.engine().replayCommand(c); }; };
        for (auto [text, c, tip] : {std::tuple<const char*, int, const char*>{"RECORD", RC_RECORD, "Arm: the next note records its mutations"},
                                    {"LOCK", RC_LOCK, "Replay the last note's mutations on every key (press again: live)"},
                                    {"LIVE", RC_OFF, "Replay off: the mutators go back to how they were and mutate live"},
                                    {"CLEAR", RC_CLEAR, "Forget the recording"}})
        {
            auto* b = buttons_.add(new juce::TextButton(text));
            b->setTooltip(tip);
            b->onClick = cmd(c);
            addAndMakeVisible(b);
        }
    }
    void resized() override
    {
        PanelFrame::resized();
        auto c = content();
        view_->setBounds(c.removeFromTop(190));
        c.removeFromTop(8);
        auto br = c.removeFromTop(40);
        const int bw = br.getWidth() / buttons_.size();
        for (auto* b : buttons_) b->setBounds(br.removeFromLeft(bw).reduced(3, 3));
        c.removeFromTop(8);
        auto r1 = c.removeFromTop(c.getHeight() / 2);
        timing_->setBounds(r1.removeFromLeft(r1.getWidth() / 2).withSizeKeepingCentre(170, 44));
        play_->setBounds(r1.withSizeKeepingCentre(170, 44));
        sync_->setBounds(c.removeFromLeft(c.getWidth() / 2).withSizeKeepingCentre(170, 44));
        until_->setBounds(c.withSizeKeepingCentre(170, 44));
    }
    void tick()
    {
        view_->refresh();
        const ReplayInfo ri = page_.proc.engine().replayInfo();
        buttons_[0]->setToggleState(ri.armed || ri.recording, juce::dontSendNotification);
        buttons_[1]->setToggleState(ri.on, juce::dontSendNotification);
    }
private:
    Page& page_;
    mutatorx::ReplayView* view_;
    ParamCombo *timing_, *play_, *sync_, *until_;
    juce::OwnedArray<juce::TextButton> buttons_;
};

class SpliceTab : public Page
{
public:
    explicit SpliceTab(HelixProcessor& p) : Page(p)
    {
        splice_ = own(std::make_unique<SplicePanel>(*this));
        replay_ = own(std::make_unique<ReplayPanel>(*this));
        mut_ = own(std::make_unique<PanelFrame>("Mutations   (every mutator)"));
        intensity_ = combo(P_MUT_INT, mut_, "Mutations");
        note_.setText("Normal: as set.\nMid: every mutator works harder, pulls back less, and now and then makes a wild move "
                      "(octave leap, hollow, tilt, scream, scramble).\nCrazy: big, fast, wild changes; Bass Lock is off.",
                      juce::dontSendNotification);
        note_.setFont(ui::font(15.0f));
        note_.setJustificationType(juce::Justification::topLeft);
        note_.setColour(juce::Label::textColourId, theme().text);
        mut_->addAndMakeVisible(note_);
    }
    void resized() override
    {
        splice_->setBounds(0, 0, 780, 708);
        replay_->setBounds(788, 0, 396, 452);
        mut_->setBounds(788, 460, 396, 248);
        auto c = mut_->content();
        intensity_->setBounds(c.removeFromTop(52).withSizeKeepingCentre(220, 44));
        c.removeFromTop(6);
        note_.setBounds(c);
    }
    void tick() override
    {
        Page::tick();
        splice_->tick();
        replay_->tick();
    }
private:
    SplicePanel* splice_;
    ReplayPanel* replay_;
    PanelFrame* mut_;
    ParamCombo* intensity_;
    juce::Label note_;
};
