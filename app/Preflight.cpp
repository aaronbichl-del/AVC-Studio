// AVC Studio – Vorab-Prüfung
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Preflight.h"

#include "AppHost.h"
#include "ExtraAudioDevices.h"
#include "ShowController.h"
#include "StageRenderer.h"
#include "Theme.h"
#include "video/Ndi.h"
#include "video/Spout.h"

#include <juce_audio_devices/juce_audio_devices.h>

namespace avc::app
{
using ui::tr;

namespace
{
juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
juce::String cueLabel (const Cue& c) { return tr ("Cue ") + u8 (c.number.empty() ? c.displayName() : c.number + "  " + c.displayName()); }
}

PreflightItem::Level worstLevel (const std::vector<PreflightItem>& items)
{
    auto w = PreflightItem::Level::Ok;
    for (auto& i : items) w = std::max (w, i.level);
    return w;
}

std::vector<PreflightItem> runPreflight (ShowController& c)
{
    using L = PreflightItem::Level;
    std::vector<PreflightItem> out;
    auto add = [&] (L level, const char* area, const juce::String& text) { out.push_back ({ level, tr (area), text }); };

    // Audio: Hauptgerät und weitere Geräte der Patches
    if (auto* dev = c.devices().getCurrentAudioDevice())
        add (L::Ok, "Audio", dev->getName() + " · " + juce::String (dev->getCurrentSampleRate() / 1000.0, 1) + " kHz · "
                                 + juce::String (dev->getCurrentBufferSizeSamples()) + tr (" Samples"));
    else
        add (L::Error, "Audio", tr ("Kein Audiogerät geöffnet – Ton bleibt stumm (Einstellungen → Audiogerät)"));

    Workspace snapshot (false);
    std::vector<std::pair<juce::String, std::string>> broken, noTarget;
    int cueCount = 0, lightCues = 0;
    {
        ShowController::Guard g (c.modelLock());
        auto& w = c.workspace();
        for (auto& p : w.settings.patches)
            if (! p.device.empty())
            {
                const bool open = c.extraAudio().outputChannels (p.device) > 0;
                add (open ? L::Ok : L::Error, "Audio", tr ("Patch „") + u8 (p.name) + tr ("“ auf ") + u8 (p.device) + ": "
                                                           + c.extraAudio().status (p.device));
            }
        w.forEach ([&] (Cue& cue)
        {
            ++cueCount;
            if (cue.type == CueType::Light) ++lightCues;
            if (! cue.armed) return;
            std::string why;
            if (isMediaCue (cue.type)) why = c.host().brokenReason (cue);
            if (! why.empty()) broken.push_back ({ cueLabel (cue), why });
            if (needsCueTarget (cue.type) && w.find (c.engine().effectiveTarget (cue)) == nullptr) noTarget.push_back ({ cueLabel (cue), "Kein Ziel" });
        });
        snapshot.settings = w.settings;
    }
    // Medien und Ziele
    if (broken.empty() && noTarget.empty()) add (L::Ok, "Cues", juce::String (cueCount) + tr (" Cues: alle Dateien und Ziele vorhanden"));
    for (auto& [label, why] : broken) add (L::Error, "Medien", label + ": " + u8 (why));
    for (auto& [label, why] : noTarget) add (L::Error, "Cues", label + tr (": kein Ziel"));

    // Video: Bildschirme der Ausgänge
    const int displays = juce::Desktop::getInstance().getDisplays().displays.size();
    for (auto& st : snapshot.settings.stages)
    {
        for (auto& o : st.outputs)
        {
            if (o.displayIndex < 0) continue;
            if (o.displayIndex >= displays)
                add (L::Error, "Video", tr ("Stage „") + u8 (st.name) + tr ("“: Bildschirm ") + juce::String (o.displayIndex + 1)
                                            + tr (" fehlt (angeschlossen: ") + juce::String (displays) + ")");
            else if (o.displayIndex == 0 && o.fullscreen)
                add (L::Warning, "Video", tr ("Stage „") + u8 (st.name) + tr ("“ läuft im Vollbild auf dem Hauptbildschirm (verdeckt die Bedienung)"));
            else
                add (L::Ok, "Video", tr ("Stage „") + u8 (st.name) + tr ("“ → Bildschirm ") + juce::String (o.displayIndex + 1));
        }
        if (! st.ndiName.empty() && ! media::ndi::available())
            add (L::Warning, "Video", tr ("NDI-Ausgang „") + u8 (st.ndiName) + "“: " + u8 (media::ndi::unavailableReason()));
        if (! st.spoutName.empty() && ! media::spout::available())
            add (L::Warning, "Video", tr ("Spout-Ausgang „") + u8 (st.spoutName) + "“: " + u8 (media::spout::unavailableReason()));
    }

    // Licht
    const auto& light = snapshot.settings.light;
    if (lightCues > 0 && ! light.artnet && ! light.sacn)
        add (L::Error, "Licht", juce::String (lightCues) + tr (" Licht-Cues, aber weder Art-Net noch sACN eingeschaltet"));
    else if (lightCues > 0 && light.fixtures.empty())
        add (L::Error, "Licht", tr ("Licht-Cues ohne Scheinwerfer im Patch"));
    else if (lightCues > 0)
    {
        bool network = false;
        for (auto& a : juce::IPAddress::getAllAddresses()) network = network || (! a.isIPv6 && a.toString() != "127.0.0.1");
        add (network ? L::Ok : L::Warning, "Licht",
             juce::String ((int) light.fixtures.size()) + tr (" Scheinwerfer über ") + (light.artnet ? "Art-Net" : "sACN")
                 + (network ? juce::String() : tr (" – keine Netzwerkverbindung gefunden")));
    }

    // Show Control: MIDI-Eingang
    const auto& ctl = snapshot.settings.control;
    if (! ctl.midiInput.empty())
    {
        bool found = false;
        for (auto& d : juce::MidiInput::getAvailableDevices()) found = found || d.name.toStdString() == ctl.midiInput;
        add (found ? L::Ok : L::Error, "MIDI", tr ("MIDI-Eingang „") + u8 (ctl.midiInput) + (found ? tr ("“ bereit") : tr ("“ nicht angeschlossen")));
    }

    // Backup-Rechner: Workspace-Abgleich (TCP) erreichbar?
    if (ctl.backupEnabled && ! ctl.backupHost.empty())
    {
        if (ctl.backupSync)
        {
            juce::StreamingSocket s;
            const bool ok = s.connect (u8 (ctl.backupHost), ctl.backupPort + 1, 500);
            add (ok ? L::Ok : L::Error, "Backup", tr ("Backup-Rechner ") + u8 (ctl.backupHost) + (ok ? tr (" erreichbar") : tr (" nicht erreichbar")));
        }
        else
            add (L::Warning, "Backup", tr ("Backup-Rechner ") + u8 (ctl.backupHost) + tr (": Erreichbarkeit nur mit „Workspace abgleichen“ prüfbar"));
    }

    // Workspace gespeichert?
    if (c.currentFile() == juce::File())
        add (L::Warning, "Workspace", tr ("Workspace ist noch nicht gespeichert"));
    else if (c.isDirty())
        add (L::Warning, "Workspace", tr ("Ungespeicherte Änderungen"));
    else
        add (L::Ok, "Workspace", tr ("Gespeichert: ") + c.currentFile().getFileName());

    // Speicherplatz am Workspace-Ort (Aufzeichnungen, Autosave)
    const auto dir = c.currentFile() == juce::File() ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory) : c.currentFile().getParentDirectory();
    const auto freeGb = (double) dir.getBytesFreeOnVolume() / (1024.0 * 1024.0 * 1024.0);
    add (freeGb < 2.0 ? L::Warning : L::Ok, "System", juce::String (freeGb, 1) + tr (" GB frei auf dem Laufwerk des Workspace"));

