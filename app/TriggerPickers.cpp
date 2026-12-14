// AVC Studio – Auslöser per Maus wählen: Taste, Uhrzeit, Timecode, MIDI, Wochentage
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "TriggerPickers.h"

#include <cmath>
#include <optional>

#include "ShowControl.h"

namespace avc::ui
{
namespace
{
    void closeCallout (juce::Component* c)
    {
        if (auto* box = c->findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
    }

    // Knopf in einem Raster; hervorgehoben, wenn ausgewählt
    void styleChoice (juce::TextButton& b)
    {
        b.setColour (juce::TextButton::buttonOnColourId, colours::accent.withAlpha (0.85f));
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        b.setWantsKeyboardFocus (false);
    }

    juce::Label& caption (juce::Label& l, const juce::String& text)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (uiFont (12.0f, Weight::Bold));
        l.setColour (juce::Label::textColourId, colours::textDim);
        return l;
    }

    juce::String two (int v) { return juce::String (v).paddedLeft ('0', 2); }

    juce::String noteName (int n) { return juce::MidiMessage::getMidiNoteName (n, true, true, 3); }

    // ---------------------------------------------------------------- Taste
    class KeyPicker : public juce::Component
    {
    public:
        explicit KeyPicker (std::function<void (const juce::String&)> p) : pick (std::move (p))
        {
            setWantsKeyboardFocus (true);
            for (auto* b : { &ctrl, &alt, &shift })
            {
                b->setClickingTogglesState (true);
                styleChoice (*b);
                b->onClick = [this] { refresh(); };
                addAndMakeVisible (*b);
            }
            ctrl.setTooltip (tr ("Strg zusammen mit der gewählten Taste"));
            alt.setTooltip (tr ("Alt zusammen mit der gewählten Taste"));
            shift.setTooltip (tr ("Umschalt zusammen mit der gewählten Taste"));

            using KP = juce::KeyPress;
            std::vector<std::pair<int, juce::String>> r;
            for (int i = 0; i < 12; ++i) r.push_back ({ KP::F1Key + i, "F" + juce::String (i + 1) });
            rows.push_back (r);
            r.clear();
            for (auto ch : juce::String ("1234567890")) r.push_back ({ (int) ch, juce::String::charToString (ch) });
            rows.push_back (r);
            for (auto line : { "QWERTZUIOP", "ASDFGHJKL", "YXCVBNM" })
            {
                r.clear();
                for (auto ch : juce::String (line)) r.push_back ({ (int) juce::CharacterFunctions::toLowerCase (ch), juce::String::charToString (ch) });
                rows.push_back (r);
            }
            r.clear();
            const int pad[] = { KP::numberPad0, KP::numberPad1, KP::numberPad2, KP::numberPad3, KP::numberPad4,
                                KP::numberPad5, KP::numberPad6, KP::numberPad7, KP::numberPad8, KP::numberPad9 };
            for (int i = 0; i < 10; ++i) r.push_back ({ pad[i], "Num " + juce::String (i) });
            rows.push_back (r);
            r.clear();
            r = { { KP::returnKey, tr ("Eingabe") }, { KP::tabKey, "Tab" }, { KP::insertKey, tr ("Einfg") }, { KP::homeKey, tr ("Pos1") },
                  { KP::endKey, tr ("Ende") }, { KP::pageUpKey, tr ("Bild ↑") }, { KP::pageDownKey, tr ("Bild ↓") } };
            rows.push_back (r);

            for (auto& row : rows)
                for (auto& [code, text] : row)
                {
                    auto b = std::make_unique<juce::TextButton> (text);
                    styleChoice (*b);
                    b->onClick = [this, code = code] { choose (juce::KeyPress (code, mods(), 0)); };
                    addAndMakeVisible (*b);
                    buttons.push_back ({ code, std::move (b) });
                }
            hint.setFont (uiFont (13.0f));
            hint.setColour (juce::Label::textColourId, colours::textDim);
            hint.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (hint);
            refresh();
            setSize (640, 380);
        }

        void parentHierarchyChanged () override
        {
            juce::Timer::callAfterDelay (60, [safe = juce::Component::SafePointer<KeyPicker> (this)] { if (safe) safe->grabKeyboardFocus(); });
        }
        void focusGained (FocusChangeType) override { repaint(); }
        void focusLost (FocusChangeType) override { repaint(); }

