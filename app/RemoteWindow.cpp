// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RemoteWindow.h"

#include "ShowController.h"
#include "ShowControl.h"
#include "Theme.h"

#include <qrcodegen/qrcodegen.hpp>

namespace avc::ui
{
namespace
{
// Zeichnet den QR-Code: schwarze Module auf weißem Grund mit Ruhezone (Pflicht, sonst liest ihn keine Kamera)
class QrView : public juce::Component
{
public:
    void setText (const juce::String& text)
    {
        if (text == shown) return;
        shown = text;
        modules.clear();
        size = 0;
        if (text.isNotEmpty())
        {
            const auto qr = qrcodegen::QrCode::encodeText (text.toRawUTF8(), qrcodegen::QrCode::Ecc::MEDIUM);
            size = qr.getSize();
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                    modules.push_back (qr.getModule (x, y));
        }
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds().toFloat();
        g.setColour (juce::Colours::white);
        g.fillRoundedRectangle (area, 6.0f);
        if (size == 0)
        {
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.setFont (uiFont (14.0f));
            g.drawFittedText (tr ("Aus"), getLocalBounds(), juce::Justification::centred, 1);
            return;
        }
        const int quiet = 4;
        const float cell = std::floor (std::min (area.getWidth(), area.getHeight()) / (float) (size + 2 * quiet));
        const float total = cell * (float) (size + 2 * quiet);
        const float ox = area.getX() + (area.getWidth() - total) / 2.0f + cell * quiet;
        const float oy = area.getY() + (area.getHeight() - total) / 2.0f + cell * quiet;
        g.setColour (juce::Colours::black);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (modules[(size_t) (y * size + x)])
                    g.fillRect (ox + cell * (float) x, oy + cell * (float) y, cell, cell);
    }

private:
    juce::String shown;
    std::vector<bool> modules;
    int size = 0;
};
} // namespace

class RemoteWindow::Content : public juce::Component, private juce::Timer
{
public:
    explicit Content (app::ShowController& c) : controller (c)
    {
        setSize (560, 630);
        addAndMakeVisible (title);
        title.setText (tr ("Fernbedienung im Browser"), juce::dontSendNotification);
        title.setFont (uiFont (22.0f, true));
        title.setColour (juce::Label::textColourId, colours::text);

        addAndMakeVisible (toggle);
        toggle.setClickingTogglesState (false);
        toggle.onClick = [this] { setEnabled (! enabled); };

        addAndMakeVisible (address);
        address.setFont (monoFont (20.0f, true));
        address.setJustificationType (juce::Justification::centred);
        address.setColour (juce::Label::textColourId, colours::accent);

        address.addMouseListener (this, false);
        address.setMouseCursor (juce::MouseCursor::PointingHandCursor);
        addAndMakeVisible (others);
        others.setFont (uiFont (12.0f));
        others.setJustificationType (juce::Justification::centred);
        others.setColour (juce::Label::textColourId, colours::textDim);

        addAndMakeVisible (copy);
        copy.setButtonText (tr ("Adresse kopieren"));
        copy.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (currentAddress); };

        addAndMakeVisible (qr);

        addAndMakeVisible (pinLabel);
        pinLabel.setText (tr ("Kennwort (leer = keins):"), juce::dontSendNotification);
        pinLabel.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (pin);
        pin.setColour (juce::TextEditor::backgroundColourId, colours::field);
        pin.setColour (juce::TextEditor::textColourId, colours::text);
        pin.setColour (juce::TextEditor::outlineColourId, colours::outline);
        pin.onFocusLost = [this] { applyPin(); };
        pin.onReturnKey = [this] { applyPin(); };

        addAndMakeVisible (hint);
        hint.setFont (uiFont (13.0f));
        hint.setJustificationType (juce::Justification::topLeft);
        hint.setColour (juce::Label::textColourId, colours::textDim);
        hint.setText (tr ("So geht's: Schalter einschalten, dann mit Handy oder Tablet im selben WLAN den QR-Code mit der Kamera scannen "
                          "oder die Adresse im Browser eingeben.\n\n"
                          "Zusätzliche Seiten: …/licht (Licht), …/countdown (Anzeige für die Bühne, ohne Kennwort).\n\n"
                          "Beim ersten Einschalten fragt Windows nach der Firewall: „Zugriff zulassen“ (privates Netzwerk). "
                          "Handy und Rechner müssen im selben WLAN sein – nicht Mobilfunk, nicht „Gast-WLAN“."),
                      juce::dontSendNotification);

