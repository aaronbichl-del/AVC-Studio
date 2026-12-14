// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ScheduleWindow.h"

#include <cmath>
#include <optional>

#include "Props.h"
#include "ShowController.h"
#include "Theme.h"
#include "TriggerPickers.h"

#include <algorithm>

namespace avc::ui
{
namespace
{
    // Uhrzeit für das Eingabefeld: „19:30“, mit Sekunden nur wenn nötig („19:30:15“)
    juce::String clockInputText (double seconds)
    {
        const int total = (int) std::lround (seconds) % 86400;
        auto two = [] (int v) { return juce::String (v).paddedLeft ('0', 2); };
        auto t = two (total / 3600) + ":" + two (total / 60 % 60);
        if (total % 60 != 0) t << ":" << two (total % 60);
        return t;
    }

    // Tastatureingabe: „19:30“, „19.30“, „1930“, „19“, „19:30:15“, „7:05“; Leerzeichen und „Uhr“ werden ignoriert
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
            if (text.length() <= 2) parts[0] = text.getIntValue();                       // „19“
            else if (text.length() <= 4)                                                 // „930“, „1930“
            {
                parts[0] = text.dropLastCharacters (2).getIntValue();
                parts[1] = text.getLastCharacters (2).getIntValue();
            }
            else                                                                         // „193015“
            {
                parts[0] = text.substring (0, text.length() - 4).getIntValue();
                parts[1] = text.substring (text.length() - 4, text.length() - 2).getIntValue();
                parts[2] = text.getLastCharacters (2).getIntValue();
            }
        }
        if (parts[0] > 23 || parts[1] > 59 || parts[2] > 59) return std::nullopt;
        return parts[0] * 3600.0 + parts[1] * 60.0 + parts[2];
    }
}

namespace
{
const char* kMonths[] = { "Januar", "Februar", "März", "April", "Mai", "Juni", "Juli", "August", "September", "Oktober", "November", "Dezember" };

juce::String dayText (DayKey d) { return juce::String::fromUTF8 (formatDay (d).c_str()); }
juce::String shortDay (DayKey d)
{
    return juce::String::fromUTF8 (weekdayShort (weekdayOf (d)).c_str()) + " " + juce::String (dayOfMonth (d)).paddedLeft ('0', 2) + "."
         + juce::String (dayMonth (d)).paddedLeft ('0', 2) + ".";
}
} // namespace

DayKey todayKey ()
{
    const auto t = juce::Time::getCurrentTime();
    return makeDay (t.getYear(), t.getMonth() + 1, t.getDayOfMonth());
}

double secondsOfDay ()
{
    const auto t = juce::Time::getCurrentTime();
    return t.getHours() * 3600.0 + t.getMinutes() * 60.0 + t.getSeconds() + t.getMilliseconds() / 1000.0;
}

std::optional<NextShow> nextScheduledShow (const std::vector<ScheduleEntry>& schedule, DayKey today, double nowSeconds)
{
    std::optional<NextShow> best;
    for (auto& e : schedule)
        if (auto d = e.nextDay (today, nowSeconds))
            if (! best || *d < best->day || (*d == best->day && e.time < best->time))
                best = NextShow { *d, e.time, e.name };
    return best;
}

juce::String nextShowText (const NextShow& n, DayKey today)
{
    juce::String day = n.day == today ? tr ("Heute") : n.day == addDays (today, 1) ? tr ("Morgen") : shortDay (n.day);
    return day + " " + clockText (n.time).upToLastOccurrenceOf (":", false, false);
}

// ===================================================================== Monatskalender

class ScheduleWindow::Content : public juce::Component, private juce::ChangeListener, private juce::ListBoxModel, private juce::Timer
{
public:
    explicit Content (app::ShowController& c) : controller (c), calendar (*this)
    {
        const DayKey t = todayKey();
        shownYear = dayYear (t);
        shownMonth = dayMonth (t);

        list.setModel (this);
        list.setRowHeight (52);
        list.setColour (juce::ListBox::backgroundColourId, colours::panel);
        addAndMakeVisible (list);

        addButton.setButtonText (tr ("+ Termin"));
        addButton.setTooltip (tr ("Neuen Spielplan-Eintrag anlegen (Uhrzeit 19:30, Tage im Kalender anklicken)"));
        addButton.onClick = [this] { addEntry (false); };
        duplicateButton.setButtonText (tr ("Duplizieren"));
        duplicateButton.onClick = [this] { addEntry (true); };
        removeButton.setButtonText (tr ("Entfernen"));
        removeButton.onClick = [this] { removeEntry(); };
        for (auto* b : { &addButton, &duplicateButton, &removeButton })
        {
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (*b);
        }

        buildEditor();
        addAndMakeVisible (page);
        addAndMakeVisible (calendar);

        hint.setFont (uiFont (13.0f));
        hint.setColour (juce::Label::textColourId, colours::textDim);
        hint.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (hint);
        nextLabel.setFont (uiFont (14.0f));
        nextLabel.setColour (juce::Label::textColourId, colours::text);
        nextLabel.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (nextLabel);

        controller.addChangeListener (this);
        refresh();
        if (! entries.empty()) select (entries.front().id);
        startTimer (30000); // „Nächste Starts“ aktuell halten
        setSize (1140, 820);
    }