        bool keyPressed (const juce::KeyPress& k) override
        {
            if (k == juce::KeyPress::escapeKey) return false; // schließt das Fenster
            choose (k);
            return true;
        }

        void paint (juce::Graphics& g) override
        {
            auto box = captureArea.toFloat();
            const bool f = hasKeyboardFocus (false);
            g.setColour (colours::field);
            g.fillRoundedRectangle (box, 6.0f);
            g.setColour (f ? colours::accent : colours::outlineLight);
            juce::Path p;
            p.addRoundedRectangle (box.reduced (0.5f), 6.0f);
            const float dash[] = { 5.0f, 4.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (p, p, dash, 2);
            g.fillPath (p);
            g.setColour (f ? colours::text : colours::textDim);
            g.setFont (uiFont (15.0f, Weight::Medium));
            g.drawText (f ? tr ("Jetzt eine Taste drücken – oder unten anklicken")
                          : tr ("Hier klicken und eine Taste drücken – oder unten anklicken"),
                        captureArea, juce::Justification::centred);
        }
        void mouseDown (const juce::MouseEvent&) override { grabKeyboardFocus(); }

        void resized () override
        {
            auto r = getLocalBounds().reduced (12);
            captureArea = r.removeFromTop (44);
            r.removeFromTop (8);
            auto modRow = r.removeFromTop (28);
            for (auto* b : { &ctrl, &alt, &shift }) { b->setBounds (modRow.removeFromLeft (96)); modRow.removeFromLeft (6); }
            r.removeFromTop (8);
            hint.setBounds (r.removeFromBottom (22));
            const int rowH = (r.getHeight() - ((int) rows.size() - 1) * 4) / (int) rows.size();
            size_t i = 0;
            for (auto& row : rows)
            {
                auto line = r.removeFromTop (rowH);
                r.removeFromTop (4);
                const int w = (line.getWidth() - 11 * 4) / 12;
                const bool wide = row.size() <= 7; // Sondertasten breiter
                for (size_t k = 0; k < row.size(); ++k, ++i)
                {
                    buttons[i].second->setBounds (line.removeFromLeft (wide ? w * 12 / 7 : w));
                    line.removeFromLeft (4);
                }
            }
        }

    private:
        juce::ModifierKeys mods () const
        {
            int m = 0;
            if (ctrl.getToggleState()) m |= juce::ModifierKeys::ctrlModifier;
            if (alt.getToggleState()) m |= juce::ModifierKeys::altModifier;
            if (shift.getToggleState()) m |= juce::ModifierKeys::shiftModifier;
            return juce::ModifierKeys (m);
        }
        juce::String conflict (const juce::KeyPress& k) const { return keyInUse() ? keyInUse() (k) : juce::String(); }

        // belegte Tasten (mit den gewählten Zusatztasten) abblenden
        void refresh ()
        {
            for (auto& [code, b] : buttons)
            {
                const auto k = juce::KeyPress (code, mods(), 0);
                const auto c = conflict (k);
                b->setAlpha (c.isEmpty() ? 1.0f : 0.35f);
                b->setTooltip (c.isEmpty() ? keyText (k) : keyText (k) + tr (" ist belegt: ") + c);
            }
        }

        void choose (const juce::KeyPress& k)
        {
            const int code = k.getKeyCode();
            if (code == juce::KeyPress::spaceKey && ! k.getModifiers().isAnyModifierKeyDown())
            {
                hint.setText (tr ("Die Leertaste ist GO."), juce::dontSendNotification);
                hint.setColour (juce::Label::textColourId, colours::broken);
                return;
            }
            if (const auto c = conflict (k); c.isNotEmpty())
            {
                hint.setText (keyText (k) + tr (" ist schon belegt: ") + c, juce::dontSendNotification);
                hint.setColour (juce::Label::textColourId, colours::broken);
                return;
            }
            pick (k.getTextDescription());
            closeCallout (this);
        }

        std::function<void (const juce::String&)> pick;
        juce::TextButton ctrl { tr ("Strg") }, alt { "Alt" }, shift { tr ("Umschalt") };
        std::vector<std::vector<std::pair<int, juce::String>>> rows;
        std::vector<std::pair<int, std::unique_ptr<juce::TextButton>>> buttons;
        juce::Label hint { {}, tr ("Abgeblendete Tasten sind schon mit Befehlen belegt.") };
        juce::Rectangle<int> captureArea;
    };

