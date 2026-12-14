// SPDX-License-Identifier: AGPL-3.0-or-later
#include "HardwareTest.h"

#include "Preflight.h"
#include "ShowControl.h"
#include "ShowController.h"
#include "Theme.h"

#include <avc/Avantis.h>
#include "video/CameraSource.h"

#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>
#include <cmath>
#include <functional>
#include <memory>

namespace avc::ui
{
using app::ShowController;

namespace
{
juce::String U (const char* s) { return juce::String::fromUTF8 (s); }
juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

enum class Status { Open, Running, Ok, Warning, Failed, Info };

const char* statusText (Status s)
{
    switch (s)
    {
        case Status::Open:    return "OFFEN";
        case Status::Running: return "LÄUFT";
        case Status::Ok:      return "OK";
        case Status::Warning: return "WARNUNG";
        case Status::Failed:  return "FEHLER";
        case Status::Info:    return "INFO";
    }
    return "";
}

juce::Colour statusColour (Status s)
{
    switch (s)
    {
        case Status::Ok:      return juce::Colour (0xff4ade80);
        case Status::Warning: return colours::preWait;
        case Status::Failed:  return colours::panic;
        case Status::Running: return colours::accent;
        case Status::Info:    return colours::paused;
        default:              return colours::textFaint;
    }
}

// Sinuston 440 Hz mit −24 dBFS auf einem gewählten Ausgang
struct ToneCallback : juce::AudioIODeviceCallback
{
    std::atomic<int> channel { -1 };
    double phase = 0.0, rate = 48000.0;
    void audioDeviceAboutToStart (juce::AudioIODevice* d) override { rate = d != nullptr ? d->getCurrentSampleRate() : 48000.0; }
    void audioDeviceStopped () override {}
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut, int n, const juce::AudioIODeviceCallbackContext&) override
    {
        for (int c = 0; c < numOut; ++c)
            if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], n);
        const int ch = channel.load();
        if (ch < 0 || ch >= numOut || out[ch] == nullptr) return;
        const double step = juce::MathConstants<double>::twoPi * 440.0 / rate;
        for (int i = 0; i < n; ++i)
        {
            out[ch][i] = 0.063f * (float) std::sin (phase);
            phase += step;
        }
        if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
    }
};
} // namespace

class HardwareTestWindow::Content : public juce::Component, private juce::Timer
{
public:
    explicit Content (ShowController& c) : controller (c)
    {
        setSize (820, 700);
        addAndMakeVisible (title);
        title.setText (tr ("Hardware-Test"), juce::dontSendNotification);
        title.setFont (uiFont (22.0f, true));
        title.setColour (juce::Label::textColourId, colours::text);

        addAndMakeVisible (intro);
        intro.setFont (uiFont (13.0f));
        intro.setColour (juce::Label::textColourId, colours::textDim);
        intro.setJustificationType (juce::Justification::topLeft);
        intro.setText (tr ("Schließe die Geräte an und prüfe sie der Reihe nach. „Alle automatischen Tests“ läuft ohne Ton, Licht oder Pult-Eingriff; "
                           "die Tests mit „…“ lösen etwas am Gerät aus und fragen vorher nach. Danach „Bericht speichern“ – "
                           "die Datei zeigt alles, was nicht funktioniert hat."), juce::dontSendNotification);

        for (auto* b : { &runAll, &save, &copy, &openFolder })
            addAndMakeVisible (*b);
        runAll.setButtonText (tr ("Alle automatischen Tests"));
        save.setButtonText (tr ("Bericht speichern"));
        copy.setButtonText (tr ("Bericht kopieren"));
        openFolder.setButtonText (tr ("Berichte-Ordner öffnen"));
        runAll.onClick = [this] { runAutomatic(); };
        save.onClick = [this] { saveReport (true); };
        copy.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (buildReport()); setSummary (tr ("Bericht in die Zwischenablage kopiert.")); };
        openFolder.onClick = [this] { folder().createDirectory(); folder().revealToUser(); };

