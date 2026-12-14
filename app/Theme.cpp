// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Theme.h"

#include "AvcFonts.h"

namespace avc::ui
{
namespace
{
    constexpr const char* kSans = "AVC Sans";
    constexpr const char* kMono = "AVC Mono";

    struct Typefaces
    {
        juce::Typeface::Ptr regular, medium, bold, italic, mono, monoBold;

        static Typefaces& get ()
        {
            static Typefaces t;
            return t;
        }

    private:
        Typefaces()
        {
            auto load = [] (const char* data, int size) { return juce::Typeface::createSystemTypefaceFor (data, (size_t) size); };
            regular = load (AvcFonts::FiraSansRegular_ttf, AvcFonts::FiraSansRegular_ttfSize);
            medium = load (AvcFonts::FiraSansMedium_ttf, AvcFonts::FiraSansMedium_ttfSize);
            bold = load (AvcFonts::FiraSansSemiBold_ttf, AvcFonts::FiraSansSemiBold_ttfSize);
            italic = load (AvcFonts::FiraSansItalic_ttf, AvcFonts::FiraSansItalic_ttfSize);
            mono = load (AvcFonts::JetBrainsMonoRegular_ttf, AvcFonts::JetBrainsMonoRegular_ttfSize);
            monoBold = load (AvcFonts::JetBrainsMonoBold_ttf, AvcFonts::JetBrainsMonoBold_ttfSize);
        }
    };
} // namespace

juce::Font uiFont (float height, Weight weight)
{
    const char* style = weight == Weight::Bold ? "Bold" : weight == Weight::Medium ? "Medium" : "Regular";
    return juce::FontOptions (kSans, style, height);
}

juce::Font monoFont (float height, bool bold)
{
    return juce::FontOptions (kMono, bold ? "Bold" : "Regular", height);
}

void drawCard (juce::Graphics& g, juce::Rectangle<float> r, float radius, juce::Colour fill)
{
    g.setColour (fill);
    g.fillRoundedRectangle (r, radius);
    // feine Lichtkante oben, dunkler Rand
    g.setColour (juce::Colours::white.withAlpha (0.035f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + radius, r.getRight() - radius);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
}

void drawCaption (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> r, juce::Justification j)
{
    g.setColour (colours::textFaint);
    g.setFont (uiFont (11.5f, Weight::Bold).withExtraKerningFactor (0.08f));
    g.drawText (text.toUpperCase(), r, j, true);
}

// ===================================================================== Look-and-Feel

LookAndFeel::LookAndFeel() { refreshColours(); }

void LookAndFeel::refreshColours()
{
    auto scheme = themeIsDark() ? juce::LookAndFeel_V4::getDarkColourScheme() : juce::LookAndFeel_V4::getLightColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, colours::background);
    scheme.setUIColour (ColourScheme::widgetBackground, colours::panelLight);
    scheme.setUIColour (ColourScheme::menuBackground, colours::panel);
    scheme.setUIColour (ColourScheme::outline, colours::outline);
    scheme.setUIColour (ColourScheme::defaultText, colours::text);
    scheme.setUIColour (ColourScheme::defaultFill, colours::accent);
    scheme.setUIColour (ColourScheme::highlightedText, juce::Colours::white);
    scheme.setUIColour (ColourScheme::highlightedFill, colours::accent);
    scheme.setUIColour (ColourScheme::menuText, colours::text);
    setColourScheme (scheme);

    setColour (juce::TextEditor::backgroundColourId, colours::field);
    setColour (juce::TextEditor::outlineColourId, colours::outline);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::accent);
    setColour (juce::TextEditor::textColourId, colours::text);
    setColour (juce::TextEditor::highlightColourId, colours::accent.withAlpha (0.4f));
    setColour (juce::CaretComponent::caretColourId, colours::accent);
    setColour (juce::ComboBox::backgroundColourId, colours::field);
    setColour (juce::ComboBox::outlineColourId, colours::outline);
    setColour (juce::ComboBox::textColourId, colours::text);
    setColour (juce::ComboBox::arrowColourId, colours::textDim);
    setColour (juce::TextButton::buttonColourId, colours::panelLight);
    setColour (juce::TextButton::buttonOnColourId, colours::accent);
    setColour (juce::TextButton::textColourOffId, colours::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::TabbedComponent::backgroundColourId, colours::panel);
    setColour (juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TabbedButtonBar::tabOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ListBox::backgroundColourId, colours::panel);
    setColour (juce::ScrollBar::thumbColourId, colours::outlineLight);
    setColour (juce::Label::textColourId, colours::text);
    setColour (juce::ToggleButton::textColourId, colours::text);
    setColour (juce::ToggleButton::tickColourId, colours::accent);
    setColour (juce::Slider::thumbColourId, colours::accent);
    setColour (juce::Slider::trackColourId, colours::accent.withAlpha (0.6f));
    setColour (juce::Slider::backgroundColourId, colours::field);
    setColour (juce::PopupMenu::backgroundColourId, colours::panelLight);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent);
    setColour (juce::PopupMenu::textColourId, colours::text);
    setColour (juce::PopupMenu::headerTextColourId, colours::textDim);
    setColour (juce::AlertWindow::backgroundColourId, colours::panel);
    setColour (juce::AlertWindow::textColourId, colours::text);
    setColour (juce::AlertWindow::outlineColourId, colours::outline);
    setColour (juce::DocumentWindow::textColourId, colours::text);
    setColour (juce::ResizableWindow::backgroundColourId, colours::background);
    setColour (juce::TooltipWindow::backgroundColourId, colours::panelLight);
    setColour (juce::TooltipWindow::textColourId, colours::text);
    setColour (juce::TooltipWindow::outlineColourId, colours::outlineLight);
}