    // ---------------------------------------------------------------- Uhrzeit
    class ClockPicker : public juce::Component
    {
    public:
        ClockPicker (double current, std::function<void (double)> p) : pick (std::move (p))
        {
            if (current >= 0.0)
            {
                const int s = (int) current;
                hour = s / 3600; minute = (s / 60) % 60; second = s % 60;
            }
            preview.setFont (uiFont (30.0f, Weight::Bold));
            preview.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (preview);
            addAndMakeVisible (caption (hourCaption, tr ("STUNDE")));
            addAndMakeVisible (caption (minuteCaption, tr ("MINUTE")));
            for (int i = 0; i < 24; ++i) addGridButton (hours, two (i), [this, i] { hour = i; refresh(); });
            for (int i = 0; i < 60; ++i) addGridButton (minutes, two (i), [this, i] { minute = i; refresh(); });
            for (int i = 0; i < 60; ++i) secondBox.addItem (two (i), i + 1);
            secondBox.onChange = [this] { second = secondBox.getSelectedId() - 1; refresh(); };
            secondBox.setTooltip (tr ("Sekunde"));
            addAndMakeVisible (secondBox);
            addAndMakeVisible (caption (secondCaption, tr ("SEKUNDE")));
            now.setTooltip (tr ("Aktuelle Uhrzeit plus eine Minute"));
            now.onClick = [this]
            {
                const auto t = juce::Time::getCurrentTime() + juce::RelativeTime::minutes (1);
                hour = t.getHours(); minute = t.getMinutes(); second = 0;
                refresh();
            };
            ok.onClick = [this] { pick (hour * 3600.0 + minute * 60.0 + second); closeCallout (this); };
            ok.setColour (juce::TextButton::buttonColourId, colours::accent.withAlpha (0.85f));
            ok.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
            for (auto* b : { &now, &ok }) addAndMakeVisible (*b);
            refresh();
            setSize (560, 440);
        }

        void resized () override
        {
            auto r = getLocalBounds().reduced (12);
            preview.setBounds (r.removeFromTop (44));
            r.removeFromTop (6);
            hourCaption.setBounds (r.removeFromTop (18));
            grid (hours, r.removeFromTop (4 * 30), 6);
            r.removeFromTop (8);
            minuteCaption.setBounds (r.removeFromTop (18));
            grid (minutes, r.removeFromTop (6 * 28), 10);
            r.removeFromTop (10);
            auto bottom = r.removeFromTop (30);
            secondCaption.setBounds (bottom.removeFromLeft (70));
            secondBox.setBounds (bottom.removeFromLeft (80));
            ok.setBounds (bottom.removeFromRight (130));
            bottom.removeFromRight (8);
            now.setBounds (bottom.removeFromRight (100));
        }

    private:
        void addGridButton (std::vector<std::unique_ptr<juce::TextButton>>& v, const juce::String& t, std::function<void()> fn)
        {
            auto b = std::make_unique<juce::TextButton> (t);
            styleChoice (*b);
            b->onClick = std::move (fn);
            addAndMakeVisible (*b);
            v.push_back (std::move (b));
        }
        static void grid (std::vector<std::unique_ptr<juce::TextButton>>& v, juce::Rectangle<int> r, int cols)
        {
            const int rowsN = ((int) v.size() + cols - 1) / cols;
            const int w = r.getWidth() / cols, h = r.getHeight() / rowsN;
            for (int i = 0; i < (int) v.size(); ++i)
                v[(size_t) i]->setBounds (juce::Rectangle<int> (r.getX() + (i % cols) * w, r.getY() + (i / cols) * h, w, h).reduced (2));
        }
        void refresh ()
        {
            preview.setText (two (hour) + ":" + two (minute) + ":" + two (second) + tr (" Uhr"), juce::dontSendNotification);
            for (int i = 0; i < 24; ++i) hours[(size_t) i]->setToggleState (i == hour, juce::dontSendNotification);
            for (int i = 0; i < 60; ++i) minutes[(size_t) i]->setToggleState (i == minute, juce::dontSendNotification);
            secondBox.setSelectedId (second + 1, juce::dontSendNotification);
        }

