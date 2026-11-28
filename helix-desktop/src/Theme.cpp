#include "Theme.h"
#include "BinaryData.h"

juce::Typeface::Ptr ui::typeface(bool bold)
{
    static juce::Typeface::Ptr medium = juce::Typeface::createSystemTypefaceFor(BinaryData::MontserratMedium_ttf, BinaryData::MontserratMedium_ttfSize);
    static juce::Typeface::Ptr heavy = juce::Typeface::createSystemTypefaceFor(BinaryData::MontserratBold_ttf, BinaryData::MontserratBold_ttfSize);
    return bold ? heavy : medium;
}

juce::Typeface::Ptr HelixLookAndFeel::getTypefaceForFont(const juce::Font& f) { return ui::typeface(f.isBold()); }

// MUTATOR X: the MUTATOR module's look. Matte black panel, navy screens, white bold type, and the module's theme
// pairs: colour A (values, the live wave, lit knobs) and colour B (modulation, second accents), exactly the
// module's Theme setting: Green->Blue (default), Orange->Gold, Purple->Pink, Cyan->Magenta, White->Blue.
// Amber is kept for warnings and clipping, coral for negative amounts.
static Theme mutatorTheme(const char* name, juce::uint32 a, juce::uint32 b)
{
    return {name, true,
            juce::Colour(0xff000000),   // bg: the panel (black casing, MUTATOR X 0.2.0)
            juce::Colour(0xff000000),   // panel: section plates (black, outlined by edge)
            juce::Colour(0xff121212),   // panel2: buttons, menus
            juce::Colour(0xff2e2e2e),   // edge
            juce::Colour(0xfff2f4f3),   // text
            juce::Colour(0xff9fb0c0),   // muted (the module screen's soft text)
            juce::Colour(a),            // accent = colour A
            juce::Colour(b),            // accent2 = colour B
            juce::Colour(b),            // mod = colour B
            juce::Colour(0xff1d2c40),   // waveBack
            juce::Colour(0xff1d2c40),   // track (the screen's navy track)
            juce::Colour(0xff081120),   // display: the navy screen
            juce::Colour(0xff16243a)};  // displayGrid
}
static const Theme kThemes[] = {
    mutatorTheme("Green > Blue", 0xff7ee08a, 0xff3fd0d8),
    mutatorTheme("Orange > Gold", 0xffff6e19, 0xffffcd3c),
    mutatorTheme("Purple > Pink", 0xff9646ff, 0xffff5faa),
    mutatorTheme("Cyan > Magenta", 0xff1edcff, 0xffff3cdc),
    mutatorTheme("White > Blue", 0xfff5f5f0, 0xff326eff),
};

static int g_theme = 0;
const Theme& theme() { return kThemes[g_theme]; }
int themeIndex() { return g_theme; }
void setThemeIndex(int i) { g_theme = juce::jlimit(0, numThemes() - 1, i); }
int numThemes() { return (int)(sizeof kThemes / sizeof kThemes[0]); }
const Theme& themeAt(int i) { return kThemes[juce::jlimit(0, numThemes() - 1, i)]; }

void HelixLookAndFeel::applyTheme()
{
    const Theme& t = theme();
    setColour(juce::ResizableWindow::backgroundColourId, t.bg);
    setColour(juce::Label::textColourId, t.text);
    setColour(juce::ComboBox::backgroundColourId, t.panel2);
    setColour(juce::ComboBox::textColourId, t.text);
    setColour(juce::ComboBox::outlineColourId, t.edge);
    setColour(juce::ComboBox::arrowColourId, t.muted);
    setColour(juce::PopupMenu::backgroundColourId, t.panel2);
    setColour(juce::PopupMenu::textColourId, t.text);
    setColour(juce::PopupMenu::headerTextColourId, t.muted);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, t.accent);
    setColour(juce::PopupMenu::highlightedTextColourId, t.dark ? t.bg : juce::Colours::white);
    setColour(juce::TextButton::buttonColourId, t.panel2);
    setColour(juce::TextButton::buttonOnColourId, t.accent);
    setColour(juce::TextButton::textColourOffId, t.text);
    setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    setColour(juce::ToggleButton::textColourId, t.text);
    setColour(juce::ListBox::backgroundColourId, t.panel2);
    setColour(juce::ListBox::outlineColourId, t.edge);
    setColour(juce::ScrollBar::thumbColourId, t.edge);
    setColour(juce::TextEditor::backgroundColourId, t.panel2);
    setColour(juce::TextEditor::textColourId, t.text);
    setColour(juce::TextEditor::outlineColourId, t.edge);
    setColour(juce::AlertWindow::backgroundColourId, t.panel);
    setColour(juce::AlertWindow::textColourId, t.text);
    setColour(juce::Slider::textBoxTextColourId, t.text);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

