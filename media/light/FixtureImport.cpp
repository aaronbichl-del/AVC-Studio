// AVC Studio – Lichtgeräte-Dateien importieren (GDTF, Open Fixture Library)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "FixtureImport.h"

#include <map>

namespace avc::media
{
namespace
{
std::string lowerAscii (std::string s)
{
    for (auto& ch : s) ch = (char) std::tolower ((unsigned char) ch);
    return s;
}

// Parameternamen eindeutig machen (zweiter „color“ wird „color_2“), damit Befehle eindeutig bleiben
void makeUnique (std::vector<std::string>& channels)
{
    std::map<std::string, int> seen;
    for (auto& c : channels)
        if (int n = ++seen[c]; n > 1) c += "_" + std::to_string (n);
}

std::string definitionName (const std::string& manufacturer, const std::string& model, const std::string& mode, size_t modeCount)
{
    std::string n = manufacturer.empty() ? model : manufacturer + " " + model;
    if (modeCount > 1 || ! mode.empty()) n += " (" + (mode.empty() ? std::string ("Modus") : mode) + ")";
    return n;
}
} // namespace

std::string lightParamForGdtf (const std::string& attribute)
{
    static const std::map<std::string, std::string> map {
        { "dimmer", "intensity" }, { "pan", "pan" }, { "tilt", "tilt" },
        { "coloradd_r", "red" }, { "coloradd_g", "green" }, { "coloradd_b", "blue" }, { "coloradd_w", "white" },
        { "coloradd_a", "amber" }, { "coloradd_uv", "uv" }, { "coloradd_ww", "warm" }, { "coloradd_cw", "cold" },
        { "colorsub_c", "cyan" }, { "colorsub_m", "magenta" }, { "colorsub_y", "yellow" },
        { "cto", "cto" }, { "ctc", "cto" }, { "ctb", "ctb" },
        { "color1", "color" }, { "color2", "color" }, { "colormacro1", "macro" },
        { "gobo1", "gobo" }, { "gobo2", "gobo" }, { "gobo1pos", "gobo_rotation" }, { "gobo1posrotate", "gobo_rotation" },
        { "gobo2pos", "gobo_rotation" }, { "prism1", "prism" }, { "prism1pos", "prism_rotation" },
        { "zoom", "zoom" }, { "focus1", "focus" }, { "iris", "iris" }, { "frost1", "frost" },
        { "shutter1", "shutter" }, { "shutter1strobe", "strobe" }, { "strobefrequency", "strobe" }, { "strobeduration", "strobe" },
        { "pantiltspeed", "speed" }, { "pantilttime", "speed" }, { "control1", "control" }, { "fog", "output" }, { "fan", "fan" },
        { "effects1", "effect" }, { "effects1rate", "effect_speed" },
    };
    const auto key = lowerAscii (attribute);
    if (auto it = map.find (key); it != map.end()) return it->second;
    return key.empty() ? std::string ("kanal") : key;
}

std::string lightParamForOfl (const std::string& type, const std::string& color, const std::string& channelName)
{
    const auto t = lowerAscii (type), c = lowerAscii (color), n = lowerAscii (channelName);
    if (t == "intensity") return "intensity";
    if (t == "colorintensity")
    {
        static const std::map<std::string, std::string> colours {
            { "red", "red" }, { "green", "green" }, { "blue", "blue" }, { "white", "white" }, { "amber", "amber" },
            { "uv", "uv" }, { "cyan", "cyan" }, { "magenta", "magenta" }, { "yellow", "yellow" }, { "lime", "lime" },
            { "warm white", "warm" }, { "cold white", "cold" }, { "indigo", "indigo" } };
        if (auto it = colours.find (c); it != colours.end()) return it->second;
        return c.empty() ? n : c;
    }
    if (t == "pan" || t == "pancontinuous") return "pan";
    if (t == "tilt" || t == "tiltcontinuous") return "tilt";
    if (t == "pantiltspeed" || t == "pantiltduration") return "speed";
    if (t == "shutterstrobe") return n.find ("strobe") != std::string::npos ? "strobe" : "shutter";
    if (t == "strobespeed" || t == "strobeduration") return "strobe";
    if (t == "colorpreset" || t == "colortemperature") return t == "colortemperature" ? "cto" : "color";
    if (t == "wheelslot" || t == "wheelshake" || t == "wheelslotrotation" || t == "wheelrotation")
    {
        const bool gobo = n.find ("gobo") != std::string::npos;
        const bool rot = t != "wheelslot" && t != "wheelshake";
        if (gobo) return rot ? "gobo_rotation" : "gobo";
        if (n.find ("prism") != std::string::npos) return rot ? "prism_rotation" : "prism";
        return rot ? "color_rotation" : "color";
    }
    if (t == "prism" || t == "prismrotation") return t == "prism" ? "prism" : "prism_rotation";
    if (t == "zoom") return "zoom";
    if (t == "focus") return "focus";
    if (t == "iris" || t == "iriseffect") return "iris";
    if (t == "frost" || t == "frosteffect") return "frost";
    if (t == "fog" || t == "fogoutput") return "output";
    if (t == "fogtype") return "fog_type";
    if (t == "rotation") return "rotation";
    if (t == "speed" || t == "effectspeed") return "effect_speed";
    if (t == "effect" || t == "soundsensitivity") return "effect";
    if (t == "maintenance" || t == "generic" || t == "nofunction" || t.empty())
    {
        // ohne Fähigkeit: aus dem Kanalnamen ein Kürzel bilden
        std::string out;
        for (char ch : n) out += std::isalnum ((unsigned char) ch) ? ch : '_';
        return out.empty() ? std::string ("kanal") : out;
    }
    return t;
}

// ===================================================================== GDTF

std::vector<LightDefinition> importGdtfXml (const juce::String& xml, std::string& error)
{
    std::vector<LightDefinition> out;
    auto doc = juce::parseXML (xml);
    if (doc == nullptr || ! doc->hasTagName ("GDTF"))
    {
        error = "Keine GDTF-Beschreibung (description.xml)";
        return out;
    }
    auto* ft = doc->getChildByName ("FixtureType");
    if (ft == nullptr)
    {
        error = "GDTF ohne FixtureType";
        return out;
    }
    const auto manufacturer = ft->getStringAttribute ("Manufacturer").toStdString();
    auto model = ft->getStringAttribute ("LongName").toStdString();
    if (model.empty()) model = ft->getStringAttribute ("Name").toStdString();
    auto* modes = ft->getChildByName ("DMXModes");
    if (modes == nullptr || modes->getNumChildElements() == 0)
    {
        error = "GDTF ohne DMX-Modi";
        return out;
    }
    const auto modeCount = (size_t) modes->getNumChildElements();
    for (auto* mode : modes->getChildIterator())
    {
        // Kanäle nach DMX-Adresse (Offset „1“ oder „1,2“ für grob/fein; mehrere Geometrien möglich)
        std::map<int, std::string> byOffset;
        if (auto* chans = mode->getChildByName ("DMXChannels"))
            for (auto* ch : chans->getChildIterator())
            {
                const auto offsets = juce::StringArray::fromTokens (ch->getStringAttribute ("Offset"), ",", "");
                if (offsets.isEmpty() || offsets[0].trim().isEmpty() || offsets[0].trim() == "None") continue; // virtueller Kanal
                std::string attr;
                if (auto* lc = ch->getChildByName ("LogicalChannel")) attr = lc->getStringAttribute ("Attribute").toStdString();
                if (attr.empty()) attr = ch->getStringAttribute ("Name").upToFirstOccurrenceOf ("_", false, false).toStdString();
                const auto base = lightParamForGdtf (attr);
                for (int i = 0; i < offsets.size(); ++i)
                {
                    const int at = offsets[i].trim().getIntValue();
                    if (at <= 0) continue;
                    byOffset[at] = i == 0 ? base : base + (i == 1 ? "_fine" : "_fine" + std::to_string (i));
                }
            }
        if (byOffset.empty()) continue;
        LightDefinition d;
        d.name = definitionName (manufacturer, model, mode->getStringAttribute ("Name").toStdString(), modeCount);
        const int last = byOffset.rbegin()->first;
        for (int a = 1; a <= last; ++a)
        {
            auto it = byOffset.find (a);
            d.channels.push_back (it != byOffset.end() ? it->second : "frei");
        }
        makeUnique (d.channels);
        out.push_back (std::move (d));
    }
    if (out.empty()) error = "GDTF ohne verwendbare DMX-Kanäle";
    return out;
}

std::vector<LightDefinition> importGdtfFile (const juce::File& file, std::string& error)
{
    juce::ZipFile zip (file);
    const int idx = zip.getIndexOfFileName ("description.xml");
    if (idx < 0)
    {
        error = "Keine GDTF-Datei (description.xml fehlt)";
        return {};
    }
    std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (idx));
    if (in == nullptr)
    {
        error = "GDTF-Datei lässt sich nicht lesen";
        return {};
    }
    return importGdtfXml (in->readEntireStreamAsString(), error);
}