        std::function<void (double)> pick;
        int hour = 20, minute = 0, second = 0;
        juce::Label preview, hourCaption, minuteCaption, secondCaption;
        std::vector<std::unique_ptr<juce::TextButton>> hours, minutes;
        juce::ComboBox secondBox;
        juce::TextButton now { tr ("Jetzt") }, ok { tr ("Übernehmen") };
    };

    // ---------------------------------------------------------------- Timecode
    class TimecodePicker : public juce::Component, private juce::Timer
    {
    public:
        TimecodePicker (double current, std::function<juce::String()> rec, std::function<void (double)> p)
            : received (std::move (rec)), pick (std::move (p))
        {
            const auto tc = app::Timecode::fromSeconds (std::max (0.0, current), TimecodeFormat::Fps25);
            const int values[] = { tc.hours, tc.minutes, tc.seconds, tc.frames };
            const int limits[] = { 24, 60, 60, 25 };
            const char* names[] = { "STUNDE", "MINUTE", "SEKUNDE", "BILD" };
            for (int i = 0; i < 4; ++i)
            {
                for (int v = 0; v < limits[i]; ++v) boxes[i].addItem (two (v), v + 1);
                boxes[i].setSelectedId (values[i] + 1, juce::dontSendNotification);
                boxes[i].onChange = [this] { refresh(); };
                addAndMakeVisible (boxes[i]);
                addAndMakeVisible (caption (captions[i], tr (names[i])));
            }
            preview.setFont (monoFont (28.0f, true));
            preview.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (preview);
            take.setTooltip (tr ("Den gerade empfangenen Timecode (MTC oder LTC) eintragen"));
            take.onClick = [this]
            {
                auto parts = juce::StringArray::fromTokens (received(), ":;", "");
                if (parts.size() != 4 || parts[0].startsWith ("-")) return;
                for (int i = 0; i < 4; ++i) boxes[i].setSelectedId (juce::jlimit (0, boxes[i].getNumItems() - 1, parts[i].getIntValue()) + 1);
            };
            ok.onClick = [this]
            {
                const app::Timecode tc { boxes[0].getSelectedId() - 1, boxes[1].getSelectedId() - 1, boxes[2].getSelectedId() - 1, boxes[3].getSelectedId() - 1 };
                pick (tc.toSeconds (TimecodeFormat::Fps25));
                closeCallout (this);
            };
            ok.setColour (juce::TextButton::buttonColourId, colours::accent.withAlpha (0.85f));
            ok.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
            info.setFont (uiFont (12.5f));
            info.setColour (juce::Label::textColourId, colours::textDim);
            for (juce::Component* c : { (juce::Component*) &take, (juce::Component*) &ok, (juce::Component*) &info }) addAndMakeVisible (c);
            refresh();
            timerCallback();
            startTimerHz (5);
            setSize (440, 210);
        }

        void resized () override
        {
            auto r = getLocalBounds().reduced (12);
            preview.setBounds (r.removeFromTop (40));
            r.removeFromTop (6);
            auto caps = r.removeFromTop (18), row = r.removeFromTop (30);
            const int w = row.getWidth() / 4;
            for (int i = 0; i < 4; ++i)
            {
                captions[i].setBounds (caps.removeFromLeft (w));
                boxes[i].setBounds (row.removeFromLeft (w).reduced (3, 0));
            }
            r.removeFromTop (8);
            info.setBounds (r.removeFromTop (22));
            r.removeFromTop (6);
            auto bottom = r.removeFromTop (30);
            ok.setBounds (bottom.removeFromRight (130));
            bottom.removeFromRight (8);
            take.setBounds (bottom.removeFromRight (220));
        }

    private:
        void refresh ()
        {
            juce::StringArray p;
            for (auto& b : boxes) p.add (two (b.getSelectedId() - 1));
            preview.setText (p.joinIntoString (":"), juce::dontSendNotification);
        }
        void timerCallback () override
        {
            const auto r = received();
            const bool has = r.isNotEmpty() && ! r.startsWith ("-");
            take.setEnabled (has);
            info.setText (has ? tr ("Empfangen: ") + r : tr ("Kein Timecode empfangen (25 Bilder/s)"), juce::dontSendNotification);
        }

