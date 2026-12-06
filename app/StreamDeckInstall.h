// AVC Studio – Stream-Deck-Plugin direkt installieren (ohne die Datei per Doppelklick öffnen zu müssen)
// Das Plugin wird in den Plugin-Ordner der Stream-Deck-Software entpackt; läuft die Software, wird sie
// beendet und danach neu gestartet, damit sie das Plugin lädt.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <juce_core/juce_core.h>

namespace avc::streamdeck
{
inline constexpr const char* kPluginFolder = "de.avcstudio.streamdeck.sdPlugin";

// Plugin-Ordner der Stream-Deck-Software (Windows: %APPDATA%\Elgato\StreamDeck\Plugins)
inline juce::File pluginsDir()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Application Support/com.elgato.StreamDeck/Plugins");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Elgato/StreamDeck/Plugins");
   #endif
}

// entpackt die .streamDeckPlugin-Datei (ZIP mit dem Ordner *.sdPlugin) nach target; leerer Text = erfolgreich
inline juce::String unpack (const juce::File& pluginFile, const juce::File& target)
{
    if (! pluginFile.existsAsFile())
        return juce::String::fromUTF8 ("Die Plugin-Datei „") + pluginFile.getFileName() + juce::String::fromUTF8 ("“ wurde nicht gefunden.");
    juce::ZipFile zip (pluginFile);
    if (zip.getNumEntries() == 0 || zip.getIndexOfFileName (juce::String (kPluginFolder) + "/manifest.json") < 0)
        return juce::String::fromUTF8 ("Die Plugin-Datei ist beschädigt (kein manifest.json).");
    if (! target.createDirectory())
        return juce::String::fromUTF8 ("Der Stream-Deck-Ordner „") + target.getFullPathName() + juce::String::fromUTF8 ("“ ist nicht beschreibbar.");
    const auto dest = target.getChildFile (kPluginFolder);
    if (dest.exists() && ! dest.deleteRecursively())
        return juce::String::fromUTF8 ("Das alte Plugin lässt sich nicht ersetzen – ist die Stream-Deck-Software noch geöffnet?");
    const auto r = zip.uncompressTo (target, true);
    if (r.failed()) return juce::String::fromUTF8 ("Entpacken fehlgeschlagen: ") + r.getErrorMessage();
    return dest.getChildFile ("manifest.json").existsAsFile() ? juce::String() : juce::String::fromUTF8 ("Entpacken fehlgeschlagen.");
}

#if JUCE_WINDOWS
inline juce::File streamDeckExe()
{
    for (auto base : { juce::File::globalApplicationsDirectory, juce::File::globalApplicationsDirectoryX86 })
    {
        const auto f = juce::File::getSpecialLocation (base).getChildFile ("Elgato/StreamDeck/StreamDeck.exe");
        if (f.existsAsFile()) return f;
    }
    return {};
}
#endif

// komplette Installation: Stream Deck schließen, Plugin entpacken, Stream Deck wieder starten
inline juce::String install (const juce::File& pluginFile)
{
    bool wasRunning = false;
   #if JUCE_WINDOWS
    juce::ChildProcess kill;
    if (kill.start ("taskkill /F /T /IM StreamDeck.exe", 0))
    {
        kill.waitForProcessToFinish (5000);
        wasRunning = kill.getExitCode() == 0;
        if (wasRunning) juce::Thread::sleep (1000);   // Dateien des laufenden Plugins freigeben lassen
    }
   #endif
    const auto err = unpack (pluginFile, pluginsDir());
   #if JUCE_WINDOWS
    const auto exe = streamDeckExe();
    if (wasRunning && exe.existsAsFile()) exe.startAsProcess();
   #endif
    return err;
}
}
