// AVC Studio – OpenGL-Ausgabe der Video-Stages (Vollbildfenster und Vorschau)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <atomic>

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_opengl/juce_opengl.h>

#include "audio/EngineClock.h"
#include "video/VideoEngine.h"

#include <memory>
#include <string>
#include <vector>

namespace avc::media
{
// Zeichnet eine Stage per OpenGL: Ebenen in ein Bild in Stage-Auflösung rendern
// (Geometrie, Deckkraft, Blend-Modes), danach skaliert in die Komponente ausgeben.
class StageView : public juce::Component, private juce::OpenGLRenderer
{
public:
    // region: Ausschnitt der Stage in Pixeln (leer = ganze Stage); monitor: Vorschau mit Rahmen
    StageView (VideoEngine& engine, EngineClock& clock, const avc::VideoStage& stage,
               juce::Rectangle<int> region, bool monitor);
    ~StageView() override;

    void setStage (const avc::VideoStage& stage, juce::Rectangle<int> region);
    // Projektor-Einstellungen eines Ausgangs: Eckpunkt-Entzerrung, weiche Kanten, Maske
    void setOutput (const avc::StageOutput& o);
    // Testbild statt Inhalt auf allen Ausgängen (zum Ausrichten von Projektoren)
    static inline std::atomic<bool> testPattern { false };
    // Stage zusätzlich als NDI-Quelle senden (Name leer = aus); nur für unsichtbare NDI-Fenster
    void setNdiName (const std::string& name);
    void setSpoutName (const std::string& name);
    const std::string& stageId () const { return stageIdent; }
    void paint (juce::Graphics&) override;

private:
    void newOpenGLContextCreated () override;
    void renderOpenGL () override;
    void openGLContextClosing () override;

    struct Gpu;
    std::unique_ptr<Gpu> gpu;

    VideoEngine& engine;
    EngineClock& clock;
    juce::OpenGLContext context;
    juce::CriticalSection stageLock;
    std::string stageIdent;
    int stageW = 1920, stageH = 1080;
    juce::Rectangle<int> region;
    avc::StageOutput output;            // nur Ausgabefenster; Vorschau zeigt die Stage unverzerrt
    bool hasOutput = false;
    juce::Image maskImage;
    std::string ndiName;                 // gesetzt: Bild nach dem Zusammensetzen als NDI senden
    std::string spoutName;               // gesetzt: Bild als Spout-Sender anbieten (Windows)
    std::unique_ptr<struct NdiOut> ndi;  // nur Render-Thread
    std::uint64_t maskVersion = 0;
    bool isMonitor;
    juce::String stageName;
};

// Verwaltet die Ausgabefenster aller Stages
class StageManager
{
public:
    StageManager (VideoEngine& engine, EngineClock& clock);
    ~StageManager();

    void configure (const std::vector<avc::VideoStage>& stages);
    void setOutputsVisible (bool visible);
    bool areOutputsVisible () const { return outputsVisible; }
    // Eingebettete Vorschau einer Stage; der Aufrufer besitzt die Komponente
    juce::Component* createMonitor (const std::string& stageId);
    // Für den Einstellungsdialog: Namen der Bildschirme (Index 0 = Hauptbildschirm)
    static juce::StringArray displayNames ();
    /** Bei Bildschirmwechsel (Beamer ab-/angesteckt, Auflösung geändert) die Ausgabefenster neu aufbauen; gibt true zurück, wenn es geschah. */
    bool checkDisplays ();

private:
    class OutputWindow;
    void rebuild ();

    VideoEngine& engine;
    EngineClock& clock;
    std::vector<avc::VideoStage> stages;
    std::vector<std::unique_ptr<OutputWindow>> windows;
    class NdiWindow;
    std::vector<std::unique_ptr<NdiWindow>> ndiWindows;
    bool outputsVisible = false;
    juce::String displaySignature;
};
} // namespace avc::media