juce::Typeface::Ptr LookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    auto& t = Typefaces::get();
    const auto name = f.getTypefaceName();
    const auto style = f.getTypefaceStyle();
    const bool bold = f.isBold() || style.containsIgnoreCase ("Bold");
    if (name == kMono || name == juce::Font::getDefaultMonospacedFontName())
        return bold ? t.monoBold : t.mono;
    if (name == kSans || name == juce::Font::getDefaultSansSerifFontName() || name == juce::Font::getDefaultSerifFontName())
    {
        if (bold) return t.bold;
        if (style.containsIgnoreCase ("Medium")) return t.medium;
        if (f.isItalic() || style.containsIgnoreCase ("Italic")) return t.italic;
        return t.regular;
    }
    return juce::LookAndFeel_V4::getTypefaceForFont (f);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    juce::Colour base = on ? b.findColour (juce::TextButton::buttonOnColourId) : bg;
    if (! b.isEnabled()) base = base.withMultipliedAlpha (0.5f);
    if (down) base = base.brighter (0.18f);
    else if (over) base = base.brighter (0.08f);
    g.setGradientFill (juce::ColourGradient (base.brighter (0.06f), 0.0f, r.getY(), base.darker (0.06f), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (juce::Colours::white.withAlpha (on ? 0.18f : 0.06f));
    g.drawHorizontalLine ((int) r.getY() + 1, r.getX() + 5.0f, r.getRight() - 5.0f);
    g.setColour (on ? base.brighter (0.3f) : colours::outlineLight.withAlpha (over ? 1.0f : 0.7f));
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

juce::Font LookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return uiFont (juce::jmin (15.0f, (float) h * 0.48f), Weight::Medium);
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    // Schalter im Stil moderner Bedienpulte
    auto r = b.getLocalBounds().toFloat();
    auto sw = r.removeFromLeft (36.0f).withSizeKeepingCentre (32.0f, 18.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? colours::accent : (over ? colours::panelHover : colours::field));
    g.fillRoundedRectangle (sw, 9.0f);
    g.setColour (on ? colours::accent.brighter (0.2f) : colours::outlineLight);
    g.drawRoundedRectangle (sw, 9.0f, 1.0f);
    auto knob = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ on ? sw.getRight() - 9.0f : sw.getX() + 9.0f, sw.getCentreY() });
    g.setColour (on ? juce::Colours::white : colours::textDim);
    g.fillEllipse (knob);
    if (b.getButtonText().isNotEmpty())
    {
        g.setColour (b.isEnabled() ? colours::text : colours::textFaint);
        g.setFont (uiFont (14.5f));
        g.drawText (b.getButtonText(), r.withTrimmedLeft (6.0f), juce::Justification::centredLeft, true);
    }
}

