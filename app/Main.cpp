// AVC Studio – Programmstart
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PowerGuard.h"
#include "MainComponent.h"
#include "SplashWindow.h"
#include "Logo.h"
#include "CrashGuard.h"

#include <stdexcept>

namespace avc::ui
{
class MainWindow : public juce::DocumentWindow, private juce::ChangeListener
{
public:
    MainWindow (app::ShowController& controller, juce::ApplicationCommandManager& commands)
        : juce::DocumentWindow ("AVC Studio", colours::background, juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar (true);
        auto* main = new MainComponent (controller, commands);
        component = main;
        setContentOwned (main, true);
        commands.registerAllCommandsForTarget (main);
        commands.setFirstCommandTarget (main);
        addKeyListener (commands.getKeyMappings());
        // eigene Tastenbelegung des Benutzers laden und bei Änderungen speichern
        keyMap = &commands;
        if (auto xml = juce::XmlDocument::parse (keyFile()))
            commands.getKeyMappings()->restoreFromXml (*xml);
        commands.getKeyMappings()->addChangeListener (this);
        setMenuBar (main, 26);
        setResizable (true, true);
        setResizeLimits (1000, 650, 10000, 10000);
        centreWithSize (1440, 900);
        setVisible (true);
        toFront (true);
        main->grabKeyboardFocus();
    }

    ~MainWindow() override
    {
        if (keyMap != nullptr) keyMap->getKeyMappings()->removeChangeListener (this);
        setMenuBar (nullptr);
    }

    static juce::File keyFile ()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AVC Studio").getChildFile ("keys.xml");
    }
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        // nur Abweichungen vom Standard speichern (neue Standardtasten späterer Versionen gelten weiter)
        if (auto xml = keyMap->getKeyMappings()->createXml (true))
        {
            keyFile().getParentDirectory().createDirectory();
            xml->writeTo (keyFile());
        }
    }
    juce::ApplicationCommandManager* keyMap = nullptr;

    void closeButtonPressed () override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    MainComponent& main () { return *component; }

private:
    MainComponent* component = nullptr;
};