// Rotary knob: a track arc, the value arc (from the centre for bipolar knobs), a modulation range arc outside it
// (slider properties "modLo"/"modHi", normalised) and a live dot ("live", < 0 = none).
void HelixLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                                        juce::Slider& s)
{
    const Theme& t = theme();
    auto b = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(5.0f);
    const float r = juce::jmin(38.0f, juce::jmin(b.getWidth(), b.getHeight()) * 0.5f);   // MUTATOR encoders: one size
    const auto c = b.getCentre();
    const float ang = start + pos * (end - start);
    const float thick = juce::jmax(2.5f, r * 0.13f);

    // body: MUTATOR's lit RGB encoder under a clear knob. The shaft glows colour A, brighter as the value goes up;
    // the grip ring and a gloss highlight make it read as clear plastic (no pointer: the arc shows the value).
    const auto capR = juce::Rectangle<float>(c.x - r * 0.70f, c.y - r * 0.70f, r * 1.40f, r * 1.40f);
    {
        juce::Path capPath;
        capPath.addEllipse(capR);
        juce::DropShadow(juce::Colours::black.withAlpha(0.7f), juce::jmax(3, (int)(r * 0.22f)), {0, (int)juce::jmax(2.0f, r * 0.10f)})
            .drawForPath(g, capPath);
    }
    const float glow = s.isEnabled() ? 0.30f + 0.65f * pos : 0.06f;
    g.setColour(juce::Colour(0xff101010));
    g.fillEllipse(capR);
    g.setGradientFill(juce::ColourGradient(t.accent.withAlpha(0.95f * glow), c.x, c.y,
                                           t.accent.withAlpha(0.0f), c.x + r * 0.70f, c.y, true));
    g.fillEllipse(capR);
    {   // grip: 48 fine ridges round the rim
        juce::Graphics::ScopedSaveState ss(g);
        g.setColour(juce::Colours::white.withAlpha(0.10f));
        for (int k = 0; k < 48; ++k)
        {
            const float a = (float)k * juce::MathConstants<float>::twoPi / 48.0f;
            g.drawLine(c.x + std::sin(a) * r * 0.58f, c.y - std::cos(a) * r * 0.58f, c.x + std::sin(a) * r * 0.69f,
                       c.y - std::cos(a) * r * 0.69f, 1.0f);
        }
    }
    {   // the lit shaft seen through the cap
        const float sr = r * 0.20f;
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.9f * glow), c.x, c.y,
                                               t.accent.withAlpha(0.15f), c.x + sr, c.y, true));
        g.fillEllipse(c.x - sr, c.y - sr, sr * 2.0f, sr * 2.0f);
    }
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.28f), c.x, capR.getY(),
                                           juce::Colours::white.withAlpha(0.0f), c.x, c.y - r * 0.1f, false));
    g.fillEllipse(capR.reduced(r * 0.18f).withHeight(r * 0.5f));
    g.setColour(juce::Colours::white.withAlpha(0.22f));
    g.drawEllipse(capR, 1.0f);

    juce::Path track;
    track.addCentredArc(c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, start, end, true);
    g.setColour(t.track);
    g.strokePath(track, juce::PathStrokeType(thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool bipolar = s.getProperties().getWithDefault("bipolar", false);
    const float from = bipolar ? (start + end) * 0.5f : start;
    juce::Path val;
    val.addCentredArc(c.x, c.y, r - thick * 0.5f, r - thick * 0.5f, 0.0f, juce::jmin(from, ang), juce::jmax(from, ang), true);
    {
        juce::Path lit;
        juce::PathStrokeType(thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath(lit, val);
        if (s.isEnabled() && std::abs(ang - from) > 0.01f)
            juce::DropShadow(t.accent.withAlpha(0.75f), juce::jmax(4, (int)(thick * 1.6f)), {0, 0}).drawForPath(g, lit);
        g.setColour(s.isEnabled() ? t.accent : t.muted);
        g.fillPath(lit);
        juce::Path core;   // bright core along the arc
        juce::PathStrokeType(thick * 0.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath(core, val);
        if (s.isEnabled()) { g.setColour(t.accent.brighter(0.6f).withAlpha(0.8f)); g.fillPath(core); }
    }

    // modulation range (outside ring)
    const float lo = (float)(double)s.getProperties().getWithDefault("modLo", -1.0);
    const float hi = (float)(double)s.getProperties().getWithDefault("modHi", -1.0);
    if (lo >= 0.0f && hi >= 0.0f && std::abs(hi - lo) > 0.002f)
    {
        juce::Path m;
        const float rr = r + 2.5f;
        m.addCentredArc(c.x, c.y, rr, rr, 0.0f, start + lo * (end - start), start + hi * (end - start), true);
        g.setColour(t.mod);
        g.strokePath(m, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    const float live = (float)(double)s.getProperties().getWithDefault("live", -1.0);
    if (live >= 0.0f)
    {
        const float a = start + live * (end - start), rr = r + 2.5f;
        g.setColour(t.mod);
        g.fillEllipse(c.x + rr * std::sin(a) - 3.0f, c.y - rr * std::cos(a) - 3.0f, 6.0f, 6.0f);
    }

}

void HelixLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                                        juce::Slider::SliderStyle, juce::Slider& s)
{
    const Theme& t = theme();
    auto b = juce::Rectangle<float>((float)x, (float)y + h * 0.5f - 3.0f, (float)w, 6.0f);
    g.setColour(t.track);
    g.fillRoundedRectangle(b, 3.0f);
    const bool bipolar = s.getProperties().getWithDefault("bipolar", false);
    const float from = bipolar ? b.getCentreX() : b.getX();
    g.setColour(t.accent);
    g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmin(from, pos), b.getY(), std::abs(pos - from), b.getHeight()), 3.0f);
    g.setColour(t.text);
    g.fillEllipse(pos - 5.0f, b.getCentreY() - 5.0f, 10.0f, 10.0f);
}

void HelixLookAndFeel::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const Theme& t = theme();
    auto r = juce::Rectangle<float>(0, 0, (float)w, (float)h).reduced(0.5f);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff0e1a2c), 0.0f, r.getY(), t.display, 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle(r, 4.0f);
    g.setColour(box.hasKeyboardFocus(false) ? t.accent : t.edge);
    g.drawRoundedRectangle(r, 4.0f, 1.0f);
    juce::Path arrow;
    const float ax = (float)w - 11.0f, ay = (float)h * 0.5f;
    arrow.addTriangle(ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour(t.muted);
    g.fillPath(arrow);
}

juce::Font HelixLookAndFeel::getComboBoxFont(juce::ComboBox& b) { return ui::font(juce::jmin(13.5f, b.getHeight() * 0.6f), false); }

void HelixLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(4, 0, box.getWidth() - 20, box.getHeight());
    label.setFont(getComboBoxFont(box));
}