        addAndMakeVisible (summary);
        summary.setFont (uiFont (13.0f, true));
        summary.setColour (juce::Label::textColourId, colours::accent);

        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&list, false);
        viewport.setScrollBarsShown (true, false);

        buildRows();
        for (auto& r : rows) list.addAndMakeVisible (*r);
        layoutRows();
    }

    ~Content () override
    {
        stopTimer();
        controller.devices().removeAudioCallback (&tone);
        if (savedLearn) controller.control().midiLearn = nullptr;
    }

    void resized () override
    {
        auto r = getLocalBounds().reduced (18);
        title.setBounds (r.removeFromTop (32));
        intro.setBounds (r.removeFromTop (56));
        auto bar = r.removeFromTop (34);
        runAll.setBounds (bar.removeFromLeft (210));
        bar.removeFromLeft (8);
        save.setBounds (bar.removeFromLeft (150));
        bar.removeFromLeft (8);
        copy.setBounds (bar.removeFromLeft (140));
        bar.removeFromLeft (8);
        openFolder.setBounds (bar.removeFromLeft (190));
        summary.setBounds (r.removeFromTop (28));
        viewport.setBounds (r);
        layoutRows();
    }

    void paint (juce::Graphics& g) override { g.fillAll (colours::background); }

private:
    // ------------------------------------------------------------------ Zeilen
    struct Row : juce::Component
    {
        Row (Content& o, juce::String t, juce::String h, bool interactiveTest, std::function<void (Row&)> fn)
            : owner (o), title (std::move (t)), hint (std::move (h)), interactive (interactiveTest), run (std::move (fn))
        {
            addAndMakeVisible (button);
            button.setButtonText (interactive ? tr ("Testen …") : tr ("Testen"));
            button.onClick = [this] { owner.start (*this); };
        }

        void set (Status s, const juce::String& text)
        {
            status = s;
            detail = text;
            repaint();
            owner.updateSummary();
        }

        void resized () override { button.setBounds (getWidth() - 100, 12, 88, 30); }

        void paint (juce::Graphics& g) override
        {
            drawCard (g, getLocalBounds().toFloat().reduced (0.5f), 8.0f);
            const auto col = statusColour (status);
            g.setColour (col);
            g.fillEllipse (14.0f, 20.0f, 14.0f, 14.0f);
            g.setColour (colours::text);
            g.setFont (uiFont (15.0f, true));
            g.drawText (title, 40, 8, getWidth() - 270, 22, juce::Justification::centredLeft);
            g.setColour (col);
            g.setFont (uiFont (12.0f, true));
            g.drawText (tr (statusText (status)), getWidth() - 200, 8, 90, 22, juce::Justification::centredRight);
            g.setColour (colours::textDim);
            g.setFont (uiFont (12.5f));
            g.drawFittedText (detail.isEmpty() ? hint : detail, 40, 30, getWidth() - 150, getHeight() - 36, juce::Justification::topLeft, 6, 1.0f);
        }

        Content& owner;
        juce::String title, hint, detail;
        bool interactive;
        std::function<void (Row&)> run;
        Status status = Status::Open;
        juce::TextButton button;
    };

    void layoutRows ()
    {
        int y = 0;
        const int w = std::max (400, viewport.getWidth() - viewport.getScrollBarThickness() - 4);
        for (auto& r : rows)
        {
            const int h = 50 + 17 * std::min (6, 1 + std::max (r->detail.length(), r->hint.length()) / 105);
            r->setBounds (0, y, w, h);
            y += h + 8;
        }
        list.setSize (w, y);
    }

    void start (Row& r)
    {
        r.set (Status::Running, tr ("läuft …"));
        r.run (r);
        layoutRows();
    }

    void runAutomatic ()
    {
        for (auto& r : rows)
            if (! r->interactive)
            {
                start (*r);
                if (r->status == Status::Running) r->set (Status::Warning, tr ("keine Antwort"));
            }
    }

    void updateSummary ()
    {
        int ok = 0, warn = 0, bad = 0, open = 0;
        for (auto& r : rows)
            switch (r->status)
            {
                case Status::Ok: ++ok; break;
                case Status::Warning: ++warn; break;
                case Status::Failed: ++bad; break;
                case Status::Open: case Status::Running: ++open; break;
                default: break;
            }
        setSummary (juce::String (ok) + tr (" in Ordnung   ") + juce::String (warn) + tr (" Warnungen   ") + juce::String (bad) + tr (" Fehler   ") + juce::String (open) + tr (" offen"));
    }

    void setSummary (const juce::String& t) { summary.setText (t, juce::dontSendNotification); }

    // ------------------------------------------------------------------ Tests
    void buildRows ()
    {
        auto add = [this] (juce::String t, juce::String h, bool interactive, std::function<void (Row&)> fn)
        {
            rows.push_back (std::make_unique<Row> (*this, std::move (t), std::move (h), interactive, std::move (fn)));
        };

        add (tr ("Vorab-Prüfung"), tr ("Prüft Mediendateien, Ziele, Bildschirme, Geräte und den Speicherstand der geöffneten Show."), false,
             [this] (Row& r) { testPreflight (r); });
        add (tr ("Audio-Gerät"), tr ("Ist ein Audio-Gerät geöffnet? Name, Abtastrate, Puffer und Kanäle."), false, [this] (Row& r) { testAudio (r); });
        add (tr ("Testton …"), tr ("Spielt 1 Sekunde Sinuston (leise, −24 dBFS) auf einem Ausgang deiner Wahl – du bestätigst, ob du ihn hörst."), true,
             [this] (Row& r) { testTone (r); });
        add (tr ("MIDI-Geräte"), tr ("Listet MIDI-Ein- und Ausgänge und prüft, ob die in der Show eingestellten Geräte da sind."), false, [this] (Row& r) { testMidiDevices (r); });
        add (tr ("MIDI-Eingang …"), tr ("Wartet 8 Sekunden: drücke jetzt eine Taste am MIDI-Gerät."), true, [this] (Row& r) { testMidiInput (r); });
        add (tr ("Netzwerk-Ziele"), tr ("Verbindet sich mit jedem TCP-Ziel (z. B. Avantis, Port 51325); UDP-Ziele lassen sich nur auf Namen und Adresse prüfen."), false,
             [this] (Row& r) { testNetwork (r); });
        add (tr ("Pult: Kanal stumm …"), tr ("Schaltet einen von dir gewählten Kanal 1,5 Sekunden stumm und wieder frei – du bestätigst am Pult."), true,
             [this] (Row& r) { testAvantis (r); });
        add (tr ("Kameras"), tr ("Öffnet jede Kamera und wartet auf Bilder."), false, [this] (Row& r) { testCameras (r); });
        add (tr ("Bildschirme"), tr ("Listet angeschlossene Bildschirme mit Auflösung."), false, [this] (Row& r) { testDisplays (r); });
        add (tr ("Licht-Einstellungen"), tr ("Prüft Art-Net/sACN-Ziel und Scheinwerfer (Universum, Adresse)."), false, [this] (Row& r) { testLightConfig (r); });
        add (tr ("Licht: Scheinwerfer an …"), tr ("Setzt einen von dir gewählten Scheinwerfer 2 Sekunden auf 25 % und danach auf 0 – du bestätigst, ob er leuchtet."), true,
             [this] (Row& r) { testLightLive (r); });
        add (tr ("Fernbedienung"), tr ("Ist der Webserver erreichbar? Im Browser des Rechners selbst; Handy-Zugriff prüfst du mit dem QR-Code."), false,
             [this] (Row& r) { testRemote (r); });
        add (tr ("Speicherplatz und Arbeitsspeicher"), tr ("Genug Platz für Protokolle, Absturzberichte und Aufnahmen?"), false, [this] (Row& r) { testResources (r); });
    }

    void testPreflight (Row& r)
    {
        const auto items = app::runPreflight (controller);
        int bad = 0, warn = 0;
        juce::StringArray lines;
        for (auto& i : items)
        {
            if (i.level == app::PreflightItem::Level::Error) ++bad;
            else if (i.level == app::PreflightItem::Level::Warning) ++warn;
            if (i.level != app::PreflightItem::Level::Ok) lines.add (i.area + ": " + i.text);
        }
        preflightLines = lines;
        r.set (bad > 0 ? Status::Failed : warn > 0 ? Status::Warning : Status::Ok,
               bad + warn == 0 ? tr ("Alles in Ordnung (" ) + juce::String ((int) items.size()) + tr (" Prüfungen)")
                               : juce::String (bad) + tr (" Fehler, ") + juce::String (warn) + tr (" Warnungen – Einzelheiten im Bericht: ") + lines.joinIntoString ("; "));
    }

    void testAudio (Row& r)
    {
        auto* dev = controller.devices().getCurrentAudioDevice();
        if (dev == nullptr) { r.set (Status::Failed, tr ("Kein Audio-Gerät geöffnet. In den Einstellungen unter Audio ein Gerät wählen.")); return; }
        const auto outs = dev->getActiveOutputChannels().countNumberOfSetBits();
        const auto ins = dev->getActiveInputChannels().countNumberOfSetBits();
        const double latencyMs = dev->getCurrentSampleRate() > 0 ? 1000.0 * dev->getOutputLatencyInSamples() / dev->getCurrentSampleRate() : 0.0;
        juce::String text = dev->getName() + " (" + dev->getTypeName() + "), " + juce::String (dev->getCurrentSampleRate(), 0) + " Hz, Puffer "
                            + juce::String (dev->getCurrentBufferSizeSamples()) + ", " + juce::String (outs) + tr (" Ausgänge, ") + juce::String (ins) + tr (" Eingänge, Ausgangs-Latenz ")
                            + juce::String (latencyMs, 1) + " ms";
        r.set (outs == 0 ? Status::Failed : (latencyMs > 40.0 ? Status::Warning : Status::Ok),
               text + (outs == 0 ? tr (" – keine Ausgangskanäle aktiv") : latencyMs > 40.0 ? tr (" – Latenz hoch, ASIO und kleineren Puffer wählen") : juce::String()));
    }

    void testTone (Row& r)
    {
        auto* dev = controller.devices().getCurrentAudioDevice();
        if (dev == nullptr) { r.set (Status::Failed, tr ("Kein Audio-Gerät geöffnet.")); return; }
        const auto names = dev->getOutputChannelNames();
        auto* w = new juce::AlertWindow (tr ("Testton"), tr ("Auf welchem Ausgang soll der Ton erklingen? Stelle vorher die Lautstärke am Pult klein und achte auf Lautsprecher und Publikum."), juce::MessageBoxIconType::WarningIcon);
        w->addComboBox ("ausgang", [&names] { juce::StringArray s; for (int i = 0; i < names.size(); ++i) s.add (juce::String (i + 1) + "  " + names[i]); return s; }(), tr ("Ausgang"));
        w->addButton (tr ("Ton abspielen"), 1);
        w->addButton (tr ("Abbrechen"), 0);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, &r] (int res)
        {
            const int ch = w->getComboBoxComponent ("ausgang")->getSelectedItemIndex();
            if (res != 1) { r.set (Status::Open, {}); return; }
            tone.channel.store (ch);
            controller.devices().addAudioCallback (&tone);
            r.set (Status::Running, tr ("Ton läuft auf Ausgang ") + juce::String (ch + 1) + U (" …"));
            later (1200, [this, &r, ch]
            {
                tone.channel.store (-1);
                controller.devices().removeAudioCallback (&tone);
                ask (tr ("Testton"), tr ("Hast du den Ton auf Ausgang ") + juce::String (ch + 1) + tr (" gehört?"), r,
                     tr ("Ton gehört auf Ausgang ") + juce::String (ch + 1), tr ("Ton NICHT gehört auf Ausgang ") + juce::String (ch + 1) + tr (" – Verkabelung, Pult-Eingang, Gerät und Ausgangs-Patch prüfen"));
            });
        }), true);
    }

    void testMidiDevices (Row& r)
    {
        const auto ins = app::ShowControl::midiInputNames();
        const auto outs = app::ShowControl::midiOutputNames();
        const auto& c = controller.workspace().settings.control;
        juce::StringArray problems;
        if (! c.midiInput.empty() && ! ins.contains (u8 (c.midiInput))) problems.add (tr ("Eingestellter Eingang „") + u8 (c.midiInput) + tr ("“ nicht gefunden"));
        if (! c.midiOutput.empty() && ! outs.contains (u8 (c.midiOutput))) problems.add (tr ("Eingestellter Ausgang „") + u8 (c.midiOutput) + tr ("“ nicht gefunden"));
        const auto text = tr ("Eingänge: ") + (ins.isEmpty() ? tr ("keine") : ins.joinIntoString (", ")) + tr ("  ·  Ausgänge: ") + (outs.isEmpty() ? tr ("keine") : outs.joinIntoString (", "));
        r.set (! problems.isEmpty() ? Status::Failed : (ins.isEmpty() && outs.isEmpty()) ? Status::Warning : Status::Ok,
               text + (problems.isEmpty() ? juce::String() : U ("  –  ") + problems.joinIntoString ("; ")));
    }

    void testMidiInput (Row& r)
    {
        midiCount = 0;
        midiRow = &r;
        auto& ctl = controller.control();
        savedLearn = true;
        ctl.midiLearn = [this] (const juce::MidiMessage& m)
        {
            if (! m.isMidiClock() && ! m.isActiveSense()) ++midiCount;
        };
        r.set (Status::Running, tr ("Warte 8 Sekunden – bitte jetzt eine Taste oder einen Regler am MIDI-Gerät bedienen …"));
        midiDeadline = juce::Time::getMillisecondCounter() + 8000;
        startTimerHz (10);
    }

    void timerCallback () override
    {
        if (midiRow == nullptr) { stopTimer(); return; }
        const bool done = midiCount.load() > 0 || juce::Time::getMillisecondCounter() > midiDeadline;
        if (! done) return;
        stopTimer();
        controller.control().midiLearn = nullptr;
        savedLearn = false;
        auto* r = midiRow;
        midiRow = nullptr;
        if (midiCount.load() > 0)
            r->set (Status::Ok, juce::String (midiCount.load()) + tr (" MIDI-Nachricht(en) empfangen"));
        else
            r->set (Status::Failed, tr ("Nichts empfangen. Gerät angeschlossen? In den Einstellungen den richtigen MIDI-Eingang wählen (oder leer = alle)."));
    }

    void testNetwork (Row& r)
    {
        const auto& patches = controller.workspace().settings.networkPatches;
        if (patches.empty()) { r.set (Status::Info, tr ("Keine Netzwerk-Ziele eingerichtet.")); return; }
        juce::StringArray ok, bad, info;
        for (auto& p : patches)
        {
            const auto label = u8 (p.name) + " (" + u8 (p.host) + ":" + juce::String (p.port) + ")";
            if (! p.enabled) { info.add (label + tr (" – abgeschaltet")); continue; }
            if (p.host.empty()) { bad.add (label + tr (" – keine Adresse")); continue; }
            if (p.tcp || p.avantis)
            {
                juce::StreamingSocket s;
                if (s.connect (u8 (p.host), p.port, 1500)) ok.add (label + tr (" verbunden"));
                else bad.add (label + tr (" – keine Verbindung (Gerät an? Adresse und Port richtig? Gleiches Netz?)"));
            }
            else
                info.add (label + tr (" – UDP: Empfang nicht prüfbar"));
        }
        juce::StringArray all;
        all.addArray (ok); all.addArray (bad); all.addArray (info);
        r.set (! bad.isEmpty() ? Status::Failed : ok.isEmpty() ? Status::Info : Status::Ok, all.joinIntoString ("; "));
    }

    void testAvantis (Row& r)
    {
        const auto& patches = controller.workspace().settings.networkPatches;
        juce::StringArray names;
        std::vector<std::string> ids;
        std::vector<AvantisConsole> consoles;
        for (auto& p : patches)
            if (p.avantis && p.enabled) { names.add (u8 (p.name) + " (" + u8 (avantisConsoleName (avantisConsoleFromInt (p.console))) + ", " + u8 (p.host) + ")"); ids.push_back (p.id); consoles.push_back (avantisConsoleFromInt (p.console)); }
        if (ids.empty()) { r.set (Status::Info, tr ("Kein Pult-Ziel (Avantis, dLive, SQ) eingerichtet (Einstellungen → Netzwerk).")); return; }
        auto* w = new juce::AlertWindow (tr ("Pult: Kanal stumm"), tr ("ACHTUNG: Der Kanal wird 1,5 Sekunden stumm geschaltet und danach FREIGEGEBEN. War er vorher schon stumm, ist er danach frei. Wähle einen unkritischen Kanal, bei dem gerade nichts läuft."), juce::MessageBoxIconType::WarningIcon);
        w->addComboBox ("ziel", names, tr ("Pult"));
        juce::StringArray kinds;
        for (auto& k : avantisKinds (AvantisConsole::DLive)) kinds.add (u8 (k.label)); // Arten des größten Pults; passt die Auswahl nicht zum Ziel, meldet der Test das
        w->addComboBox ("art", kinds, tr ("Kanalart"));
        w->addTextEditor ("nr", "1", tr ("Kanalnummer"));
        w->addButton (tr ("Mute testen"), 1);
        w->addButton (tr ("Abbrechen"), 0);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, &r, ids, consoles] (int res)
        {
            if (res != 1) { r.set (Status::Open, {}); return; }
            AvantisMute m;
            m.kind = avantisKinds (AvantisConsole::DLive)[(size_t) w->getComboBoxComponent ("art")->getSelectedItemIndex()].kind;
            m.number = w->getTextEditorContents ("nr").getIntValue();
            const auto which = (size_t) std::max (0, w->getComboBoxComponent ("ziel")->getSelectedItemIndex());
            const auto patch = ids[which];
            const auto console = consoles[which];
            if (! avantisHasKind (m.kind, console)) { r.set (Status::Failed, tr ("Diese Kanalart gibt es an diesem Pult nicht")); return; }
            if (m.number < 1 || m.number > avantisKindInfo (m.kind, console).count) { r.set (Status::Failed, tr ("Ungültige Kanalnummer für diese Kanalart")); return; }
            const auto name = u8 (avantisKindInfo (m.kind, console).label) + " " + juce::String (m.number);
            m.on = true;
            controller.control().testSend (patch, avantisMuteText (m, console));
            r.set (Status::Running, name + tr (" ist jetzt stumm (1,5 s) …"));
            later (1500, [this, &r, patch, m, name, console]
            {
                auto off = m;
                off.on = false;
                controller.control().testSend (patch, avantisMuteText (off, console));
                later (500, [this, &r, name]
                {
                    ask (tr ("Avantis"), tr ("Hat das Pult ") + name + tr (" kurz stumm geschaltet und wieder freigegeben?"), r,
                         tr ("Mute an/aus am Pult bestätigt: ") + name,
                         tr ("Mute am Pult NICHT bestätigt (") + name + tr (") – Basis-MIDI-Kanal und TCP/IP-Freigabe am Pult (Avantis/dLive: Utility → Control → MIDI; SQ: Setup → Control → MIDI) prüfen"));
                });
            });
        }), true);
    }

    void testCameras (Row& r)
    {
        const auto devs = media::CameraSource::listDevices();
        if (devs.empty()) { r.set (Status::Warning, tr ("Keine Kamera gefunden. Angeschlossen? Von einem anderen Programm belegt?")); return; }
        juce::StringArray ok, bad;
        int n = 0;
        for (auto& d : devs)
        {
            if (n++ >= 6) break;
            auto cam = media::CameraSource::acquire (d.device);
            const bool frames = cam != nullptr && cam->waitForFrames (3, 5000);
            if (frames) ok.add (u8 (d.label) + tr (": Bild ok"));
            else bad.add (u8 (d.label) + tr (": kein Bild") + (cam != nullptr && ! cam->error().empty() ? " (" + u8 (cam->error()) + ")" : juce::String()));
        }
        juce::StringArray all;
        all.addArray (ok); all.addArray (bad);
        r.set (bad.isEmpty() ? Status::Ok : Status::Failed, all.joinIntoString ("; "));
    }

    void testDisplays (Row& r)
    {
        const auto& ds = juce::Desktop::getInstance().getDisplays().displays;
        juce::StringArray names;
        for (auto& d : ds)
            names.add (juce::String (d.totalArea.getWidth()) + U ("×") + juce::String (d.totalArea.getHeight()) + (d.isMain ? tr (" (Hauptschirm)") : juce::String()) + " @" + juce::String (d.scale, 2) + "x");
        r.set (ds.size() > 1 ? Status::Ok : Status::Info,
               juce::String (ds.size()) + tr (" Bildschirm(e): ") + names.joinIntoString ("; ")
               + (ds.size() > 1 ? juce::String() : tr (" – nur ein Bildschirm: für Beamer/Stage einen zweiten anschließen")));
    }

    void testLightConfig (Row& r)
    {
        const auto& l = controller.workspace().settings.light;
        if (l.fixtures.empty()) { r.set (Status::Info, tr ("Keine Scheinwerfer eingerichtet.")); return; }
        juce::StringArray problems;
        if (! l.artnet && ! l.sacn) problems.add (tr ("Weder Art-Net noch sACN eingeschaltet"));
        for (auto& f : l.fixtures)
            if (f.address < 1 || f.address + (int) f.channels.size() - 1 > 512)
                problems.add (tr ("Scheinwerfer „") + u8 (f.name) + tr ("“: Adresse ") + juce::String (f.address) + tr (" + ") + juce::String ((int) f.channels.size()) + tr (" Kanäle passt nicht in 512"));
        r.set (problems.isEmpty() ? Status::Ok : Status::Failed,
               juce::String ((int) l.fixtures.size()) + tr (" Scheinwerfer, ") + (l.artnet ? U ("Art-Net → ") + u8 (l.artnetHost) : juce::String()) + (l.sacn ? tr (" sACN") : juce::String())
               + (problems.isEmpty() ? juce::String() : U ("  –  ") + problems.joinIntoString ("; ")));
    }

    void testLightLive (Row& r)
    {
        const auto& l = controller.workspace().settings.light;
        if (l.fixtures.empty()) { r.set (Status::Info, tr ("Keine Scheinwerfer eingerichtet.")); return; }
        juce::StringArray names;
        for (auto& f : l.fixtures) names.add (u8 (f.name) + "  (U" + juce::String (f.universe) + " / " + juce::String (f.address) + ")");
        auto* w = new juce::AlertWindow (tr ("Licht-Test"), tr ("Der gewählte Scheinwerfer wird 2 Sekunden auf 25 % gesetzt und danach auf 0. Achte darauf, dass niemand geblendet wird."), juce::MessageBoxIconType::WarningIcon);
        w->addComboBox ("fix", names, tr ("Scheinwerfer"));
        w->addButton (tr ("Einschalten"), 1);
        w->addButton (tr ("Abbrechen"), 0);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, &r] (int res)
        {
            if (res != 1) { r.set (Status::Open, {}); return; }
            const auto& fx = controller.workspace().settings.light.fixtures;
            const int idx = w->getComboBoxComponent ("fix")->getSelectedItemIndex();
            if (idx < 0 || idx >= (int) fx.size()) return;
            const auto f = fx[(size_t) idx];
            const auto param = f.channels.empty() ? std::string ("intensity") : f.channels.front();
            controller.dmx().setLevel (f.id, param, 25.0);
            r.set (Status::Running, u8 (f.name) + tr (" leuchtet jetzt (2 s) …"));
            later (2000, [this, &r, f, param]
            {
                controller.dmx().setLevel (f.id, param, 0.0);
                ask (tr ("Licht"), tr ("Hat Scheinwerfer „") + u8 (f.name) + tr ("“ geleuchtet?"), r,
                     tr ("Scheinwerfer „") + u8 (f.name) + tr ("“ hat geleuchtet"),
                     tr ("Scheinwerfer „") + u8 (f.name) + tr ("“ hat NICHT geleuchtet – Adresse/Universum, Art-Net-Knoten (IP, gleiches Netz) und Gerätekanal-Belegung prüfen"));
            });
        }), true);
    }

    void testRemote (Row& r)
    {
        const auto& c = controller.workspace().settings.control;
        if (! c.remoteEnabled) { r.set (Status::Info, tr ("Fernbedienung ist aus (Knopf „Fernbedienung“ oben).")); return; }
        juce::StreamingSocket s;
        if (! s.connect ("127.0.0.1", c.remotePort, 1500))
        { r.set (Status::Failed, tr ("Webserver auf Port ") + juce::String (c.remotePort) + tr (" antwortet nicht (Port belegt?)")); return; }
        const juce::String req = "GET /api/state HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n";
        s.write (req.toRawUTF8(), (int) req.getNumBytesAsUTF8());
        char buf[64] = {};
        const int got = s.waitUntilReady (true, 2000) == 1 ? s.read (buf, 63, false) : 0;
        const juce::String head (buf);
        const auto addr = controller.control().remoteAddresses();
        r.set (head.contains (" 200 ") || head.contains (" 401 ") ? Status::Ok : Status::Failed,
               got > 0 ? tr ("Webserver antwortet. Adresse im Netz: ") + (addr.isEmpty() ? tr ("unbekannt") : addr.joinIntoString (" oder "))
                       : tr ("Webserver nimmt Verbindungen an, antwortet aber nicht"));
    }

    void testResources (Row& r)
    {
        const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        const double freeGb = (double) docs.getBytesFreeOnVolume() / 1.0e9;
        const auto ramMb = (int) juce::SystemStats::getMemorySizeInMegabytes();
        r.set (freeGb < 1.0 ? Status::Failed : freeGb < 5.0 ? Status::Warning : Status::Ok,
               tr ("Freier Platz (Dokumente): ") + juce::String (freeGb, 1) + tr (" GB, Arbeitsspeicher: ") + juce::String (ramMb / 1024.0, 1) + " GB, "
               + juce::String (juce::SystemStats::getNumCpus()) + tr (" CPU-Kerne"));
    }

    // ------------------------------------------------------------------ Hilfen
    void later (int ms, std::function<void()> fn)
    {
        juce::Timer::callAfterDelay (ms, [alive = std::weak_ptr<int> (aliveToken), fn = std::move (fn)]
        {
            if (alive.lock()) fn();
        });
    }

    void ask (const juce::String& title, const juce::String& question, Row& r, const juce::String& yes, const juce::String& no)
    {
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                                          .withTitle (title).withMessage (question)
                                          .withButton (tr ("Ja, funktioniert"), 1).withButton (tr ("Nein, funktioniert nicht"), 0),
                                      [&r, yes, no] (int res)
                                      {
                                          if (res == 1) r.set (Status::Ok, yes);
                                          else r.set (Status::Failed, no);
                                      });
    }

    // ------------------------------------------------------------------ Bericht
    static juce::File folder () { return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio").getChildFile ("Testberichte"); }

    juce::String buildReport () const
    {
        juce::String t;
        const auto now = juce::Time::getCurrentTime();
        t << U ("AVC Studio – Hardware-Testbericht\n") << now.formatted ("%d.%m.%Y %H:%M:%S") << "\n";
        if (auto* a = juce::JUCEApplicationBase::getInstance()) t << "Version: " << a->getApplicationVersion() << "\n";
        t << "System: " << juce::SystemStats::getOperatingSystemName() << ", " << juce::SystemStats::getCpuModel() << ", "
          << juce::SystemStats::getNumCpus() << " Kerne, " << (int) juce::SystemStats::getMemorySizeInMegabytes() << " MB RAM\n\n";

        juce::StringArray failed, warned;
        for (auto& r : rows)
        {
            if (r->status == Status::Failed) failed.add (r->title.trimCharactersAtEnd (U (" …")) + ": " + r->detail);
            else if (r->status == Status::Warning) warned.add (r->title.trimCharactersAtEnd (U (" …")) + ": " + r->detail);
        }
        t << "=== WAS NICHT FUNKTIONIERT ===\n";
        if (failed.isEmpty()) t << U ("(nichts – kein Test ist fehlgeschlagen)\n");
        for (auto& f : failed) t << "[FEHLER] " << f << "\n";
        for (auto& w : warned) t << "[WARNUNG] " << w << "\n";

        t << "\n=== ALLE TESTS ===\n";
        for (auto& r : rows)
            t << "[" << tr (statusText (r->status)) << "] " << r->title.trimCharactersAtEnd (U (" …")) << (r->detail.isEmpty() ? juce::String() : U (" – ") + r->detail) << "\n";

        if (! preflightLines.isEmpty())
        {
            t << U ("\n=== VORAB-PRÜFUNG (nicht in Ordnung) ===\n");
            for (auto& l : preflightLines) t << "- " << l << "\n";
        }

        t << "\n=== PROGRAMMPROTOKOLL (letzte 200 Zeilen) ===\n";
        const auto logs = controller.logLines();
        for (size_t i = logs.size() > 200 ? logs.size() - 200 : 0; i < logs.size(); ++i)
            t << logs[i].time.formatted ("%H:%M:%S") << "  " << logs[i].text << "\n";
        return t;
    }

    void saveReport (bool reveal)
    {
        folder().createDirectory();
        const auto f = folder().getChildFile ("Hardware-Test-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".txt");
        if (f.replaceWithText (buildReport(), false, false, "\r\n"))
        {
            setSummary (tr ("Bericht gespeichert: ") + f.getFullPathName());
            if (reveal) f.revealToUser();
        }
        else
            setSummary (tr ("Bericht konnte nicht gespeichert werden: ") + f.getFullPathName());
    }

    ShowController& controller;
    juce::Label title, intro, summary;
    juce::TextButton runAll, save, copy, openFolder;
    juce::Viewport viewport;
    juce::Component list;
    std::vector<std::unique_ptr<Row>> rows;
    juce::StringArray preflightLines;
    ToneCallback tone;
    std::shared_ptr<int> aliveToken = std::make_shared<int> (0);
    std::atomic<int> midiCount { 0 };
    Row* midiRow = nullptr;
    juce::uint32 midiDeadline = 0;
    bool savedLearn = false;
};

HardwareTestWindow::HardwareTestWindow (ShowController& c)
    : juce::DocumentWindow (tr ("Hardware-Test"), colours::background, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    content = new Content (c);
    setContentOwned (content, true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
}

HardwareTestWindow::~HardwareTestWindow () = default;
} // namespace avc::ui