void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    g.setColour (e.isReadOnly() ? colours::panel : colours::field);
    g.fillRoundedRectangle (juce::Rectangle<float> (0, 0, (float) w, (float) h), 5.0f);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int w, int h, juce::TextEditor& e)
{
    const bool focus = e.hasKeyboardFocus (true) && ! e.isReadOnly();
    g.setColour (focus ? colours::accent : e.findColour (juce::TextEditor::outlineColourId));
    g.drawRoundedRectangle (juce::Rectangle<float> (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f), 5.0f, focus ? 1.6f : 1.0f);
}

void LookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (box.isEnabled() ? colours::field : colours::panel);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (box.hasKeyboardFocus (true) ? colours::accent : colours::outline);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    juce::Path arrow;
    const float cx = (float) w - 14.0f, cy = (float) h * 0.5f;
    arrow.startNewSubPath (cx - 4.0f, cy - 2.0f);
    arrow.lineTo (cx, cy + 2.5f);
    arrow.lineTo (cx + 4.0f, cy - 2.0f);
    g.setColour (colours::textDim);
    g.strokePath (arrow, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font LookAndFeel::getComboBoxFont (juce::ComboBox&) { return uiFont (14.5f); }

void LookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (8, 1, box.getWidth() - 30, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

int LookAndFeel::getTabButtonBestWidth (juce::TabBarButton& b, int)
{
    return juce::GlyphArrangement::getStringWidthInt (uiFont (14.0f, Weight::Medium), b.getButtonText()) + 32;
}

void LookAndFeel::drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat();
    const bool front = b.isFrontTab();
    const auto tint = b.getTabBackgroundColour();
    const bool tinted = tint.getAlpha() > 0 && tint != colours::panel && tint != colours::panelLight;
    if (front || over)
    {
        g.setColour (front ? colours::panelLight : colours::panelHover.withAlpha (0.6f));
        g.fillRoundedRectangle (r.reduced (2.0f, 4.0f), 6.0f);
    }
    if (front)
    {
        g.setColour (tinted ? tint.withAlpha (1.0f).brighter (0.4f) : colours::accent);
        g.fillRoundedRectangle (r.withTrimmedTop (r.getHeight() - 3.0f).reduced (10.0f, 0.0f), 1.5f);
    }
    g.setColour (front ? colours::text : (over ? colours::text.withAlpha (0.85f) : colours::textDim));
    g.setFont (uiFont (14.0f, front ? Weight::Bold : Weight::Medium));
    if (tinted)
    {
        g.setColour (tint.withAlpha (1.0f).brighter (0.5f).withAlpha (front ? 1.0f : 0.7f));
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ r.getX() + 12.0f, r.getCentreY() }));
        g.setColour (front ? colours::text : colours::textDim);
        g.drawText (b.getButtonText(), r.withTrimmedLeft (14.0f), juce::Justification::centred, true);
    }
    else
        g.drawText (b.getButtonText(), r, juce::Justification::centred, true);
}

void LookAndFeel::drawTabAreaBehindFrontButton (juce::TabbedButtonBar& bar, juce::Graphics& g, int w, int h)
{
    g.setColour (colours::outline);
    if (bar.isVertical()) return;
    g.drawHorizontalLine (h - 1, 0.0f, (float) w);
}

void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    juce::Rectangle<float> thumb = vertical ? juce::Rectangle<float> ((float) x + 2.0f, (float) thumbStart, (float) w - 4.0f, (float) thumbSize)
                                            : juce::Rectangle<float> ((float) thumbStart, (float) y + 2.0f, (float) thumbSize, (float) h - 4.0f);
    g.setColour (colours::outlineLight.withAlpha (down ? 1.0f : over ? 0.9f : 0.6f));
    g.fillRoundedRectangle (thumb, 3.0f);
}

void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int w, int h)
{
    g.fillAll (colours::panelLight);
    g.setColour (colours::outlineLight);
    g.drawRect (0, 0, w, h);
}

void LookAndFeel::drawMenuBarBackground (juce::Graphics& g, int w, int h, bool, juce::MenuBarComponent&)
{
    g.fillAll (colours::background);
    g.setColour (colours::outline);
    g.drawHorizontalLine (h - 1, 0.0f, (float) w);
}