// MUTATOR panel buttons: a dark gradient cap with a grey rim; pressed / on = a green-dark fill and a colour-A rim.
void HelixLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const Theme& t = theme();
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    const bool on = b.getToggleState() || down;
    if (on)
    {
        juce::Path glowPath;
        glowPath.addRoundedRectangle(r, 5.0f);
        juce::DropShadow(t.accent.withAlpha(0.45f), 8, {0, 0}).drawForPath(g, glowPath);
        g.setGradientFill(juce::ColourGradient(t.accent.interpolatedWith(juce::Colour(0xff101010), 0.82f), 0.0f, r.getY(),
                                               t.accent.interpolatedWith(juce::Colour(0xff0a0a0a), 0.88f), 0.0f, r.getBottom(), false));
    }
    else
        g.setGradientFill(juce::ColourGradient(juce::Colour(over ? 0xff363636 : 0xff2e2e2e), 0.0f, r.getY(),
                                               juce::Colour(0xff171717), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle(r, 5.0f);
    g.setColour(juce::Colours::white.withAlpha(0.08f));
    g.drawHorizontalLine((int)r.getY() + 1, r.getX() + 4.0f, r.getRight() - 4.0f);
    g.setColour(on ? t.accent : t.edge);
    g.drawRoundedRectangle(r, 5.0f, on ? 1.4f : 1.0f);
}

juce::Font HelixLookAndFeel::getTextButtonFont(juce::TextButton&, int h) { return ui::font(juce::jmin(14.0f, h * 0.52f), true); }

// Power switch: a small round button with a lamp.
void HelixLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    const Theme& t = theme();
    auto r = b.getLocalBounds().toFloat();
    const bool on = b.getToggleState();
    const float d = juce::jmin(r.getHeight(), 16.0f);
    auto dot = juce::Rectangle<float>(r.getX() + 1.0f, r.getCentreY() - d / 2, d, d);
    if (on)
    {
        juce::Path lamp;
        lamp.addEllipse(dot);
        juce::DropShadow(t.accent.withAlpha(0.9f), 7, {0, 0}).drawForPath(g, lamp);
    }
    const juce::Colour lampCol = on ? t.accent : (over ? t.edge : t.track);
    g.setGradientFill(juce::ColourGradient(lampCol.brighter(0.6f), dot.getX() + d * 0.35f, dot.getY() + d * 0.3f,
                                           lampCol.darker(0.3f), dot.getRight(), dot.getBottom(), true));
    g.fillEllipse(dot);
    g.setColour(juce::Colours::black.withAlpha(0.5f));
    g.drawEllipse(dot, 1.0f);
    if (b.getButtonText().isNotEmpty())
    {
        g.setColour(on ? t.text : t.muted);
        g.setFont(ui::font(12.0f, true));
        g.drawText(b.getButtonText(), r.withTrimmedLeft(d + 6.0f), juce::Justification::centredLeft);
    }
}

void HelixLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int w, int h)
{
    const Theme& t = theme();
    g.fillAll(t.panel2);
    g.setColour(t.edge);
    g.drawRect(0, 0, w, h);
}

juce::Font HelixLookAndFeel::getPopupMenuFont() { return ui::font(15.0f); }

void HelixLookAndFeel::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical,
                                     int thumbStart, int thumbSize, bool, bool)
{
    const Theme& t = theme();
    auto r = vertical ? juce::Rectangle<int>(x + w / 2 - 3, thumbStart, 6, thumbSize) : juce::Rectangle<int>(thumbStart, y + h / 2 - 3, thumbSize, 6);
    g.setColour(t.edge);
    g.fillRoundedRectangle(r.toFloat(), 3.0f);
}