    ~Content () override { controller.removeChangeListener (this); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::background);
        drawCard (g, listCard.toFloat(), 10.0f);
        drawCard (g, editCard.toFloat(), 10.0f);
        drawCaption (g, tr ("Spielplan"), listCard.withHeight (34).reduced (14, 0));
        drawCaption (g, tr ("Eintrag"), editCard.withHeight (34).reduced (14, 0));
        if (current() == nullptr)
        {
            g.setColour (colours::textDim);
            g.setFont (uiFont (15.0f));
            g.drawText (tr ("Links einen Eintrag wählen oder mit „+ Termin“ anlegen"), editCard.reduced (20), juce::Justification::centred);
        }
    }

    void resized () override
    {
        auto r = getLocalBounds().reduced (10);
        listCard = r.removeFromLeft (330);
        r.removeFromLeft (10);
        editCard = r;

        auto l = listCard.reduced (10).withTrimmedTop (28);
        auto bottom = l.removeFromBottom (150);
        auto buttons = bottom.removeFromTop (30);
        addButton.setBounds (buttons.removeFromLeft (100));
        buttons.removeFromLeft (6);
        duplicateButton.setBounds (buttons.removeFromLeft (100));
        buttons.removeFromLeft (6);
        removeButton.setBounds (buttons);
        bottom.removeFromTop (10);
        nextLabel.setBounds (bottom);
        list.setBounds (l.withTrimmedBottom (8));

        auto e = editCard.reduced (12).withTrimmedTop (26);
        page.setBounds (e.removeFromTop (page.requiredHeight()));
        e.removeFromTop (10);
        calendar.setBounds (e.removeFromLeft (std::min (480, e.getWidth() * 3 / 5)));
        e.removeFromLeft (16);
        hint.setBounds (e.withTrimmedTop (40));
        const bool has = current() != nullptr;
        page.setVisible (has);
        calendar.setVisible (has);
        hint.setVisible (has);
    }

    // --------------------------------------------------------- Daten

    const ScheduleEntry* current () const
    {
        for (auto& e : entries)
            if (e.id == selectedId) return &e;
        return nullptr;
    }

    void change (const juce::String& label, std::function<void (ScheduleEntry&)> fn)
    {
        if (controller.showMode || selectedId.empty()) return;
        const auto id = selectedId;
        controller.edit (label, [id, fn] (Workspace& w)
        {
            for (auto& e : w.settings.schedule)
                if (e.id == id) fn (e);
        });
        refresh();
    }

    void refresh ()
    {
        juce::StringArray cueNames { tr ("GO in der Hauptliste (nächster Cue)") };
        std::vector<CueId> ids { CueId {} };
        {
            app::ShowController::Guard g (controller.modelLock());
            entries = controller.workspace().settings.schedule;
            macros = controller.workspace().settings.macros;
            controller.workspace().forEach ([&] (Cue& c)
            {
                if (c.type == CueType::CueList || c.type == CueType::CueCart) return;
                const auto n = juce::String::fromUTF8 (c.number.c_str());
                cueNames.add (tr ("Cue starten: ") + (n.isEmpty() ? juce::String() : n + "  ") + juce::String::fromUTF8 (c.displayName().c_str()));
                ids.push_back (c.id);
            });
        }
        if (ids != cueIds)
        {
            cueIds = ids;
            cueChoice->setItems (cueNames);
        }
        juce::StringArray macroNames { tr ("Kein Macro (Liste wie sie ist)") };
        std::vector<std::string> mids { std::string() };
        for (auto& m : macros) { macroNames.add (tr ("Macro: ") + macroName (m.id)); mids.push_back (m.id); }
        if (mids != macroIds || macroNames != macroLabels)
        {
            macroIds = mids;
            macroLabels = macroNames;
            macroChoice->setItems (macroNames);
        }
        if (current() == nullptr) selectedId.clear();
        list.updateContent();
        list.repaint();
        page.reloadAll();
        updateEnabled();
        updateNext();
        calendar.repaint();
        resized();
        repaint();
    }

    void select (const std::string& id)
    {
        selectedId = id;
        for (int i = 0; i < (int) entries.size(); ++i)
            if (entries[(size_t) i].id == id) list.selectRow (i, false, true);
        // Kalender auf den nächsten Termin stellen
        if (auto* e = current())
            if (auto d = e->nextDay (todayKey(), 0.0)) { shownYear = dayYear (*d); shownMonth = dayMonth (*d); }
        refresh();
    }

    void addEntry (bool duplicate)
    {
        if (controller.showMode) return;
        ScheduleEntry e;
        if (duplicate && current() != nullptr)
        {
            e = *current();
            e.name += " (Kopie)";
        }
        else
        {
            e.name = tr ("Vorstellung").toStdString();
            e.dates.insert (todayKey());
        }
        e.id = makeId();
        const auto id = e.id;
        controller.edit (tr ("Spielplan-Eintrag anlegen"), [e] (Workspace& w) { w.settings.schedule.push_back (e); });
        refresh();
        select (id);
    }

    void removeEntry ()
    {
        if (controller.showMode || selectedId.empty()) return;
        const auto id = selectedId;
        controller.edit (tr ("Spielplan-Eintrag entfernen"), [id] (Workspace& w)
        {
            auto& s = w.settings.schedule;
            s.erase (std::remove_if (s.begin(), s.end(), [&] (const ScheduleEntry& e) { return e.id == id; }), s.end());
        });
        selectedId.clear();
        refresh();
        if (! entries.empty()) select (entries.front().id);
    }

    // --------------------------------------------------------- Editor

    void buildEditor ()
    {
        auto str = [] (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); };
        page.add (std::make_unique<TextProp> (tr ("Name"),
            [this, str] { auto* e = current(); return e ? str (e->name) : juce::String(); },
            [this] (const juce::String& t) { const auto s = t.toStdString(); change (tr ("Name ändern"), [s] (ScheduleEntry& e) { e.name = s; }); return true; }));
        page.add (std::make_unique<BoolProp> (tr ("Aktiv"), tr ("Startet automatisch"),
            [this] { auto* e = current(); return e != nullptr && e->enabled; },
            [this] (bool on) { change (on ? tr ("Spielplan ein") : tr ("Spielplan aus"), [on] (ScheduleEntry& e) { e.enabled = on; }); }));
        page.add (std::make_unique<TextProp> (tr ("Uhrzeit"),
            [this] { auto* e = current(); return e ? clockInputText (e->time) : juce::String(); },
            [this] (const juce::String& t)
            {
                const auto sec = parseClockInput (t);
                if (! sec) return false; // ungültig: Eingabe wird nicht übernommen
                const double s = *sec;
                change (tr ("Uhrzeit ändern"), [s] (ScheduleEntry& e) { e.time = s; });
                return true;
            }));
        cueChoice = page.add (std::make_unique<ChoiceProp> (tr ("Aktion"), juce::StringArray(),
            [this]
            {
                auto* e = current();
                if (e == nullptr) return 0;
                for (int i = 0; i < (int) cueIds.size(); ++i)
                    if (cueIds[(size_t) i] == e->cue) return i;
                return 0;
            },
            [this] (int i)
            {
                const auto id = i >= 0 && i < (int) cueIds.size() ? cueIds[(size_t) i] : CueId {};
                change (tr ("Aktion ändern"), [id] (ScheduleEntry& e) { e.cue = id; });
            }));
        macroChoice = page.add (std::make_unique<ChoiceProp> (tr ("Macro"), juce::StringArray(),
            [this]
            {
                auto* e = current();
                if (e == nullptr) return 0;
                for (int i = 0; i < (int) macroIds.size(); ++i)
                    if (macroIds[(size_t) i] == e->macro) return i;
                return 0;
            },
            [this] (int i)
            {
                const auto id = i >= 0 && i < (int) macroIds.size() ? macroIds[(size_t) i] : std::string();
                change (tr ("Macro ändern"), [id] (ScheduleEntry& e) { e.macro = id; });
            }));
        {
            static const int warnMinutes[] = { 0, 1, 2, 5, 10, 15, 30, 60 };
            page.add (std::make_unique<ChoiceProp> (tr ("Vorwarnung"),
                juce::StringArray { tr ("Aus"), tr ("1 Minute vorher"), tr ("2 Minuten vorher"), tr ("5 Minuten vorher"), tr ("10 Minuten vorher"),
                                    tr ("15 Minuten vorher"), tr ("30 Minuten vorher"), tr ("1 Stunde vorher") },
                [this]
                {
                    app::ShowController::Guard g (controller.modelLock());
                    const int m = controller.workspace().settings.scheduleWarnMinutes;
                    int best = 0;
                    for (int i = 0; i < 8; ++i) if (warnMinutes[i] <= m) best = i;
                    return best;
                },
                [this] (int i)
                {
                    const int m = warnMinutes[juce::jlimit (0, 7, i)];
                    controller.edit (tr ("Vorwarnzeit ändern"), [m] (Workspace& w) { w.settings.scheduleWarnMinutes = m; });
                }));
        }
        page.add (std::make_unique<ChoiceProp> (tr ("Termine"),
            juce::StringArray { tr ("Ausgewählte Tage und Wochen"), tr ("Regelmäßig an Wochentagen") },
            [this] { auto* e = current(); return e != nullptr && e->rule == ScheduleEntry::Rule::Weekly ? 1 : 0; },
            [this] (int i)
            {
                change (tr ("Terminart ändern"), [i] (ScheduleEntry& e)
                {
                    e.rule = i == 1 ? ScheduleEntry::Rule::Weekly : ScheduleEntry::Rule::Dates;
                });
            }));
        std::function<void()> reloadDays;
        auto days = makeWeekdayRow ([this] { auto* e = current(); return e ? e->weekdays : 0x7f; },
                                    [this] (int mask) { change (tr ("Wochentage ändern"), [mask] (ScheduleEntry& e) { e.weekdays = mask; }); },
                                    reloadDays);
        weekdayRow = page.add (std::make_unique<CustomProp> (tr ("Wochentage"), std::move (days), 32, reloadDays));
        auto dateProp = [this, str] (const char* label, DayKey ScheduleEntry::* field)
        {
            return page.add (std::make_unique<TextProp> (tr (label),
                [this, field, str] { auto* e = current(); return e && e->*field != 0 ? str (formatDay (e->*field)) : juce::String(); },
                [this, field] (const juce::String& t)
                {
                    const DayKey d = t.trim().isEmpty() ? 0 : parseDay (t.trim().toStdString());
                    if (d == 0 && t.trim().isNotEmpty()) return false; // ungültig
                    change (tr ("Zeitraum ändern"), [field, d] (ScheduleEntry& e) { e.*field = d; });
                    return true;
                }));
        };
        fromRow = dateProp ("Von (TT.MM.JJJJ)", &ScheduleEntry::from);
        toRow = dateProp ("Bis (leer = offen)", &ScheduleEntry::to);
        auto yearButtons = std::make_unique<juce::Component>();
        for (auto [text, mode] : { std::pair<const char*, int> { "Ganzjährig", 0 }, { "Dieses Jahr", 1 }, { "Nächstes Jahr", 2 } })
        {
            auto* b = new juce::TextButton (tr (text));
            b->setWantsKeyboardFocus (false);
            b->onClick = [this, mode = mode]
            {
                const int y = dayYear (todayKey()) + (mode == 2 ? 1 : 0);
                change (tr ("Zeitraum ändern"), [mode, y] (ScheduleEntry& e)
                {
                    e.from = mode == 0 ? 0 : makeDay (y, 1, 1);
                    e.to = mode == 0 ? 0 : makeDay (y, 12, 31);
                });
            };
            yearButtons->addAndMakeVisible (b);
        }
        struct RowLayout : juce::ComponentListener
        {
            void componentMovedOrResized (juce::Component& c, bool, bool) override
            {
                auto r = c.getLocalBounds();
                const int n = c.getNumChildComponents();
                for (int i = 0; i < n; ++i)
                {
                    c.getChildComponent (i)->setBounds (r.removeFromLeft ((r.getWidth() - (n - 1 - i) * 6) / (n - i)));
                    r.removeFromLeft (6);
                }
            }
        };
        static RowLayout rowLayout;
        yearButtons->addComponentListener (&rowLayout);
        yearRow = page.add (std::make_unique<CustomProp> (juce::String(), std::move (yearButtons), 32));
    }

    void updateEnabled ()
    {
        auto* e = current();
        const bool editable = e != nullptr && ! controller.showMode;
        page.setEditable (editable);
        const bool weekly = e != nullptr && e->rule == ScheduleEntry::Rule::Weekly;
        for (auto* row : { (PropRow*) weekdayRow, (PropRow*) fromRow, (PropRow*) toRow, (PropRow*) yearRow })
        {
            row->setEditable (editable && weekly);
            row->setAlpha (weekly ? 1.0f : 0.4f);
        }
        addButton.setEnabled (! controller.showMode);
        duplicateButton.setEnabled (editable);
        removeButton.setEnabled (editable);
        hint.setText (weekly
            ? tr ("Regelmäßig: Startet an den gewählten Wochentagen im Zeitraum (ohne Grenzen jedes Jahr).\n"
                  "Im Kalender einen Tag anklicken, um ihn auszunehmen (z. B. Feiertage) – noch einmal klicken nimmt ihn wieder auf.\n"
                  "Rechtsklick auf einen Tag: anderes Macro nur für diesen Tag (Punkt oben rechts).")
            : tr ("Ausgewählte Tage: Im Kalender Tage anklicken. Klick auf die Kalenderwoche (KW) wählt die ganze Woche, "
                  "Klick auf einen Wochentag (Mo … So) alle diese Tage im Monat.\n"
                  "Rechtsklick auf einen Tag: anderes Macro nur für diesen Tag (Punkt oben rechts)."),
            juce::dontSendNotification);
    }

    void updateNext ()
    {
        // die nächsten Starts über alle Einträge (je Eintrag höchstens fünf)
        struct Start { DayKey day; double time; std::string name; std::string macro; };
        std::vector<Start> starts;
        const DayKey today = todayKey();
        const double now = secondsOfDay();
        for (auto& e : entries)
        {
            DayKey d = today;
            double from = now;
            for (int k = 0; k < 5; ++k)
            {
                auto n = e.nextDay (d, from);
                if (! n) break;
                starts.push_back ({ *n, e.time, e.name, e.macroFor (*n) });
                d = addDays (*n, 1);
                from = 0.0;
            }
        }
        std::sort (starts.begin(), starts.end(), [] (const Start& a, const Start& b) { return a.day != b.day ? a.day < b.day : a.time < b.time; });
        juce::String t = tr ("NÄCHSTE STARTS\n");
        if (starts.empty()) t << tr ("keine geplant");
        for (size_t i = 0; i < std::min<size_t> (5, starts.size()); ++i)
            t << nextShowText ({ starts[i].day, starts[i].time, starts[i].name }, today) << "   "
              << juce::String::fromUTF8 (starts[i].name.c_str())
              << (macroName (starts[i].macro).isEmpty() ? juce::String() : juce::String::fromUTF8 ("  ·  ") + macroName (starts[i].macro)) << "\n";
        nextLabel.setText (t, juce::dontSendNotification);
    }

    // --------------------------------------------------------- Liste

    int getNumRows () override { return (int) entries.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) entries.size()) return;
        const auto& e = entries[(size_t) row];
        auto r = juce::Rectangle<int> (0, 0, w, h).reduced (2, 2);
        g.setColour (selected ? colours::standbyRow : colours::panelLight);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        if (selected)
        {
            g.setColour (colours::accent);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);
        }
        r.reduce (12, 6);
        auto top = r.removeFromTop (r.getHeight() / 2);
        g.setColour (e.enabled ? colours::accent : colours::textFaint);
        g.setFont (monoFont (15.0f, true));
        const auto time = clockText (e.time).upToLastOccurrenceOf (":", false, false);
        g.drawText (time, top.removeFromLeft (52), juce::Justification::centredLeft);
        g.setColour (e.enabled ? colours::text : colours::textFaint);
        g.setFont (uiFont (15.0f, Weight::Medium));
        g.drawText (juce::String::fromUTF8 (e.name.c_str()) + (e.enabled ? juce::String() : tr ("  (aus)")), top, juce::Justification::centredLeft, true);
        g.setColour (colours::textDim);
        g.setFont (uiFont (13.0f));
        g.drawText (juce::String::fromUTF8 (e.summary().c_str()), r, juce::Justification::centredLeft, true);
    }

    void selectedRowsChanged (int row) override
    {
        if (row >= 0 && row < (int) entries.size() && entries[(size_t) row].id != selectedId)
            select (entries[(size_t) row].id);
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
    void timerCallback () override { updateNext(); calendar.repaint(); }

    // --------------------------------------------------------- Kalender

    class Calendar : public juce::Component, public juce::TooltipClient
    {
    public:
        explicit Calendar (Content& o) : owner (o)
        {
            for (auto* b : { &prev, &next, &todayButton, &wholeMonth, &clearMonth })
            {
                b->setWantsKeyboardFocus (false);
                addAndMakeVisible (*b);
            }
            prev.setButtonText (juce::String::fromUTF8 ("◀"));
            next.setButtonText (juce::String::fromUTF8 ("▶"));
            todayButton.setButtonText (tr ("Heute"));
            wholeMonth.setButtonText (tr ("Ganzer Monat"));
            clearMonth.setButtonText (tr ("Monat leeren"));
            prev.onClick = [this] { step (-1); };
            next.onClick = [this] { step (1); };
            todayButton.onClick = [this] { owner.shownYear = dayYear (todayKey()); owner.shownMonth = dayMonth (todayKey()); repaint(); };
            wholeMonth.setTooltip (tr ("Alle Tage dieses Monats auswählen"));
            clearMonth.setTooltip (tr ("Alle Tage bzw. Ausnahmen dieses Monats entfernen"));
            wholeMonth.onClick = [this] { monthAction (true); };
            clearMonth.onClick = [this] { monthAction (false); };
        }

        void resized () override
        {
            auto r = getLocalBounds();
            auto head = r.removeFromTop (34);
            prev.setBounds (head.removeFromLeft (36));
            next.setBounds (head.removeFromRight (36));
            head.removeFromRight (6);
            todayButton.setBounds (head.removeFromRight (70));
            title = head.reduced (8, 0);
            auto foot = r.removeFromBottom (32);
            wholeMonth.setBounds (foot.removeFromLeft (foot.getWidth() / 2 - 3));
            foot.removeFromLeft (6);
            clearMonth.setBounds (foot);
            r.removeFromBottom (8);
            grid = r.withTrimmedTop (6);
        }

        void paint (juce::Graphics& g) override
        {
            const auto* e = owner.current();
            g.setColour (colours::text);
            g.setFont (uiFont (18.0f, Weight::Medium));
            g.drawText (tr (kMonths[owner.shownMonth - 1]) + " " + juce::String (owner.shownYear), title, juce::Justification::centred);

            const DayKey today = todayKey();
            const DayKey first = makeDay (owner.shownYear, owner.shownMonth, 1);
            const DayKey start = mondayOf (first);
            const float cw = grid.getWidth() / 8.0f, ch = grid.getHeight() / 7.0f;
            g.setFont (uiFont (12.0f, Weight::Medium));
            g.setColour (colours::textFaint);
            g.drawText (tr ("KW"), juce::Rectangle<float> (grid.getX(), grid.getY(), cw, ch), juce::Justification::centred);
            for (int c = 0; c < 7; ++c)
            {
                g.setColour (c >= 5 ? colours::textDim : colours::textFaint);
                g.drawText (juce::String::fromUTF8 (weekdayShort (c).c_str()), juce::Rectangle<float> (grid.getX() + (c + 1) * cw, grid.getY(), cw, ch),
                            juce::Justification::centred);
            }
            for (int row = 0; row < 6; ++row)
            {
                const DayKey monday = addDays (start, row * 7);
                const float y = grid.getY() + (row + 1) * ch;
                g.setColour (colours::textFaint);
                g.setFont (monoFont (12.0f));
                g.drawText (juce::String (isoWeek (monday)), juce::Rectangle<float> (grid.getX(), y, cw, ch), juce::Justification::centred);
                for (int c = 0; c < 7; ++c)
                {
                    const DayKey d = addDays (monday, c);
                    auto cell = juce::Rectangle<float> (grid.getX() + (c + 1) * cw, y, cw, ch).reduced (3.0f);
                    const bool inMonth = dayMonth (d) == owner.shownMonth;
                    const bool active = e != nullptr && e->activeOn (d);
                    const bool exception = e != nullptr && e->rule == ScheduleEntry::Rule::Weekly && e->exceptions.count (d) > 0;
                    const bool past = d < today;
                    if (active)
                    {
                        g.setColour (colours::accent.withAlpha (past ? 0.35f : (inMonth ? 1.0f : 0.55f)));
                        g.fillRoundedRectangle (cell, 6.0f);
                    }
                    else
                    {
                        g.setColour (colours::panelLight.withAlpha (inMonth ? 1.0f : 0.4f));
                        g.fillRoundedRectangle (cell, 6.0f);
                    }
                    if (d == today)
                    {
                        g.setColour (colours::text);
                        g.drawRoundedRectangle (cell.reduced (0.5f), 6.0f, 1.5f);
                    }
                    // Macro des Tages klein unter der Zahl; Punkt oben rechts = für diesen Tag abweichend gewählt
                    const juce::String dayMacro = active ? owner.macroName (e->macroFor (d)) : juce::String();
                    auto numberArea = dayMacro.isEmpty() ? cell : cell.withTrimmedBottom (cell.getHeight() * 0.32f);
                    g.setFont (uiFont (15.0f, active ? Weight::Bold : Weight::Regular));
                    g.setColour (active ? juce::Colour (0xff1a1206) : (inMonth ? colours::text : colours::textFaint));
                    g.drawText (juce::String (dayOfMonth (d)), numberArea, juce::Justification::centredBottom);
                    if (dayMacro.isNotEmpty())
                    {
                        g.setFont (uiFont (10.5f, Weight::Medium));
                        g.drawFittedText (dayMacro, cell.removeFromBottom (cell.getHeight() * 0.36f).reduced (3.0f, 0.0f).toNearestInt(),
                                          juce::Justification::centredTop, 1, 0.8f);
                    }
                    if (e != nullptr && e->dayMacros.count (d) > 0 && active)
                    {
                        g.setColour (juce::Colour (0xff1a1206));
                        g.fillEllipse (cell.getRight() - 9.0f, cell.getY() + 4.0f, 5.0f, 5.0f);
                    }
                    if (exception)
                    {
                        g.setColour (colours::broken);
                        g.drawLine (cell.getX() + 8, cell.getBottom() - 8, cell.getRight() - 8, cell.getY() + 8, 2.0f);
                    }
                }
            }
        }

        void mouseDown (const juce::MouseEvent& ev) override
        {
            const auto* e = owner.current();
            if (e == nullptr || owner.controller.showMode || ! grid.contains (ev.getPosition())) return;
            const float cw = grid.getWidth() / 8.0f, ch = grid.getHeight() / 7.0f;
            const int col = (int) ((ev.x - grid.getX()) / cw);
            const int row = (int) ((ev.y - grid.getY()) / ch) - 1;
            const DayKey start = mondayOf (makeDay (owner.shownYear, owner.shownMonth, 1));
            const bool weekly = e->rule == ScheduleEntry::Rule::Weekly;
            if (ev.mods.isPopupMenu() && row >= 0 && col >= 1)
            {
                dayMacroMenu (addDays (start, row * 7 + col - 1));
                return;
            }
            if (row < 0) // Kopfzeile: Wochentag im ganzen Monat
            {
                if (weekly || col < 1 || col > 7) return;
                std::vector<DayKey> days;
                for (int t = 1; t <= daysInMonth (owner.shownYear, owner.shownMonth); ++t)
                    if (weekdayOf (makeDay (owner.shownYear, owner.shownMonth, t)) == col - 1) days.push_back (makeDay (owner.shownYear, owner.shownMonth, t));
                toggleDays (days, tr ("Wochentag wählen"));
                return;
            }
            const DayKey monday = addDays (start, row * 7);
            if (col == 0) // Kalenderwoche
            {
                if (weekly) return;
                std::vector<DayKey> days;
                for (int k = 0; k < 7; ++k) days.push_back (addDays (monday, k));
                toggleDays (days, tr ("Woche wählen"));
                return;
            }
            const DayKey d = addDays (monday, col - 1);
            if (weekly)
            {
                // Tag ausnehmen bzw. wieder aufnehmen (nur Tage, die zur Regel passen)
                const bool isException = e->exceptions.count (d) > 0;
                ScheduleEntry probe = *e;
                probe.enabled = true;
                probe.exceptions.erase (d);
                if (! probe.activeOn (d)) return;
                owner.change (isException ? tr ("Ausnahme entfernen") : tr ("Tag ausnehmen"), [d, isException] (ScheduleEntry& x)
                {
                    if (isException) x.exceptions.erase (d); else x.exceptions.insert (d);
                });
            }
            else
                toggleDays ({ d }, tr ("Tag wählen"));
        }

        juce::String getTooltip () override
        {
            const auto p = getMouseXYRelative();
            if (! grid.contains (p)) return {};
            const float cw = grid.getWidth() / 8.0f;
            if ((int) ((p.x - grid.getX()) / cw) == 0) return tr ("Kalenderwoche: Klick wählt die ganze Woche (Montag bis Sonntag)");
            return {};
        }

    private:
        // Rechtsklick auf einen Tag: Macro nur für diesen Tag wählen
        void dayMacroMenu (DayKey d)
        {
            const auto* e = owner.current();
            if (e == nullptr) return;
            if (! e->activeOn (d))
            {
                juce::PopupMenu info;
                info.addItem (1, tr ("An diesem Tag findet kein Start statt – erst den Tag auswählen"), false);
                info.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
                return;
            }
            auto it = e->dayMacros.find (d);
            const bool own = it != e->dayMacros.end();
            const juce::String standard = owner.macroName (e->macro);
            juce::PopupMenu m;
            m.addSectionHeader (tr ("Macro am ") + juce::String::fromUTF8 (formatDay (d).c_str()));
            m.addItem (1, tr ("Wie der Termin (") + (standard.isEmpty() ? tr ("kein Macro") : standard) + ")", true, ! own);
            m.addItem (2, tr ("Kein Macro an diesem Tag"), true, own && it->second.empty());
            if (! owner.macros.empty()) m.addSeparator();
            for (int i = 0; i < (int) owner.macros.size(); ++i)
                m.addItem (10 + i, owner.macroName (owner.macros[(size_t) i].id), true, own && it->second == owner.macros[(size_t) i].id);
            if (owner.macros.empty())
                m.addItem (3, tr ("Noch keine Macros – Werkzeuge → Macros …"), false);
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                             [safe = juce::Component::SafePointer<Calendar> (this), d] (int r)
            {
                if (safe == nullptr || r <= 0) return;
                auto& o = safe->owner;
                std::optional<std::string> pick; // leer optional = Standard des Termins
                if (r == 2) pick = std::string();
                else if (r >= 10 && r - 10 < (int) o.macros.size()) pick = o.macros[(size_t) (r - 10)].id;
                o.change (tr ("Macro des Tages ändern"), [d, pick] (ScheduleEntry& x)
                {
                    if (pick) x.dayMacros[d] = *pick;
                    else x.dayMacros.erase (d);
                });
            });
        }

        void step (int delta)
        {
            int m = owner.shownMonth + delta, y = owner.shownYear;
            if (m < 1) { m = 12; --y; }
            if (m > 12) { m = 1; ++y; }
            owner.shownMonth = m;
            owner.shownYear = y;
            repaint();
        }

        // Alle gewählt → alle entfernen, sonst alle hinzufügen
        void toggleDays (const std::vector<DayKey>& days, const juce::String& label)
        {
            const auto* e = owner.current();
            if (e == nullptr) return;
            const bool all = std::all_of (days.begin(), days.end(), [e] (DayKey d) { return e->dates.count (d) > 0; });
            owner.change (label, [days, all] (ScheduleEntry& x)
            {
                for (DayKey d : days)
                    if (all) x.dates.erase (d); else x.dates.insert (d);
            });
        }

        void monthAction (bool add)
        {
            const auto* e = owner.current();
            if (e == nullptr) return;
            const int y = owner.shownYear, m = owner.shownMonth;
            const DayKey lo = makeDay (y, m, 1), hi = makeDay (y, m, daysInMonth (y, m));
            if (e->rule == ScheduleEntry::Rule::Weekly)
            {
                if (add) return;
                owner.change (tr ("Ausnahmen entfernen"), [lo, hi] (ScheduleEntry& x)
                {
                    x.exceptions.erase (x.exceptions.lower_bound (lo), x.exceptions.upper_bound (hi));
                });
                return;
            }
            owner.change (add ? tr ("Ganzen Monat wählen") : tr ("Monat leeren"), [lo, hi, add] (ScheduleEntry& x)
            {
                if (add) for (DayKey d = lo; d <= hi; d = addDays (d, 1)) x.dates.insert (d);
                else x.dates.erase (x.dates.lower_bound (lo), x.dates.upper_bound (hi));
            });
        }

        Content& owner;
        juce::TextButton prev, next, todayButton, wholeMonth, clearMonth;
        juce::Rectangle<int> title, grid;
    };

    app::ShowController& controller;
    std::vector<ScheduleEntry> entries;
    std::vector<CueId> cueIds;
    std::vector<Macro> macros;
    std::vector<std::string> macroIds;
    juce::StringArray macroLabels;
    ChoiceProp* macroChoice = nullptr;

    juce::String macroName (const std::string& id) const
    {
        for (auto& m : macros)
            if (m.id == id) return m.name.empty() ? tr ("(ohne Namen)") : juce::String::fromUTF8 (m.name.c_str());
        return {};
    }
    std::string selectedId;
    int shownYear = 2026, shownMonth = 1;
    juce::ListBox list;
    juce::TextButton addButton, duplicateButton, removeButton;
    PropPage page { 1 };
    ChoiceProp* cueChoice = nullptr;
    CustomProp* weekdayRow = nullptr;
    TextProp* fromRow = nullptr;
    TextProp* toRow = nullptr;
    CustomProp* yearRow = nullptr;
    Calendar calendar;
    juce::Label hint, nextLabel;
    juce::Rectangle<int> listCard, editCard;
};

ScheduleWindow::ScheduleWindow (app::ShowController& c)
    : juce::DocumentWindow (tr ("Spielplan"), colours::background, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new Content (c), true);
    setResizable (true, false);
    setResizeLimits (980, 760, 3000, 2000);
    centreWithSize (getWidth(), getHeight());
}
} // namespace avc::ui