void LookAndFeel::drawMenuBarItem (juce::Graphics& g, int w, int h, int, const juce::String& text, bool over, bool open, bool, juce::MenuBarComponent&)
{
    if (over || open)
    {
        g.setColour (open ? colours::accent.withAlpha (0.35f) : colours::panelHover);
        g.fillRoundedRectangle (juce::Rectangle<float> (2.0f, 3.0f, (float) w - 4.0f, (float) h - 6.0f), 4.0f);
    }
    g.setColour (colours::text.withAlpha (over || open ? 1.0f : 0.85f));
    g.setFont (uiFont (14.5f));
    g.drawText (text, 0, 0, w, h, juce::Justification::centred);
}

void LookAndFeel::drawStretchableLayoutResizerBar (juce::Graphics& g, int w, int h, bool vertical, bool over, bool dragging)
{
    g.setColour ((over || dragging) ? colours::accent.withAlpha (0.6f) : colours::outlineLight.withAlpha (0.6f));
    if (vertical) g.fillRoundedRectangle ((float) w * 0.5f - 1.0f, (float) h * 0.5f - 18.0f, 2.0f, 36.0f, 1.0f);
    else g.fillRoundedRectangle ((float) w * 0.5f - 18.0f, (float) h * 0.5f - 1.0f, 36.0f, 2.0f, 1.0f);
}

namespace
{
    // Tooltip-Text umbrechen (höchstens maxWidth breit); Größe und Zeichnen nutzen dasselbe Layout
    juce::TextLayout tooltipLayout (const juce::String& text, float maxWidth)
    {
        juce::AttributedString s;
        s.setJustification (juce::Justification::topLeft);
        s.setWordWrap (juce::AttributedString::byWord);
        s.append (text, uiFont (13.5f), colours::text);
        juce::TextLayout tl;
        tl.createLayoutWithBalancedLineLengths (s, maxWidth);
        return tl;
    }
    constexpr float kTipMaxWidth = 440.0f, kTipPadX = 9.0f, kTipPadY = 5.0f;
}

juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> screenPos, juce::Rectangle<int> parentArea)
{
    const auto tl = tooltipLayout (text, kTipMaxWidth);
    const int w = (int) std::ceil (tl.getWidth() + 2.0f * kTipPadX) + 1;
    const int h = (int) std::ceil (tl.getHeight() + 2.0f * kTipPadY) + 1;
    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6, w, h)
        .constrainedWithin (parentArea);
}

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int w, int h)
{
    g.setColour (colours::panelLight);
    g.fillRoundedRectangle (0.0f, 0.0f, (float) w, (float) h, 4.0f);
    g.setColour (colours::outlineLight);
    g.drawRoundedRectangle (0.5f, 0.5f, (float) w - 1.0f, (float) h - 1.0f, 4.0f, 1.0f);
    const auto tl = tooltipLayout (text, kTipMaxWidth);
    tl.draw (g, juce::Rectangle<float> (kTipPadX, kTipPadY, (float) w - 2.0f * kTipPadX, (float) h - 2.0f * kTipPadY));
}
} // namespace avc::ui