        std::function<juce::String()> received;
        std::function<void (double)> pick;
        juce::ComboBox boxes[4];
        juce::Label captions[4], preview, info;
        juce::TextButton take { tr ("Empfangenen Timecode übernehmen") }, ok { tr ("Übernehmen") };
    };

    // ---------------------------------------------------------------- MIDI
    class MidiPicker : public juce::Component
    {
    public:
        MidiPicker (const std::string& current, app::ShowControl& sc, std::function<void (const std::string&)> p)
            : control (sc), pick (std::move (p))
        {
            type.addItemList ({ tr ("Note an"), tr ("Controller (CC)"), tr ("Programmwechsel") }, 1);
            for (int ch = 1; ch <= 16; ++ch) channel.addItem (tr ("Kanal ") + juce::String (ch), ch);
            value.addItem (tr ("beliebiger Wert"), 1);
            for (int v = 0; v < 128; ++v) value.addItem (juce::String (v), v + 2);
            type.onChange = [this] { fillNumbers(); refresh(); };
            for (auto* b : { &channel, &number, &value }) b->onChange = [this] { refresh(); };

            // gespeicherten Auslöser übernehmen („note 1 60“, „cc 1 7 127“, „pc 1 5“)
            juce::StringArray t;
            t.addTokens (juce::String::fromUTF8 (current.c_str()).toLowerCase(), " ", "");
            t.removeEmptyStrings();
            type.setSelectedId (t[0] == "cc" ? 2 : t[0] == "pc" ? 3 : 1, juce::dontSendNotification);
            fillNumbers();
            channel.setSelectedId (t.size() >= 2 ? juce::jlimit (1, 16, t[1].getIntValue()) : 1, juce::dontSendNotification);
            number.setSelectedId ((t.size() >= 3 ? juce::jlimit (0, 127, t[2].getIntValue()) : 60) + 1, juce::dontSendNotification);
            value.setSelectedId (t.size() >= 4 ? t[3].getIntValue() + 2 : 1, juce::dontSendNotification);

            const char* names[] = { "ART", "KANAL", "NUMMER", "WERT" };
            juce::ComboBox* boxes[] = { &type, &channel, &number, &value };
            for (int i = 0; i < 4; ++i)
            {
                addAndMakeVisible (*boxes[i]);
                addAndMakeVisible (caption (captions[i], tr (names[i])));
            }
            learn.setClickingTogglesState (true);
            styleChoice (learn);
            learn.setTooltip (tr ("Die nächste eingehende MIDI-Nachricht (Note, Controller, Programmwechsel) übernehmen"));
            learn.onClick = [this] { setLearning (learn.getToggleState()); };
            ok.onClick = [this] { pick (triggerText().toStdString()); closeCallout (this); };
            ok.setColour (juce::TextButton::buttonColourId, colours::accent.withAlpha (0.85f));
            ok.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
            status.setFont (uiFont (13.0f));
            status.setColour (juce::Label::textColourId, colours::textDim);
            for (juce::Component* c : { (juce::Component*) &learn, (juce::Component*) &ok, (juce::Component*) &status }) addAndMakeVisible (c);
            refresh();
            setSize (560, 190);
        }
        ~MidiPicker() override { setLearning (false); }

        void resized () override
        {
            auto r = getLocalBounds().reduced (12);
            auto caps = r.removeFromTop (18), row = r.removeFromTop (30);
            const int widths[] = { 160, 110, 130, 0 };
            for (int i = 0; i < 4; ++i)
            {
                const int w = widths[i] > 0 ? widths[i] : row.getWidth();
                captions[i].setBounds (caps.removeFromLeft (w));
                (i == 0 ? type : i == 1 ? channel : i == 2 ? number : value).setBounds (row.removeFromLeft (w).reduced (3, 0));
            }
            r.removeFromTop (10);
            status.setBounds (r.removeFromTop (40));
            r.removeFromTop (6);
            auto bottom = r.removeFromTop (30);
            ok.setBounds (bottom.removeFromRight (130));
            bottom.removeFromRight (8);
            learn.setBounds (bottom.removeFromLeft (140));
        }