class Application : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName () override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion () override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed () override { return false; }

    void initialise (const juce::String& commandLine) override
    {
        {   // gespeicherte Darstellung (dunkel, hell oder wie Windows) vor dem Aufbau der Fenster setzen
            const auto mode = loadThemeMode();
            applyTheme (mode == ThemeMode::System ? juce::Desktop::getInstance().isDarkModeActive() : mode == ThemeMode::Dark);
            lookAndFeel.refreshColours();
        }
        juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
        // Absturzschutz: Bericht bei Absturz; Zustand der letzten Sitzung lesen, bevor die neue den Marker überschreibt
        app::crash::install();
        app::keepSystemAwake (true);
        juce::Desktop::setScreenSaverEnabled (false);
        if (juce::SystemStats::getEnvironmentVariable ("AVC_SHOT", {}).isEmpty()
            && juce::SystemStats::getEnvironmentVariable ("AVC_NO_RECOVERY", {}).isEmpty())
            previousSession = app::crash::readPrevious();
        // Texte in JUCE-Bausteinen (Tastenbelegung, Dateiauswahl) auf Deutsch
        juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (juce::String::fromUTF8 (
            "language: German\n"
            "\"reset to defaults\" = \"Standard wiederherstellen\"\n"
            "\"Reset to defaults\" = \"Standard wiederherstellen\"\n"
            "\"Are you sure you want to reset all the key-mappings to their default state?\" = \"Alle Tastenbelegungen auf den Standard zurücksetzen?\"\n"
            "\"Reset\" = \"Zurücksetzen\"\n"
            "\"Cancel\" = \"Abbrechen\"\n"
            "\"Open\" = \"Öffnen\"\n"
            "\"New Folder\" = \"Neuer Ordner\"\n"
            "\"Please enter the name for the folder\" = \"Name des neuen Ordners\"\n"
            "\"Create Folder\" = \"Ordner anlegen\"\n"
            "\"File already exists\" = \"Datei existiert schon\"\n"
            "\"There's already a file called: FLNM\" = \"Es gibt schon eine Datei namens FLNM\"\n"
            "\"Are you sure you want to overwrite it?\" = \"Soll sie überschrieben werden?\"\n"
            "\"Overwrite\" = \"Überschreiben\"\n"
            "\"Save\" = \"Speichern\"\n"
            "\"file:\" = \"Datei:\"\n"
            "\"folder:\" = \"Ordner:\"\n"
            "\"Go up to parent directory\" = \"Übergeordneter Ordner\"\n"
            "\"OK\" = \"OK\"\n"
            "\"Key\" = \"Taste\"\n"
            "\"Adds a new key-mapping\" = \"Neue Taste hinzufügen\"\n"
            "\"New key-mapping\" = \"Neue Taste\"\n"
            "\"Change key-mapping\" = \"Taste ändern\"\n"
            "\"Change this key-mapping\" = \"Diese Taste ändern\"\n"
            "\"Click to change this key-mapping\" = \"Klicken, um die Taste zu ändern\"\n"
            "\"Remove this key-mapping\" = \"Diese Taste entfernen\"\n"
            "\"Please press a key combination now...\" = \"Bitte jetzt die Tastenkombination drücken …\"\n"
            "\"Currently assigned to \\\"CMDN\\\"\" = \"Bisher belegt durch \\\"CMDN\\\"\"\n"
            "\"This key is already assigned to the command \\\"CMDN\\\"\" = \"Diese Taste gehört schon zum Befehl \\\"CMDN\\\"\"\n"
            "\"Do you want to re-assign it to this new command instead?\" = \"Soll sie stattdessen diesem Befehl zugeordnet werden?\"\n"
            "\"Re-assign\" = \"Neu zuordnen\"\n"), false));
        // Werkzeug: AVC_LOGO_PNG=<datei> schreibt das Logo (Symbol), AVC_LOGO_FRAMES=<ordner> die Animation als Einzelbilder
        if (renderLogo())
        {
            quit();
            return;
        }
        const bool quick = juce::SystemStats::getEnvironmentVariable ("AVC_SHOT", {}).isNotEmpty()
                           || juce::SystemStats::getEnvironmentVariable ("AVC_NO_SPLASH", {}).isNotEmpty();
        if (quick)
        {
            load();
            window = std::make_unique<MainWindow> (*controller, commands);
            startShow (commandLine);
            return;
        }
        // Startbildschirm: 5 Sekunden Animation, die Ladezeit kommt hinzu (Uhr hält während des Ladens an)
        splash = std::make_unique<SplashWindow> ([this, commandLine]
        {
            window = std::make_unique<MainWindow> (*controller, commands);
            startShow (commandLine);
            juce::MessageManager::callAsync ([this] { splash.reset(); });
        });
        // erst die Einblendung flüssig zeigen, dann laden (blockiert kurz; die Animation setzt danach nahtlos fort)
        juce::Timer::callAfterDelay (SplashWindow::kIntroMs, [this]
        {
            if (splash != nullptr)
                splash->runBlocking (tr ("Audio, Video und Show Control werden geladen …"), [this] { load(); }, tr ("Bereit"));
        });
    }

    static bool renderLogo ()
    {
        const auto png = juce::SystemStats::getEnvironmentVariable ("AVC_LOGO_PNG", {});
        const auto frames = juce::SystemStats::getEnvironmentVariable ("AVC_LOGO_FRAMES", {});
        if (png.isEmpty() && frames.isEmpty()) return false;
        auto write = [] (const juce::Image& img, const juce::File& f)
        {
            f.deleteFile();
            juce::FileOutputStream out (f);
            juce::PNGImageFormat().writeImageToStream (img, out);
        };
        if (png.isNotEmpty())
        {
            // Programmsymbol: Logo auf dunkler, abgerundeter Kachel
            juce::Image img (juce::Image::ARGB, 1024, 1024, true);
            juce::Graphics g (img);
            const auto tile = juce::Rectangle<float> (40.0f, 40.0f, 944.0f, 944.0f);
            g.setColour (colours::panel);
            g.fillRoundedRectangle (tile, 200.0f);
            g.setColour (colours::outlineLight);
            g.drawRoundedRectangle (tile.reduced (4.0f), 196.0f, 8.0f);
            logo::draw (g, tile.reduced (90.0f), 10.0f, false);
            write (img, juce::File (png));
        }
        if (frames.isNotEmpty())
        {
            juce::File dir (frames);
            dir.createDirectory();
            for (int k = 0; k < 90; ++k) // 3 s bei 30 Bildern/s
            {
                juce::Image img (juce::Image::RGB, 480, 300, true);
                juce::Graphics g (img);
                g.fillAll (colours::panel);
                const float t = k / 30.0f;
                logo::draw (g, juce::Rectangle<float> (170.0f, 170.0f).withCentre ({ 240.0f, 115.0f }), t);
                const float in = juce::jlimit (0.0f, 1.0f, (t - 0.9f) / 0.6f), e = 1.0f - std::pow (1.0f - in, 3.0f);
                g.setColour (colours::text.withAlpha (e));
                g.setFont (uiFont (40.0f, Weight::Bold));
                g.drawText ("AVC Studio", juce::Rectangle<float> (0.0f, 212.0f + (1.0f - e) * 14.0f, 480.0f, 48.0f), juce::Justification::centred);
                write (img, dir.getChildFile (juce::String::formatted ("f%03d.png", k)));
            }
        }
        return true;
    }

    // Audio, Video, Licht und Show Control starten (das Hauptfenster entsteht erst danach)
    void load ()
    {
        controller = std::make_unique<app::ShowController>();
    }

    void startShow (const juce::String& commandLine)
    {
        // Video-Ausgabe automatisch zeigen, wenn ein zweiter Bildschirm angeschlossen ist
        if (juce::Desktop::getInstance().getDisplays().displays.size() > 1)
            controller->stages().setOutputsVisible (true);

        const auto file = argumentFile (commandLine);
        if (file.existsAsFile())
            window->main().openFile (file);
        else if (juce::SystemStats::getEnvironmentVariable ("AVC_SHOT", {}).isEmpty())
            window->main().checkPreviousSession (previousSession);

        // Prüfhilfe: AVC_TEST_QUIT=<ms> beendet das Programm regulär nach der Wartezeit (Sitzungsmarker prüfen)
        if (const int ms = juce::SystemStats::getEnvironmentVariable ("AVC_TEST_QUIT", "0").getIntValue(); ms > 0)
            juce::Timer::callAfterDelay (ms, [] { juce::JUCEApplication::quit(); });

        // Prüfhilfe: AVC_TEST_CRASH=segv|throw|abort lässt das Programm nach 4 s absichtlich abstürzen (Absturzbericht prüfen)
        if (const auto crashKind = juce::SystemStats::getEnvironmentVariable ("AVC_TEST_CRASH", {}); crashKind.isNotEmpty())
            juce::Timer::callAfterDelay (4000, [crashKind]
            {
                if (crashKind == "throw") throw std::runtime_error ("Absichtlicher Testabsturz");
                if (crashKind == "abort") std::abort();
                *static_cast<volatile int*> (nullptr) = 1;
            });

        // Prüfhilfe: AVC_TEST_DROP=<datei>;<datei>… lässt die Dateien AVC_TEST_DROP_COUNT-mal (Vorgabe 20) in die Liste fallen
        if (const auto drop = juce::SystemStats::getEnvironmentVariable ("AVC_TEST_DROP", {}); drop.isNotEmpty())
        {
            const auto files = juce::StringArray::fromTokens (drop, ";", "");
            const int count = juce::SystemStats::getEnvironmentVariable ("AVC_TEST_DROP_COUNT", "20").getIntValue();
            for (int i = 0; i < count; ++i)
                juce::Timer::callAfterDelay (1500 + i * 350, [this, files, i] { if (window != nullptr) window->main().dropFilesForTest (files, i); });
            juce::Timer::callAfterDelay (1500 + count * 350 + 1500, [] { std::fprintf (stderr, "AVC_TEST_DROP fertig\n"); juce::JUCEApplication::quit(); });
        }

        // Prüfhilfe: AVC_SHOT=<datei.png> speichert nach kurzer Zeit ein Bildschirmfoto des Hauptfensters
        // (AVC_SHOT_GO=n drückt vorher n-mal GO) und beendet das Programm.
        const auto shot = juce::SystemStats::getEnvironmentVariable ("AVC_SHOT", {});
        if (shot.isNotEmpty())
        {
            window->setBounds (0, 0, 1600, 1000);
            const int gos = juce::SystemStats::getEnvironmentVariable ("AVC_SHOT_GO", "0").getIntValue();
            if (juce::SystemStats::getEnvironmentVariable ("AVC_SHOT_OUTPUTS", {}).isNotEmpty())
                controller->stages().setOutputsVisible (true);
            juce::Timer::callAfterDelay (1500, [this, gos]
            {
                for (int i = 0; i < gos; ++i)
                    commands.invokeDirectly (0x4000, false);
                window->main().applyShotOptions();
            });
            juce::Timer::callAfterDelay (juce::SystemStats::getEnvironmentVariable ("AVC_SHOT_DELAY", "3500").getIntValue(), [this, shot]
            {
                auto img = window->createComponentSnapshot (window->getLocalBounds());
                juce::File f (shot);
                f.deleteFile();
                juce::FileOutputStream out (f);
                juce::PNGImageFormat().writeImageToStream (img, out);
                out.flush();
                quit();
            });
        }
    }

    void shutdown () override
    {
        splash.reset();
        window.reset();
        controller.reset();
        app::keepSystemAwake (false);
        app::crash::markCleanExit(); // sauber beendet: nächster Start fragt nicht nach Wiederherstellung
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    }

    void systemRequestedQuit () override
    {
        if (window == nullptr) { quit(); return; }
        if (controller->engine().anyActive())
        {
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, tr ("Cues laufen noch"),
                tr ("Es laufen noch Cues. Trotzdem beenden?"), tr ("Beenden"), tr ("Abbrechen"), nullptr,
                juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) window->main().askToSaveThen ([] { juce::JUCEApplication::quit(); }); }));
            return;
        }
        window->main().askToSaveThen ([] { juce::JUCEApplication::quit(); });
    }

    // Workspace-Datei aus der Befehlszeile (relative Pfade zum Arbeitsverzeichnis)
    static juce::File argumentFile (const juce::String& commandLine)
    {
        const auto arg = commandLine.unquoted().trim();
        return arg.isEmpty() ? juce::File() : juce::File::getCurrentWorkingDirectory().getChildFile (arg);
    }

    void anotherInstanceStarted (const juce::String& commandLine) override
    {
        const auto file = argumentFile (commandLine);
        if (window != nullptr && file.existsAsFile())
            window->main().askToSaveThen ([this, file] { window->main().openFile (file); });
    }

private:
    LookAndFeel lookAndFeel;
    juce::ApplicationCommandManager commands;
    std::unique_ptr<app::ShowController> controller;
    std::unique_ptr<MainWindow> window;
    app::crash::Previous previousSession;
    std::unique_ptr<SplashWindow> splash;
};
} // namespace avc::ui

START_JUCE_APPLICATION (avc::ui::Application)
