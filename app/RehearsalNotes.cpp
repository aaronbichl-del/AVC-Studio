// AVC Studio – Probennotizen
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RehearsalNotes.h"

#include "ShowController.h"
#include "Theme.h"

#include <avc/CueSheet.h>

namespace avc::ui
{
namespace
{
juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
}

CueId cueForRehearsalNote (app::ShowController& c, const CueId& list)
{
    app::ShowController::Guard g (c.modelLock());
    const auto running = c.engine().running (c.now());
    // zuletzt gestartet = kürzeste Laufzeit; nur Cues der obersten Ebene zählen nicht doppelt
    const RunInfo* best = nullptr;
    for (auto& r : running)
        if (best == nullptr || r.actionElapsed < best->actionElapsed) best = &r;
    if (best != nullptr) return best->cue;
    return c.engine().playhead (list.empty() ? c.mainListId() : list);
}

void askRehearsalNote (app::ShowController& c, const CueId& list)
{
    const CueId cue = cueForRehearsalNote (c, list);
    juce::String label;
    {
        app::ShowController::Guard g (c.modelLock());
        if (const Cue* x = c.workspace().find (cue))
            label = u8 (x->number.empty() ? x->displayName() : x->number + "  " + x->displayName());
    }
    auto* w = new juce::AlertWindow (tr ("Probennotiz"), label.isEmpty() ? tr ("Allgemeine Notiz") : tr ("Zu Cue ") + label,
                                     juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("text", {}, tr ("Notiz"));
    w->addButton (tr ("Notieren"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    if (auto* ed = w->getTextEditor ("text")) ed->setSize (420, ed->getHeight());
    w->enterModalState (true, juce::ModalCallbackFunction::create ([&c, w, cue, label] (int result)
    {
        const auto text = w->getTextEditorContents ("text").trim();
        if (result != 1 || text.isEmpty()) return;
        c.edit (tr ("Probennotiz"), [&] (Workspace& ws)
        {
            RehearsalNote n;
            n.cue = cue;
            n.cueLabel = label.toStdString();
            n.time = juce::Time::getCurrentTime().formatted ("%d.%m.%Y %H:%M").toStdString();
            n.text = text.toStdString();
            ws.rehearsalNotes.push_back (n);
            if (Cue* x = ws.find (cue)) x->flagged = true; // in der Liste sichtbar, wie „Markiert“ in QLab
        });
        c.log (tr ("Probennotiz: ") + (label.isEmpty() ? juce::String() : label + " – ") + text);
    }), true);
}

// ===================================================================== Fenster

class RehearsalNotesWindow::Content : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    Content (app::ShowController& c, std::function<void (const CueId&)> show) : controller (c), onShowCue (std::move (show))
    {
        list.setModel (this);
        list.setRowHeight (44);
        list.setMultipleSelectionEnabled (true);
        list.setColour (juce::ListBox::backgroundColourId, colours::panel);
        addAndMakeVisible (list);
        for (juce::Component* b : std::initializer_list<juce::Component*> { &add, &toggle, &remove, &goTo, &exportPdf, &hideDone }) addAndMakeVisible (*b);
        add.setButtonText (tr ("Neue Notiz"));
        toggle.setButtonText (tr ("Erledigt / offen"));
        remove.setButtonText (tr ("Löschen"));
        goTo.setButtonText (tr ("Zum Cue"));
        exportPdf.setButtonText (tr ("Als PDF …"));
        hideDone.setButtonText (tr ("Nur offene"));
        add.onClick = [this] { askRehearsalNote (controller, {}); };
        toggle.onClick = [this] { changeSelected (false); };
        remove.onClick = [this] { changeSelected (true); };
        goTo.onClick = [this] { if (auto* n = noteAt (list.getSelectedRow())) if (onShowCue) onShowCue (n->cue); };
        exportPdf.onClick = [this] { exportAsPdf(); };
        hideDone.onClick = [this] { reload(); };
        setSize (760, 520);
        reload();
        startTimer (500);
    }

    void resized () override
    {
        auto r = getLocalBounds().reduced (12);
        auto row = r.removeFromBottom (30);
        for (auto* b : { &add, &toggle, &remove, &goTo, &exportPdf })
        {
            b->setBounds (row.removeFromLeft (118));
            row.removeFromLeft (6);
        }
        hideDone.setBounds (row);
        r.removeFromBottom (8);
        list.setBounds (r);
    }

    void paint (juce::Graphics& g) override { g.fillAll (colours::panel); }

private:
    void timerCallback () override
    {
        std::string key;
        {
            app::ShowController::Guard g (controller.modelLock());
            for (auto& n : controller.workspace().rehearsalNotes) key += n.id + (n.done ? "1" : "0") + n.text;
        }
        if (key != lastKey) reload();
    }

    void reload ()
    {
        app::ShowController::Guard g (controller.modelLock());
        notes.clear();
        lastKey.clear();
        for (auto& n : controller.workspace().rehearsalNotes)
        {
            lastKey += n.id + (n.done ? "1" : "0") + n.text;
            if (! (hideDone.getToggleState() && n.done)) notes.push_back (n);
        }
        list.updateContent();
        list.repaint();
    }

    const RehearsalNote* noteAt (int row) const { return row >= 0 && row < (int) notes.size() ? &notes[(size_t) row] : nullptr; }

    void changeSelected (bool erase)
    {
        std::set<std::string> ids;
        for (int i = 0; i < list.getNumSelectedRows(); ++i)
            if (auto* n = noteAt (list.getSelectedRow (i))) ids.insert (n->id);
        if (ids.empty()) return;
        controller.edit (erase ? tr ("Probennotizen löschen") : tr ("Probennotizen abhaken"), [&] (Workspace& w)
        {
            auto& v = w.rehearsalNotes;
            if (erase) v.erase (std::remove_if (v.begin(), v.end(), [&] (const RehearsalNote& n) { return ids.count (n.id) > 0; }), v.end());
            else for (auto& n : v) if (ids.count (n.id)) n.done = ! n.done;
        });
        reload();
    }

    juce::String cueText (const RehearsalNote& n) const
    {
        app::ShowController::Guard g (controller.modelLock());
        if (const Cue* x = n.cue.empty() ? nullptr : controller.workspace().find (n.cue))
            return u8 (x->number.empty() ? x->displayName() : x->number + "  " + x->displayName());
        return n.cueLabel.empty() ? tr ("Allgemein") : u8 (n.cueLabel) + tr (" (gelöscht)");
    }

    int getNumRows () override { return (int) notes.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        auto* n = noteAt (row);
        if (n == nullptr) return;
        if (selected) { g.setColour (colours::accent.withAlpha (0.25f)); g.fillRect (0, 0, w, h); }
        const auto box = juce::Rectangle<float> (10.0f, (float) h / 2.0f - 8.0f, 16.0f, 16.0f);
        g.setColour (n->done ? juce::Colour (0xff4ade80) : colours::textDim);
        g.drawRoundedRectangle (box, 3.0f, 1.5f);
        if (n->done) { g.setFont (uiFont (14.0f, Weight::Bold)); g.drawText (juce::String::fromUTF8 ("✓"), box.toNearestInt(), juce::Justification::centred); }
        const float alpha = n->done ? 0.5f : 1.0f;
        g.setColour (colours::accent.withAlpha (alpha));
        g.setFont (uiFont (13.0f, Weight::Bold));
        g.drawText (cueText (*n), 36, 4, w - 200, 18, juce::Justification::centredLeft, true);
        g.setColour (colours::textDim.withAlpha (alpha));
        g.setFont (uiFont (12.0f));
        g.drawText (u8 (n->time), w - 160, 4, 150, 18, juce::Justification::centredRight);
        g.setColour (colours::text.withAlpha (alpha));
        g.setFont (uiFont (14.5f));
        g.drawText (u8 (n->text), 36, 22, w - 46, 20, juce::Justification::centredLeft, true);
        g.setColour (colours::outline.withAlpha (0.5f));
        g.drawHorizontalLine (h - 1, 8.0f, (float) w - 8.0f);
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        if (auto* n = noteAt (row)) if (onShowCue) onShowCue (n->cue);
    }

    void exportAsPdf ()
    {
        const auto base = controller.currentFile() == juce::File()
                              ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Probennotizen.pdf")
                              : controller.currentFile().getSiblingFile (controller.currentFile().getFileNameWithoutExtension() + " Probennotizen.pdf");
        chooser = std::make_unique<juce::FileChooser> (tr ("Probennotizen als PDF"), base, "*.pdf");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& fc)
            {
                auto file = fc.getResult();
                if (file == juce::File()) return;
                file = file.withFileExtension ("pdf");
                SimplePdf pdf;
                const double left = 40, right = SimplePdf::kWidth - 40, bottom = SimplePdf::kHeight - 40;
                double y = 0;
                int page = 0;
                auto head = [&]
                {
                    pdf.newPage();
                    ++page;
                    const auto title = controller.currentFile() == juce::File() ? tr ("Probennotizen") : controller.currentFile().getFileNameWithoutExtension() + tr (" – Probennotizen");
                    pdf.text (left, 54, title.toStdString(), 15, true);
                    pdf.text (left, 70, (tr ("Stand ") + juce::Time::getCurrentTime().formatted ("%d.%m.%Y, %H:%M")).toStdString(), 9, false, 0.35);
                    pdf.text (right - 60, bottom + 16, "Seite " + std::to_string (page), 8.5, false, 0.35);
                    y = 92;
                };
                head();
                std::vector<RehearsalNote> all;
                {
                    app::ShowController::Guard g (controller.modelLock());
                    all = controller.workspace().rehearsalNotes;
                }
                for (auto& n : all)
                {
                    if (y + 34 > bottom) head();
                    pdf.text (left, y, n.done ? "[x]" : "[  ]", 10, true, n.done ? 0.5 : 0.0);
                    pdf.text (left + 28, y, SimplePdf::fit (cueText (n).toStdString(), 300, 10, true), 10, true, n.done ? 0.5 : 0.0);
                    pdf.text (right - SimplePdf::textWidth (n.time, 9), y, n.time, 9, false, 0.4);
                    pdf.text (left + 28, y + 14, SimplePdf::fit (n.text, right - left - 28, 10), 10, false, n.done ? 0.5 : 0.0);
                    y += 22;
                    pdf.line (left, y, right, y, 0.4, 0.8);
                    y += 14;
                }
                const auto data = pdf.finish();
                if (file.replaceWithData (data.data(), data.size())) file.startAsProcess();
            });
    }

    app::ShowController& controller;
    std::function<void (const CueId&)> onShowCue;
    std::vector<RehearsalNote> notes;
    std::string lastKey;
    juce::ListBox list;
    juce::TextButton add, toggle, remove, goTo, exportPdf;
    juce::ToggleButton hideDone;
    std::unique_ptr<juce::FileChooser> chooser;
};

RehearsalNotesWindow::RehearsalNotesWindow (app::ShowController& c, std::function<void (const CueId&)> onShowCue)
    : juce::DocumentWindow (tr ("Probennotizen"), colours::panel, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new Content (c, std::move (onShowCue)), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
}
} // namespace avc::ui
