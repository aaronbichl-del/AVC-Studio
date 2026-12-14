// AVC Studio – Farben, Schriften und Look-and-Feel (dunkles Bühnen-Design)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace avc::ui
{
// Bedienelemente (Knöpfe, Schalter, Klappmenüs, Regler) nehmen keinen Tastaturfokus: Sonst verstellt ↓ nach einem
// Klick ein Klappmenü statt den Playhead zu bewegen, und die Leertaste schaltet einen Schalter statt GO.
// Nur Textfelder behalten den Fokus.
inline void keepKeysForCueList (juce::Component& root)
{
    for (auto* c : root.getChildren())
    {
        if (dynamic_cast<juce::TextEditor*> (c) != nullptr)
            continue; // Textfelder behalten Fokus und Klickverhalten
        // Klick auf eine leere Fläche oder ein Bedienelement verschiebt den Fokus nicht
        // (JUCE gäbe ihn sonst an das erste Textfeld weiter)
        c->setMouseClickGrabsKeyboardFocus (false);
        if (dynamic_cast<juce::Button*> (c) != nullptr || dynamic_cast<juce::ComboBox*> (c) != nullptr
            || dynamic_cast<juce::Slider*> (c) != nullptr || dynamic_cast<juce::Viewport*> (c) != nullptr
            || dynamic_cast<juce::ListBox*> (c) != nullptr)
            c->setWantsKeyboardFocus (false);
        keepKeysForCueList (*c);
    }
}

// Nach Eingabe in ein Feld (Return/Esc) den Tastaturfokus an das Hauptfenster zurückgeben, damit Pfeiltasten
// und Leertaste wieder die Cue-Liste steuern (wie in QLab). Nimmt die oberste Komponente, die Fokus möchte.
inline void returnFocusToMain (juce::Component& from)
{
    juce::Component* target = nullptr;
    for (auto* c = from.getParentComponent(); c != nullptr; c = c->getParentComponent())
        if (c->getWantsKeyboardFocus()) target = c;
    if (target != nullptr && target->isShowing())
        target->grabKeyboardFocus();
}

inline juce::String tr (const char* utf8) { return juce::String::fromUTF8 (utf8); }

// Veränderbar: applyTheme (dunkel/hell) setzt alle Werte neu; gelesen wird beim Zeichnen
namespace colours
{
    // Flächen (von hinten nach vorne)
    inline juce::Colour background   { 0xff121212 }; // Fensterhintergrund
    inline juce::Colour panel        { 0xff1b1b1c }; // Karten
    inline juce::Colour panelLight   { 0xff242426 }; // erhobene Elemente, Knöpfe
    inline juce::Colour panelHover   { 0xff2e2e31 };
    inline juce::Colour field        { 0xff141415 }; // Eingabefelder
    inline juce::Colour outline      { 0xff2f2f32 };
    inline juce::Colour outlineLight { 0xff404044 };
    // Text
    inline juce::Colour text         { 0xffececec };
    inline juce::Colour textDim      { 0xff9c9c9f };
    inline juce::Colour textFaint    { 0xff67676b };
    // Signalfarben
    inline juce::Colour accent       { 0xffff8a1f };
    inline juce::Colour go           { 0xffff8a1f };
    inline juce::Colour goDark       { 0xffd9620b };
    inline juce::Colour panic        { 0xffef4444 };
    inline juce::Colour running      { 0xffffb35c };
    inline juce::Colour preWait      { 0xfffacc15 };
    inline juce::Colour paused       { 0xff60a5fa };
    inline juce::Colour broken       { 0xffef4444 };
    inline juce::Colour loaded       { 0xffa78bfa };
    inline juce::Colour playhead     { 0xffffffff };
    inline juce::Colour standbyRow   { 0xff2a2118 };
}

// Dunkle oder helle Darstellung (Standard: dunkles Bühnen-Design). switchTheme wirkt sofort auf alle offenen Fenster.
enum class ThemeMode { Dark, Light, System };
bool themeIsDark();
void applyTheme (bool dark);                  // nur die Farbwerte setzen (vor dem Aufbau der Fenster)
void switchTheme (ThemeMode mode);            // umschalten, Look-and-Feel und offene Fenster aktualisieren, Wahl speichern
ThemeMode loadThemeMode();                    // gespeicherte Wahl (Standard: dunkel)

// Eingebettete Schriften: Fira Sans (Oberfläche) und JetBrains Mono (Zeiten)
enum class Weight { Regular, Medium, Bold };
juce::Font uiFont (float height, Weight weight = Weight::Regular);
inline juce::Font uiFont (float height, bool bold) { return uiFont (height, bold ? Weight::Bold : Weight::Regular); }
juce::Font monoFont (float height, bool bold = false);

// Karte mit abgerundeten Ecken und feinem Rand
void drawCard (juce::Graphics&, juce::Rectangle<float>, float radius = 8.0f, juce::Colour fill = colours::panel);
// Kleine Überschrift in Großbuchstaben
void drawCaption (juce::Graphics&, const juce::String&, juce::Rectangle<int>, juce::Justification = juce::Justification::centredLeft);

// Zeitangabe wie in QLab: mm:ss.cc bzw. h:mm:ss.cc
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

// Tastenkürzel deutsch beschriftet, z. B. „Strg+Umschalt+P“, „Leertaste“, „Esc“
inline juce::String keyText (const juce::KeyPress& k)
{
    juce::String s;
    const auto m = k.getModifiers();
    if (m.isCtrlDown()) s << tr ("Strg+");
    if (m.isAltDown()) s << "Alt+";
    if (m.isShiftDown()) s << tr ("Umschalt+");
    using KP = juce::KeyPress;
    const int c = k.getKeyCode();
    static const std::pair<int, const char*> names[] = {
        { KP::spaceKey, "Leertaste" }, { KP::escapeKey, "Esc" }, { KP::returnKey, "Eingabe" }, { KP::tabKey, "Tab" },
        { KP::backspaceKey, "Rücktaste" }, { KP::deleteKey, "Entf" }, { KP::insertKey, "Einfg" },
        { KP::upKey, "↑" }, { KP::downKey, "↓" }, { KP::leftKey, "←" }, { KP::rightKey, "→" },
        { KP::pageUpKey, "Bild ↑" }, { KP::pageDownKey, "Bild ↓" }, { KP::homeKey, "Pos1" }, { KP::endKey, "Ende" } };
    for (auto& [code, name] : names)
        if (c == code) return s + tr (name);
    for (int i = 1; i <= 24; ++i)
        if (c == KP::F1Key + i - 1) return s + "F" + juce::String (i);
    const int pad[] = { KP::numberPad0, KP::numberPad1, KP::numberPad2, KP::numberPad3, KP::numberPad4,
                        KP::numberPad5, KP::numberPad6, KP::numberPad7, KP::numberPad8, KP::numberPad9 };
    for (int i = 0; i < 10; ++i)
        if (c == pad[i]) return s + "Num " + juce::String (i);
    return s + juce::String::charToString ((juce::juce_wchar) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) (c > 0 ? c : k.getTextCharacter())));
}