    if (! c.showMode) add (L::Warning, "Bedienung", tr ("Show-Modus ist aus (Bearbeiten möglich)"));

    // Fehler zuerst, dann Warnungen, dann OK
    std::stable_sort (out.begin(), out.end(), [] (const PreflightItem& a, const PreflightItem& b) { return a.level > b.level; });
    return out;
}
} // namespace avc::app

namespace avc::ui
{
class PreflightWindow::Content : public juce::Component, private juce::ListBoxModel
{
public:
    explicit Content (app::ShowController& c) : controller (c)
    {
        list.setModel (this);
        list.setRowHeight (30);
        list.setColour (juce::ListBox::backgroundColourId, colours::panel);
        addAndMakeVisible (list);
        again.setButtonText (tr ("Erneut prüfen"));
        again.onClick = [this] { run(); };
        addAndMakeVisible (again);
        setSize (720, 520);
        run();
    }

    void run ()
    {
        items = app::runPreflight (controller);
        list.updateContent();
        repaint();
        controller.log (tr ("Vorab-Prüfung: ") + summary());
    }

    juce::String summary () const
    {
        int errors = 0, warnings = 0;
        for (auto& i : items) { errors += i.level == app::PreflightItem::Level::Error; warnings += i.level == app::PreflightItem::Level::Warning; }
        if (errors == 0 && warnings == 0) return tr ("Alles bereit");
        return juce::String (errors) + (errors == 1 ? tr (" Fehler, ") : tr (" Fehler, ")) + juce::String (warnings) + (warnings == 1 ? tr (" Warnung") : tr (" Warnungen"));
    }

