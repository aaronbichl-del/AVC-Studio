// AVC Studio – Webseite als Live-Bildquelle (mit Transparenz). Nutzt einen installierten Chromium-Browser
// (Microsoft Edge, Google Chrome oder Chromium) ohne Fenster und holt die Bilder über das DevTools-Protokoll.
// Ton der Seite spielt der Browser auf dem Standard-Audiogerät des Systems.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <memory>
#include <string>
#include <vector>

namespace avc::media
{
class BrowserPage
{
public:
    BrowserPage (const std::string& url, int width, int height);
    ~BrowserPage();

    bool ok () const { return error.empty(); }
    const std::string& errorText () const { return error; }
    // wartet bis timeoutMs auf das nächste Bild der Seite (PNG mit Alpha); false bei Zeitablauf oder Fehler
    bool nextPng (std::vector<std::uint8_t>& png, int timeoutMs);

    // gefundener Browser (leer = keiner)
    static juce::File findBrowser ();

private:
    class WebSocket;
    bool start (const std::string& url);
    int send (const juce::String& method, const juce::var& params, bool inSession);
    juce::var waitFor (int id, int timeoutMs, bool quiet = false);
    bool handle (const juce::var& msg, std::vector<std::uint8_t>* png);

    int width, height;
    std::string error;
    juce::ChildProcess process;
    juce::File profile;
    int devtoolsPort = 0;          // für Browser.close beim Beenden
    juce::String browserPath;
    std::unique_ptr<WebSocket> ws;
    juce::String session;
    bool screencast = false, lastWasError = false, gotScreencastFrame = false;
    double nextShotAt = 0.0;
    int nextId = 1;
};
} // namespace avc::media