// ===================================================================== Dunkel / Hell
namespace avc::ui
{
namespace
{
bool darkNow = true;

struct Palette { juce::Colour v[22]; };
Palette snapshot()
{
    using namespace colours;
    return { { background, panel, panelLight, panelHover, field, outline, outlineLight, text, textDim, textFaint, accent, go, goDark,
               panic, running, preWait, paused, broken, loaded, playhead, standbyRow, juce::Colour() } };
}
void assign (const Palette& p)
{
    using namespace colours;
    background = p.v[0]; panel = p.v[1]; panelLight = p.v[2]; panelHover = p.v[3]; field = p.v[4]; outline = p.v[5]; outlineLight = p.v[6];
    text = p.v[7]; textDim = p.v[8]; textFaint = p.v[9]; accent = p.v[10]; go = p.v[11]; goDark = p.v[12]; panic = p.v[13]; running = p.v[14];
    preWait = p.v[15]; paused = p.v[16]; broken = p.v[17]; loaded = p.v[18]; playhead = p.v[19]; standbyRow = p.v[20];
}
Palette darkPalette()
{
    return { { juce::Colour (0xff121212), juce::Colour (0xff1b1b1c), juce::Colour (0xff242426), juce::Colour (0xff2e2e31), juce::Colour (0xff141415),
               juce::Colour (0xff2f2f32), juce::Colour (0xff404044), juce::Colour (0xffececec), juce::Colour (0xff9c9c9f), juce::Colour (0xff67676b),
               juce::Colour (0xffff8a1f), juce::Colour (0xffff8a1f), juce::Colour (0xffd9620b), juce::Colour (0xffef4444), juce::Colour (0xffffb35c),
               juce::Colour (0xfffacc15), juce::Colour (0xff60a5fa), juce::Colour (0xffef4444), juce::Colour (0xffa78bfa), juce::Colour (0xffffffff),
               juce::Colour (0xff2a2118), juce::Colour() } };
}
Palette lightPalette()
{
    return { { juce::Colour (0xfff2f2f4), juce::Colour (0xffffffff), juce::Colour (0xffe9e9ed), juce::Colour (0xffdcdce1), juce::Colour (0xffffffff),
               juce::Colour (0xffd2d2d8), juce::Colour (0xffb9b9c1), juce::Colour (0xff1c1c1e), juce::Colour (0xff5f5f66), juce::Colour (0xff8e8e96),
               juce::Colour (0xffe86f00), juce::Colour (0xfff07800), juce::Colour (0xffc25500), juce::Colour (0xffdc2626), juce::Colour (0xffd9780f),
               juce::Colour (0xffb88a00), juce::Colour (0xff2563eb), juce::Colour (0xffdc2626), juce::Colour (0xff7c3aed), juce::Colour (0xff1c1c1e),
               juce::Colour (0xfffdebd6), juce::Colour() } };
}

juce::File modeFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AVC Studio").getChildFile ("darstellung.txt");
}

// Farben, die Fenster beim Aufbau selbst gesetzt haben (z. B. Beschriftungen), auf die neue Palette umstellen
void remap (juce::Component& c, const Palette& from, const Palette& to)
{
    static const int ids[] = {
        juce::Label::textColourId, juce::Label::backgroundColourId, juce::ListBox::backgroundColourId, juce::ListBox::outlineColourId,
        juce::TextEditor::backgroundColourId, juce::TextEditor::textColourId, juce::TextEditor::outlineColourId,
        juce::TextButton::buttonColourId, juce::TextButton::buttonOnColourId, juce::TextButton::textColourOffId, juce::TextButton::textColourOnId,
        juce::ToggleButton::textColourId, juce::ToggleButton::tickColourId, juce::ComboBox::backgroundColourId, juce::ComboBox::textColourId,
        juce::Slider::thumbColourId, juce::Slider::trackColourId, juce::Slider::backgroundColourId, juce::Slider::textBoxOutlineColourId,
        juce::ResizableWindow::backgroundColourId, juce::TabbedComponent::backgroundColourId, juce::ScrollBar::thumbColourId };
    for (int id : ids)
    {
        if (! c.isColourSpecified (id)) continue;
        const auto cur = c.findColour (id);
        for (int i = 0; i < 21; ++i)
            if (cur == from.v[i]) { c.setColour (id, to.v[i]); break; }
    }
    for (auto* ch : c.getChildren()) remap (*ch, from, to);
}
}

bool themeIsDark() { return darkNow; }

void applyTheme (bool dark)
{
    darkNow = dark;
    assign (dark ? darkPalette() : lightPalette());
}

ThemeMode loadThemeMode()
{
    const auto t = modeFile().loadFileAsString().trim();
    return t == "hell" ? ThemeMode::Light : t == "system" ? ThemeMode::System : ThemeMode::Dark;
}

void switchTheme (ThemeMode mode)
{
    const auto f = modeFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (mode == ThemeMode::Light ? "hell" : mode == ThemeMode::System ? "system" : "dunkel");
    const bool dark = mode == ThemeMode::System ? juce::Desktop::getInstance().isDarkModeActive() : mode == ThemeMode::Dark;
    if (dark == darkNow) return;
    const auto from = snapshot();
    applyTheme (dark);
    const auto to = snapshot();
    if (auto* laf = dynamic_cast<LookAndFeel*> (&juce::LookAndFeel::getDefaultLookAndFeel())) laf->refreshColours();
    auto& d = juce::Desktop::getInstance();
    for (int i = 0; i < d.getNumComponents(); ++i)
        if (auto* top = d.getComponent (i))
        {
            remap (*top, from, to);
            top->sendLookAndFeelChange();
            top->repaint();
        }
}
}
