// AVC Studio – Farben, Schriften und Look-and-Feel (dunkles Bühnen-Design)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace avc::ui
{
inline juce::String tr (const char* utf8) { return juce::String::fromUTF8 (utf8); }

namespace colours
{
    const juce::Colour background   { 0xff15181e };
    const juce::Colour panel        { 0xff1c2028 };
    const juce::Colour panelLight   { 0xff252a34 };
    const juce::Colour outline      { 0xff343b48 };
    const juce::Colour text         { 0xffe6e9ee };
    const juce::Colour textDim      { 0xff8b93a3 };
    const juce::Colour accent       { 0xff3d8bfd }; // Auswahl
    const juce::Colour go           { 0xff2ecc71 };
    const juce::Colour goDark       { 0xff1e8a4c };
    const juce::Colour panic        { 0xffe74c3c };
    const juce::Colour running      { 0xff2ecc71 };
    const juce::Colour preWait      { 0xfff1c40f };
    const juce::Colour paused       { 0xffe67e22 };
    const juce::Colour broken       { 0xffe74c3c };
    const juce::Colour loaded       { 0xff9b59b6 };
    const juce::Colour playhead     { 0xffffffff };
    const juce::Colour standbyRow   { 0xff22303f };
}

inline juce::Font monoFont (float h) { return juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, juce::Font::plain); }
inline juce::Font uiFont (float h, bool bold = false) { return juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain); }

// Zeitangabe wie in QLab: m:ss.cc bzw. h:mm:ss.cc
inline juce::String formatTime (double seconds, bool forceHours = false)
{
    if (! std::isfinite (seconds))
        return juce::String::fromUTF8 ("∞");
    const bool neg = seconds < 0.0;
    seconds = std::abs (seconds);
    const int total = (int) std::floor (seconds);
    const int cs = juce::jlimit (0, 99, (int) std::floor ((seconds - total) * 100.0 + 1e-6));
    const int h = total / 3600, m = (total / 60) % 60, s = total % 60;
    juce::String r;
    if (h > 0 || forceHours)
        r = juce::String::formatted ("%d:%02d:%02d.%02d", h, m, s, cs);
    else
        r = juce::String::formatted ("%02d:%02d.%02d", m, s, cs);
    return neg ? "-" + r : r;
}

// Eingabe „1:23.4“, „83.4“ oder „1:02:03“ → Sekunden; false bei Unsinn
inline bool parseTime (const juce::String& text, double& out)
{
    auto t = text.trim().replaceCharacter (',', '.');
    if (t.isEmpty()) { out = 0.0; return true; }
    if (t == juce::String::fromUTF8 ("∞") || t.equalsIgnoreCase ("inf")) { out = std::numeric_limits<double>::infinity(); return true; }
    juce::StringArray parts;
    parts.addTokens (t, ":", "");
    if (parts.size() > 3) return false;
    double v = 0.0;
    for (auto& p : parts)
    {
        if (! p.containsOnly ("0123456789.")) return false;
        v = v * 60.0 + p.getDoubleValue();
    }
    out = v;
    return true;
}

inline juce::String formatDb (double db)
{
    if (! std::isfinite (db) || db <= -150.0) return juce::String::fromUTF8 ("-∞");
    return juce::String (db, 1);
}

inline bool parseDb (const juce::String& text, double& out)
{
    auto t = text.trim().replaceCharacter (',', '.');
    if (t.isEmpty() || t == "-" || t == juce::String::fromUTF8 ("-∞") || t.equalsIgnoreCase ("-inf")) { out = -std::numeric_limits<double>::infinity(); return true; }
    if (! t.containsOnly ("+-0123456789.")) return false;
    double v = t.getDoubleValue();
    // QLab: vorzeichenlose Eingaben gelten als negativ
    if (! t.startsWithChar ('+') && ! t.startsWithChar ('-')) v = -std::abs (v);
    out = juce::jlimit (-150.0, 24.0, v);
    return true;
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        auto scheme = juce::LookAndFeel_V4::getDarkColourScheme();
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
        setColour (juce::TextEditor::backgroundColourId, colours::background);
        setColour (juce::TextEditor::outlineColourId, colours::outline);
        setColour (juce::TextEditor::focusedOutlineColourId, colours::accent);
        setColour (juce::ComboBox::backgroundColourId, colours::background);
        setColour (juce::ComboBox::outlineColourId, colours::outline);
        setColour (juce::TextButton::buttonColourId, colours::panelLight);
        setColour (juce::TextButton::buttonOnColourId, colours::accent);
        setColour (juce::TabbedButtonBar::tabOutlineColourId, colours::outline);
        setColour (juce::TabbedComponent::backgroundColourId, colours::panel);
        setColour (juce::TabbedComponent::outlineColourId, colours::outline);
        setColour (juce::ListBox::backgroundColourId, colours::background);
        setColour (juce::ScrollBar::thumbColourId, colours::outline.brighter (0.2f));
        setColour (juce::Label::textColourId, colours::text);
        setColour (juce::ToggleButton::textColourId, colours::text);
        setColour (juce::ToggleButton::tickColourId, colours::accent);
        setColour (juce::Slider::thumbColourId, colours::accent);
        setColour (juce::Slider::trackColourId, colours::accent.withAlpha (0.6f));
        setColour (juce::Slider::backgroundColourId, colours::background);
        setColour (juce::PopupMenu::backgroundColourId, colours::panel);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent);
        setColour (juce::AlertWindow::backgroundColourId, colours::panel);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override { return uiFont (juce::jmin (15.0f, (float) buttonHeight * 0.55f)); }
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
};
} // namespace avc::ui