// ===================================================================== Open Fixture Library

std::vector<LightDefinition> importOflJson (const juce::String& text, const std::string& fallbackManufacturer, std::string& error)
{
    std::vector<LightDefinition> out;
    const auto j = juce::JSON::parse (text);
    if (! j.isObject() || ! j["modes"].isArray() || ! j["availableChannels"].isObject())
    {
        error = "Keine Gerätedatei der Open Fixture Library";
        return out;
    }
    std::string manufacturer = j["manufacturer"].toString().toStdString();
    if (manufacturer.empty()) manufacturer = j["manufacturerKey"].toString().toStdString();
    if (manufacturer.empty()) manufacturer = fallbackManufacturer;
    const auto model = j["name"].toString().toStdString();

    // Kanal (auch Fein-Aliasse) → Parametername
    std::map<juce::String, std::string> param;
    if (auto* obj = j["availableChannels"].getDynamicObject())
        for (auto& p : obj->getProperties())
        {
            const auto& ch = p.value;
            juce::var cap = ch["capability"];
            if (cap.isVoid() && ch["capabilities"].isArray() && ch["capabilities"].size() > 0) cap = ch["capabilities"][0];
            const auto base = lightParamForOfl (cap["type"].toString().toStdString(), cap["color"].toString().toStdString(),
                                                p.name.toString().toStdString());
            param[p.name.toString()] = base;
            if (auto* fine = ch["fineChannelAliases"].getArray())
                for (int i = 0; i < fine->size(); ++i)
                    param[(*fine)[i].toString()] = base + (i == 0 ? "_fine" : "_fine" + std::to_string (i + 1));
        }

    const auto* modes = j["modes"].getArray();
    for (auto& m : *modes)
    {
        LightDefinition d;
        d.name = definitionName (manufacturer, model, m["name"].toString().toStdString(), (size_t) modes->size());
        if (auto* chans = m["channels"].getArray())
            for (auto& c : *chans)
            {
                if (c.isVoid() || c.toString().isEmpty()) { d.channels.push_back ("frei"); continue; } // null = ungenutzt
                auto it = param.find (c.toString());
                d.channels.push_back (it != param.end() ? it->second : lowerAscii (c.toString().toStdString()));
            }
        if (d.channels.empty()) continue;
        makeUnique (d.channels);
        out.push_back (std::move (d));
    }
    if (out.empty()) error = "Gerätedatei ohne Modi";
    return out;
}

std::vector<LightDefinition> importFixtureFile (const juce::File& file, std::string& error)
{
    if (file.hasFileExtension ("gdtf") || file.hasFileExtension ("zip")) return importGdtfFile (file, error);
    if (file.hasFileExtension ("json"))
        return importOflJson (file.loadFileAsString(), file.getParentDirectory().getFileName().toStdString(), error);
    error = "Unbekanntes Format (GDTF oder Open-Fixture-Library-JSON)";
    return {};
}
} // namespace avc::media