    static juce::Colour colourFor (app::PreflightItem::Level l)
    {
        return l == app::PreflightItem::Level::Error ? colours::broken : l == app::PreflightItem::Level::Warning ? colours::preWait : juce::Colour (0xff4ade80); // grün = bereit
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::panel);
        // Ampel
        auto top = getLocalBounds().reduced (14).removeFromTop (56);
        const auto worst = app::worstLevel (items);
        auto lamp = top.removeFromLeft (56).toFloat().reduced (6);
        g.setColour (colourFor (worst).withAlpha (0.25f));
        g.fillEllipse (lamp.expanded (4));
        g.setColour (colourFor (worst));
        g.fillEllipse (lamp);
        top.removeFromLeft (12);
        g.setColour (colours::text);
        g.setFont (uiFont (22.0f, Weight::Bold));
        g.drawText (worst == app::PreflightItem::Level::Ok ? tr ("Bereit für die Vorstellung")
                    : worst == app::PreflightItem::Level::Warning ? tr ("Bereit – mit Hinweisen") : tr ("Nicht bereit"),
                    top.removeFromTop (30), juce::Justification::centredLeft);
        g.setColour (colours::textDim);
        g.setFont (uiFont (14.0f));
        g.drawText (summary(), top, juce::Justification::centredLeft);
    }

    void resized () override
    {
        auto r = getLocalBounds().reduced (14);
        r.removeFromTop (66);
        again.setBounds (r.removeFromBottom (32).removeFromRight (160));
        r.removeFromBottom (10);
        list.setBounds (r);
    }

    int getNumRows () override { return (int) items.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
    {
        if (row < 0 || row >= (int) items.size()) return;
        const auto& it = items[(size_t) row];
        g.setColour (colourFor (it.level));
        g.fillEllipse (juce::Rectangle<float> (10.0f, (float) h / 2.0f - 5.0f, 10.0f, 10.0f));
        g.setColour (colours::textDim);
        g.setFont (uiFont (13.0f, Weight::Bold));
        g.drawText (it.area, 30, 0, 90, h, juce::Justification::centredLeft);
        g.setColour (colours::text);
        g.setFont (uiFont (14.0f));
        g.drawText (it.text, 124, 0, w - 130, h, juce::Justification::centredLeft, true);
        g.setColour (colours::outline.withAlpha (0.5f));
        g.drawHorizontalLine (h - 1, 8.0f, (float) w - 8.0f);
    }

private:
    app::ShowController& controller;
    std::vector<app::PreflightItem> items;
    juce::ListBox list;
    juce::TextButton again;
};

PreflightWindow::PreflightWindow (app::ShowController& c)
    : juce::DocumentWindow (tr ("Vorab-Prüfung"), colours::background, juce::DocumentWindow::closeButton)
{
    content = new Content (c);
    setContentOwned (content, true);
    setUsingNativeTitleBar (true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
}

void PreflightWindow::recheck () { content->run(); }
} // namespace avc::ui