    private:
        void fillNumbers ()
        {
            const int sel = number.getSelectedId();
            number.clear (juce::dontSendNotification);
            const bool note = type.getSelectedId() == 1;
            for (int v = 0; v < 128; ++v) number.addItem (note ? juce::String (v) + "  (" + noteName (v) + ")" : juce::String (v), v + 1);
            number.setSelectedId (sel > 0 ? sel : 61, juce::dontSendNotification);
            value.setEnabled (type.getSelectedId() == 2);
        }
        juce::String triggerText () const
        {
            const int t = type.getSelectedId();
            juce::String s = (t == 2 ? "cc " : t == 3 ? "pc " : "note ") + juce::String (channel.getSelectedId()) + " " + juce::String (number.getSelectedId() - 1);
            if (t == 2 && value.getSelectedId() > 1) s << " " << (value.getSelectedId() - 2);
            return s;
        }
        void refresh ()
        {
            if (learn.getToggleState()) return;
            status.setText (tr ("Löst aus bei: ") + midiTriggerText (triggerText().toStdString()), juce::dontSendNotification);
            status.setColour (juce::Label::textColourId, colours::textDim);
        }
        void setLearning (bool on)
        {
            if (! on)
            {
                if (learning) control.midiLearn = nullptr;
                learning = false;
                learn.setToggleState (false, juce::dontSendNotification);
                refresh();
                return;
            }
            learning = true;
            status.setText (tr ("Warte auf MIDI … (Taste, Regler oder Programmwechsel am Gerät betätigen; "
                                "MIDI-Eingang unter Einstellungen → Show Control)"), juce::dontSendNotification);
            status.setColour (juce::Label::textColourId, colours::preWait);
            control.midiLearn = [safe = juce::Component::SafePointer<MidiPicker> (this)] (const juce::MidiMessage& m)
            {
                if (safe == nullptr) return;
                safe->channel.setSelectedId (m.getChannel(), juce::dontSendNotification);
                if (m.isNoteOn()) { safe->type.setSelectedId (1, juce::dontSendNotification); safe->fillNumbers(); safe->number.setSelectedId (m.getNoteNumber() + 1, juce::dontSendNotification); }
                else if (m.isController())
                {
                    safe->type.setSelectedId (2, juce::dontSendNotification); safe->fillNumbers();
                    safe->number.setSelectedId (m.getControllerNumber() + 1, juce::dontSendNotification);
                    // Taster senden meist 127 beim Drücken und 0 beim Loslassen: nur auf den Druck reagieren
                    safe->value.setSelectedId (m.getControllerValue() > 0 ? m.getControllerValue() + 2 : 1, juce::dontSendNotification);
                }
                else { safe->type.setSelectedId (3, juce::dontSendNotification); safe->fillNumbers(); safe->number.setSelectedId (m.getProgramChangeNumber() + 1, juce::dontSendNotification); }
                safe->setLearning (false);
            };
        }

        app::ShowControl& control;
        std::function<void (const std::string&)> pick;
        juce::ComboBox type, channel, number, value;
        juce::Label captions[4], status;
        juce::TextButton learn { tr ("Lernen") }, ok { tr ("Übernehmen") };
        bool learning = false;
    };

    // ---------------------------------------------------------------- Wochentage
    class WeekdayRow : public juce::Component
    {
    public:
        WeekdayRow (std::function<int()> g, std::function<void (int)> s) : get (std::move (g)), set (std::move (s))
        {
            const char* days[] = { "Mo", "Di", "Mi", "Do", "Fr", "Sa", "So" };
            for (int d = 0; d < 7; ++d)
            {
                auto& b = dayButtons[d];
                b.setButtonText (days[d]);
                b.setClickingTogglesState (true);
                styleChoice (b);
                b.onClick = [this] { commit(); };
                addAndMakeVisible (b);
            }
            const std::pair<juce::TextButton*, int> presets[] = { { &daily, 0x7F }, { &weekdays, 0x1F }, { &weekend, 0x60 } };
            for (auto [b, mask] : presets)
            {
                b->setWantsKeyboardFocus (false);
                b->onClick = [this, mask = mask] { set (mask); reload(); };
                addAndMakeVisible (*b);
            }
            daily.setTooltip (tr ("Jeden Tag"));
            weekdays.setTooltip (tr ("Montag bis Freitag"));
            weekend.setTooltip (tr ("Samstag und Sonntag"));
        }
        void reload ()
        {
            const int m = get();
            for (int d = 0; d < 7; ++d) dayButtons[d].setToggleState (((m >> d) & 1) != 0, juce::dontSendNotification);
        }
        void resized () override
        {
            auto r = getLocalBounds();
            for (auto& b : dayButtons) { b.setBounds (r.removeFromLeft (40)); r.removeFromLeft (3); }
            r.removeFromLeft (10);
            for (auto* b : { &daily, &weekdays, &weekend }) { b->setBounds (r.removeFromLeft (78)); r.removeFromLeft (4); }
        }

