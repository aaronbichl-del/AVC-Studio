// AVC Studio – Tests für den Import von Lichtgeräte-Dateien (GDTF, Open Fixture Library)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "light/FixtureImport.h"

namespace lightimport
{
// verkürzte, aber gültige GDTF-Beschreibung eines Moving Heads mit zwei Modi
inline const char* kGdtf = R"(<?xml version="1.0" encoding="UTF-8"?>
<GDTF DataVersion="1.2">
  <FixtureType Name="Spot 300" LongName="Spot 300 LED" Manufacturer="Beispiel" FixtureTypeID="1">
    <DMXModes>
      <DMXMode Name="Standard" Geometry="Base">
        <DMXChannels>
          <DMXChannel Offset="1,2" Geometry="Yoke"><LogicalChannel Attribute="Pan"/></DMXChannel>
          <DMXChannel Offset="3,4" Geometry="Head"><LogicalChannel Attribute="Tilt"/></DMXChannel>
          <DMXChannel Offset="5" Geometry="Head"><LogicalChannel Attribute="Dimmer"/></DMXChannel>
          <DMXChannel Offset="6" Geometry="Head"><LogicalChannel Attribute="Shutter1"/></DMXChannel>
          <DMXChannel Offset="7" Geometry="Head"><LogicalChannel Attribute="Color1"/></DMXChannel>
          <DMXChannel Offset="8" Geometry="Head"><LogicalChannel Attribute="Gobo1"/></DMXChannel>
          <DMXChannel Offset="10" Geometry="Head"><LogicalChannel Attribute="Focus1"/></DMXChannel>
          <DMXChannel Offset="None" Geometry="Head"><LogicalChannel Attribute="Gobo1Pos"/></DMXChannel>
        </DMXChannels>
      </DMXMode>
      <DMXMode Name="Basis" Geometry="Base">
        <DMXChannels>
          <DMXChannel Offset="1" Geometry="Head"><LogicalChannel Attribute="Dimmer"/></DMXChannel>
          <DMXChannel Offset="2" Geometry="Head"><LogicalChannel Attribute="ColorAdd_R"/></DMXChannel>
          <DMXChannel Offset="3" Geometry="Head"><LogicalChannel Attribute="ColorAdd_G"/></DMXChannel>
          <DMXChannel Offset="4" Geometry="Head"><LogicalChannel Attribute="ColorAdd_B"/></DMXChannel>
        </DMXChannels>
      </DMXMode>
    </DMXModes>
  </FixtureType>
</GDTF>)";

// Gerät im Format der Open Fixture Library (Ausschnitt mit Fein-Kanal, Farben, Rad und ungenutztem Kanal)
inline const char* kOfl = R"({
  "$schema": "https://raw.githubusercontent.com/OpenLightingProject/open-fixture-library/master/schemas/fixture.json",
  "name": "Wash 7",
  "categories": ["Moving Head", "Color Changer"],
  "availableChannels": {
    "Pan": { "fineChannelAliases": ["Pan fine"], "capability": { "type": "Pan", "angleStart": "0deg", "angleEnd": "540deg" } },
    "Dimmer": { "capability": { "type": "Intensity" } },
    "Red": { "capability": { "type": "ColorIntensity", "color": "Red" } },
    "Green": { "capability": { "type": "ColorIntensity", "color": "Green" } },
    "Blue": { "capability": { "type": "ColorIntensity", "color": "Blue" } },
    "Strobe": { "capabilities": [ { "dmxRange": [0, 9], "type": "ShutterStrobe", "shutterEffect": "Open" },
                                  { "dmxRange": [10, 255], "type": "ShutterStrobe", "shutterEffect": "Strobe" } ] },
    "Gobo Wheel": { "capability": { "type": "WheelSlot", "slotNumber": 1 } }
  },
  "modes": [
    { "name": "9-channel", "channels": ["Pan", "Pan fine", "Dimmer", "Red", "Green", "Blue", "Strobe", null, "Gobo Wheel"] },
    { "name": "4-channel", "channels": ["Dimmer", "Red", "Green", "Blue"] }
  ]
})";
} // namespace lightimport

TEST_CASE ("Licht-Import: GDTF-Modi werden Gerätetypen mit Kanälen in DMX-Reihenfolge")
{
    std::string err;
    const auto defs = avc::media::importGdtfXml (lightimport::kGdtf, err);
    REQUIRE_MESSAGE (defs.size() == 2, err);
    CHECK (defs[0].name == "Beispiel Spot 300 LED (Standard)");
    const std::vector<std::string> expect { "pan", "pan_fine", "tilt", "tilt_fine", "intensity", "shutter", "color", "gobo", "frei", "focus" };
    CHECK (defs[0].channels == expect);
    CHECK (defs[1].name == "Beispiel Spot 300 LED (Basis)");
    CHECK (defs[1].channels == std::vector<std::string> { "intensity", "red", "green", "blue" });

    // als echte GDTF-Datei (ZIP mit description.xml)
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("avc-licht-import");
    dir.createDirectory();
    const auto file = dir.getChildFile ("Beispiel@Spot 300.gdtf");
    file.deleteFile();
    {
        juce::ZipFile::Builder b;
        b.addEntry (new juce::MemoryInputStream (lightimport::kGdtf, std::strlen (lightimport::kGdtf), false), 9, "description.xml", juce::Time::getCurrentTime());
        juce::FileOutputStream os (file);
        REQUIRE (b.writeToStream (os, nullptr));
    }
    err.clear();
    const auto fromFile = avc::media::importFixtureFile (file, err);
    REQUIRE_MESSAGE (fromFile.size() == 2, err);
    CHECK (fromFile[0].channels == expect);

    err.clear();
    CHECK (avc::media::importGdtfXml ("<kein/>", err).empty());
    CHECK_FALSE (err.empty());
}

TEST_CASE ("Licht-Import: Open-Fixture-Library-Gerät mit Fein-Kanal, Farben und ungenutztem Kanal")
{
    std::string err;
    const auto defs = avc::media::importOflJson (lightimport::kOfl, "beispiel", err);
    REQUIRE_MESSAGE (defs.size() == 2, err);
    CHECK (defs[0].name == "beispiel Wash 7 (9-channel)");
    CHECK (defs[0].channels == std::vector<std::string> { "pan", "pan_fine", "intensity", "red", "green", "blue", "strobe", "frei", "gobo" });
    CHECK (defs[1].channels == std::vector<std::string> { "intensity", "red", "green", "blue" });
    CHECK (avc::media::lightParamForOfl ("ShutterStrobe", "", "Shutter") == "shutter");
    CHECK (avc::media::lightParamForOfl ("ShutterStrobe", "", "Strobe") == "strobe"); // Kanalname entscheidet
}
