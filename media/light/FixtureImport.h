// AVC Studio – Lichtgeräte-Dateien importieren: GDTF (.gdtf) und Open Fixture Library (.json)
// Jeder DMX-Modus wird ein eigener Gerätetyp („Hersteller Gerät (Modus)“) mit einem Parameter je DMX-Kanal.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Workspace.h>

#include <juce_core/juce_core.h>

#include <string>
#include <vector>

namespace avc::media
{
// GDTF-Attribut (z. B. „Dimmer“, „ColorAdd_R“, „Gobo1“) → unser Parametername („intensity“, „red“, „gobo“)
std::string lightParamForGdtf (const std::string& attribute);
// OFL-Fähigkeit (Typ und ggf. Farbe) → Parametername
std::string lightParamForOfl (const std::string& capabilityType, const std::string& color, const std::string& channelName);

// GDTF aus dem Inhalt von description.xml
std::vector<LightDefinition> importGdtfXml (const juce::String& xml, std::string& error);
// GDTF-Datei (ZIP mit description.xml)
std::vector<LightDefinition> importGdtfFile (const juce::File& file, std::string& error);
// Open-Fixture-Library-Gerät (JSON); manufacturer, falls die Datei ihn nicht enthält (OFL: Ordnername)
std::vector<LightDefinition> importOflJson (const juce::String& json, const std::string& manufacturer, std::string& error);
// nach Dateiendung (.gdtf oder .json)
std::vector<LightDefinition> importFixtureFile (const juce::File& file, std::string& error);
} // namespace avc::media