// Erklärtext plus Tastenkürzel („Startet den Standby-Cue  (Leertaste)“)
inline juce::String tipWithKeys (const juce::String& text, const juce::Array<juce::KeyPress>& keys)
{
    if (keys.isEmpty()) return text;
    juce::StringArray k;
    for (auto& key : keys) k.addIfNotAlreadyThere (keyText (key));
    return text + "  (" + k.joinIntoString (tr (" oder ")) + ")";
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void refreshColours();

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& bg, bool over, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;

    void fillTextEditorBackground (juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int w, int h, juce::TextEditor&) override;

    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    int getTabButtonBestWidth (juce::TabBarButton&, int tabDepth) override;
    void drawTabButton (juce::TabBarButton&, juce::Graphics&, bool over, bool down) override;
    void drawTabAreaBehindFrontButton (juce::TabbedButtonBar&, juce::Graphics&, int w, int h) override;
    void drawTabbedButtonBarBackground (juce::TabbedButtonBar&, juce::Graphics&) override {}

    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool down) override;
    int getDefaultScrollbarWidth () override { return 10; }

    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    juce::Font getPopupMenuFont () override { return uiFont (15.0f); }
    void drawMenuBarBackground (juce::Graphics&, int w, int h, bool, juce::MenuBarComponent&) override;
    juce::Font getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&) override { return uiFont (14.5f); }
    void drawMenuBarItem (juce::Graphics&, int w, int h, int index, const juce::String& text, bool over, bool open, bool, juce::MenuBarComponent&) override;

    void drawStretchableLayoutResizerBar (juce::Graphics&, int w, int h, bool vertical, bool over, bool dragging) override;
    juce::Font getLabelFont (juce::Label& l) override { return l.getFont(); }
    juce::Font getAlertWindowMessageFont () override { return uiFont (15.0f); }
    juce::Font getAlertWindowTitleFont () override { return uiFont (18.0f, Weight::Bold); }
    void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
};
} // namespace avc::ui