        loadFromWorkspace();
        refresh();
        startTimer (500);
    }

    void resized () override
    {
        auto r = getLocalBounds().reduced (24);
        title.setBounds (r.removeFromTop (34));
        r.removeFromTop (8);
        toggle.setBounds (r.removeFromTop (44));
        r.removeFromTop (12);
        address.setBounds (r.removeFromTop (32));
        others.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);
        auto row = r.removeFromTop (190);
        qr.setBounds (row.withSizeKeepingCentre (190, 190));
        r.removeFromTop (6);
        copy.setBounds (r.removeFromTop (30).withSizeKeepingCentre (200, 30));
        r.removeFromTop (10);
        auto pinRow = r.removeFromTop (28);
        pinLabel.setBounds (pinRow.removeFromLeft (200));
        pin.setBounds (pinRow.removeFromLeft (180));
        r.removeFromTop (10);
        hint.setBounds (r);
    }

    void paint (juce::Graphics& g) override { g.fillAll (colours::background); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == &address) { ++addressIndex; refresh(); }
    }

private:
    void timerCallback () override { refresh(); }

    void loadFromWorkspace ()
    {
        app::ShowController::Guard g (controller.modelLock());
        const auto& s = controller.workspace().settings.control;
        enabled = s.remoteEnabled;
        pin.setText (juce::String::fromUTF8 (s.remotePin.c_str()), juce::dontSendNotification);
    }

    void setEnabled (bool on)
    {
        controller.edit (tr ("Fernbedienung"), [on] (Workspace& w) { w.settings.control.remoteEnabled = on; });
        controller.applyPatchesAndStages(); // startet bzw. beendet den Server
        enabled = on;
        refresh();
    }

    void applyPin ()
    {
        const auto text = pin.getText().trim().toStdString();
        controller.edit (tr ("Fernbedienung: Kennwort"), [text] (Workspace& w) { w.settings.control.remotePin = text; });
        controller.applyPatchesAndStages();
    }

    void refresh ()
    {
        {
            app::ShowController::Guard g (controller.modelLock());
            enabled = controller.workspace().settings.control.remoteEnabled;
        }
        const auto all = enabled ? controller.control().remoteAddresses() : juce::StringArray();
        if (addressIndex >= all.size()) addressIndex = 0;
        currentAddress = all.isEmpty() ? juce::String() : all[addressIndex];
        others.setText (all.size() > 1 ? tr ("Klappt es nicht? Auf die Adresse klicken – nächste Adresse (") + juce::String (addressIndex + 1) + "/" + juce::String (all.size()) + ")" : juce::String(),
                        juce::dontSendNotification);
        toggle.setButtonText (enabled ? tr ("Fernbedienung ist EIN – zum Ausschalten klicken") : tr ("Fernbedienung ist AUS – zum Einschalten klicken"));
        toggle.setColour (juce::TextButton::buttonColourId, enabled ? colours::goDark : colours::panelLight);
        toggle.setColour (juce::TextButton::textColourOffId, colours::text);
        const bool failed = enabled && currentAddress.isEmpty();
        address.setText (! enabled ? juce::String() : failed ? tr ("Port belegt – anderen Port in den Einstellungen wählen") : currentAddress,
                         juce::dontSendNotification);
        address.setColour (juce::Label::textColourId, failed ? colours::panic : colours::accent);
        copy.setEnabled (currentAddress.isNotEmpty());
        qr.setText (currentAddress);
    }

    app::ShowController& controller;
    juce::Label title, address, others, pinLabel, hint;
    int addressIndex = 0;
    juce::TextButton toggle, copy;
    juce::TextEditor pin;
    QrView qr;
    juce::String currentAddress;
    bool enabled = false;
};

RemoteWindow::RemoteWindow (app::ShowController& c)
    : juce::DocumentWindow (tr ("Fernbedienung"), colours::background, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new Content (c), true);
    centreWithSize (getWidth(), getHeight());
}
} // namespace avc::ui