    private:
        void commit ()
        {
            int m = 0;
            for (int d = 0; d < 7; ++d) if (dayButtons[d].getToggleState()) m |= 1 << d;
            if (m == 0) { reload(); return; } // mindestens ein Tag
            set (m);
        }
        std::function<int()> get;
        std::function<void (int)> set;
        juce::TextButton dayButtons[7];
        juce::TextButton daily { tr ("Täglich") }, weekdays { tr ("Mo–Fr") }, weekend { tr ("Sa + So") };
    };
} // namespace

// ==================================================================== PickerProp

PickerProp::PickerProp (const juce::String& l, std::function<juce::String()> g, Maker m, std::function<void()> c,
                        const juce::String& placeholder, const juce::String& tooltip)
    : PropRow (l), get (std::move (g)), make (std::move (m)), clear (std::move (c))
{
    value.placeholder = placeholder;
    value.setTooltip (tooltip);
    value.onClick = [this] { open(); };
    value.setWantsKeyboardFocus (false);
    clearButton.setButtonText (juce::String::fromUTF8 ("×"));
    clearButton.setTooltip (tr ("Auslöser entfernen"));
    clearButton.setWantsKeyboardFocus (false);
    clearButton.onClick = [this] { if (clear) clear(); reload(); };
    addAndMakeVisible (value);
    addChildComponent (clearButton);
}

void PickerProp::reload ()
{
    value.text = get();
    value.repaint();
    clearButton.setVisible (clear != nullptr && value.text.isNotEmpty());
}

void PickerProp::setEditable (bool e)
{
    value.setEnabled (e);
    clearButton.setEnabled (e);
}

void PickerProp::layoutEditor (juce::Rectangle<int> r)
{
    r = r.reduced (0, 2);
    if (clear != nullptr)
    {
        clearButton.setBounds (r.removeFromRight (30));
        r.removeFromRight (4);
    }
    value.setBounds (r);
}

void PickerProp::open ()
{
    if (auto c = make())
        juce::CallOutBox::launchAsynchronously (std::move (c), value.getScreenBounds(), nullptr);
}

void PickerProp::ValueButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (down ? colours::panelHover : over ? colours::panelLight : colours::field);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (over ? colours::outlineLight : colours::outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    auto t = getLocalBounds().reduced (10, 0);
    // Pfeil rechts: hier öffnet sich eine Auswahl
    auto a = t.removeFromRight (12).toFloat().withSizeKeepingCentre (10.0f, 6.0f);
    juce::Path p;
    p.addTriangle (a.getX(), a.getY(), a.getRight(), a.getY(), a.getCentreX(), a.getBottom());
    g.setColour (colours::textDim);
    g.fillPath (p);
    const bool empty = text.isEmpty();
    g.setColour (! isEnabled() ? colours::textFaint : empty ? colours::textFaint : colours::text);
    g.setFont (uiFont (15.0f));
    g.drawText (empty ? placeholder : text, t, juce::Justification::centredLeft, true);
}

// ==================================================================== Fabriken

std::unique_ptr<juce::Component> makeKeyPicker (std::function<void (const juce::String&)> pick)
{
    return std::make_unique<KeyPicker> (std::move (pick));
}

std::unique_ptr<juce::Component> makeClockPicker (double current, std::function<void (double)> pick)
{
    return std::make_unique<ClockPicker> (current, std::move (pick));
}

std::unique_ptr<juce::Component> makeTimecodePicker (double current, std::function<juce::String()> received, std::function<void (double)> pick)
{
    return std::make_unique<TimecodePicker> (current, std::move (received), std::move (pick));
}

std::unique_ptr<juce::Component> makeMidiPicker (const std::string& current, app::ShowControl& control, std::function<void (const std::string&)> pick)
{
    return std::make_unique<MidiPicker> (current, control, std::move (pick));
}

std::unique_ptr<juce::Component> makeWeekdayRow (std::function<int()> get, std::function<void (int)> set, std::function<void()>& reloader)
{
    auto row = std::make_unique<WeekdayRow> (std::move (get), std::move (set));
    reloader = [safe = juce::Component::SafePointer<WeekdayRow> (row.get())] { if (safe) safe->reload(); };
    return row;
}

// ==================================================================== Anzeige

juce::String hotkeyText (const std::string& description)
{
    if (description.empty()) return {};
    const auto k = juce::KeyPress::createFromDescription (juce::String::fromUTF8 (description.c_str()));
    return k.isValid() ? keyText (k) : juce::String::fromUTF8 (description.c_str());
}

juce::String midiTriggerText (const std::string& trigger)
{
    juce::StringArray t;
    t.addTokens (juce::String::fromUTF8 (trigger.c_str()).toLowerCase(), " ", "");
    t.removeEmptyStrings();
    if (t.size() < 3) return juce::String::fromUTF8 (trigger.c_str());
    const auto ch = tr (", Kanal ") + t[1];
    const int n = t[2].getIntValue();
    if (t[0] == "note") return tr ("Note ") + noteName (n) + " (" + juce::String (n) + ")" + ch;
    if (t[0] == "cc") return tr ("Controller ") + juce::String (n) + (t.size() >= 4 ? tr (" = ") + t[3] : juce::String()) + ch;
    if (t[0] == "pc") return tr ("Programmwechsel ") + juce::String (n) + ch;
    return juce::String::fromUTF8 (trigger.c_str());
}

juce::String clockText (double seconds)
{
    if (seconds < 0.0) return {};
    const int s = (int) seconds;
    return two (s / 3600) + ":" + two ((s / 60) % 60) + ":" + two (s % 60) + tr (" Uhr");
}

juce::String clockInputText (double seconds)
{
    if (seconds < 0.0) return {};
    const int total = (int) std::lround (seconds) % 86400;
    auto two = [] (int v) { return juce::String (v).paddedLeft ('0', 2); };
    auto t = two (total / 3600) + ":" + two (total / 60 % 60);
    if (total % 60 != 0) t << ":" << two (total % 60);
    return t;
}

std::optional<double> parseClockInput (juce::String text)
{
    text = text.trim().replace ("Uhr", "").replace ("h", ":").replace (".", ":").replace (",", ":").replace (" ", "");
    if (text.endsWithChar (':')) text = text.dropLastCharacters (1);
    if (text.isEmpty()) return std::nullopt;
    int parts[3] = { 0, 0, 0 };
    int n = 0;
    if (text.containsChar (':'))
    {
        const auto tokens = juce::StringArray::fromTokens (text, ":", "");
        if (tokens.size() < 1 || tokens.size() > 3) return std::nullopt;
        for (auto& tk : tokens)
        {
            if (tk.isEmpty() || tk.length() > 2 || ! tk.containsOnly ("0123456789")) return std::nullopt;
            parts[n++] = tk.getIntValue();
        }
    }
    else
    {
        if (! text.containsOnly ("0123456789") || text.length() > 6) return std::nullopt;
        if (text.length() <= 2) parts[0] = text.getIntValue();
        else if (text.length() <= 4)
        {
            parts[0] = text.dropLastCharacters (2).getIntValue();
            parts[1] = text.getLastCharacters (2).getIntValue();
        }
        else
        {
            parts[0] = text.substring (0, text.length() - 4).getIntValue();
            parts[1] = text.substring (text.length() - 4, text.length() - 2).getIntValue();
            parts[2] = text.getLastCharacters (2).getIntValue();
        }
    }
    if (parts[0] > 23 || parts[1] > 59 || parts[2] > 59) return std::nullopt;
    return parts[0] * 3600.0 + parts[1] * 60.0 + parts[2];
}
} // namespace avc::ui
