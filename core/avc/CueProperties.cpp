// AVC Studio – Zahlen-Eigenschaften eines Cues nach QLab-Namen
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CueProperties.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace avc
{
namespace
{
struct Levels
{
    double* main = nullptr;
    std::vector<double>* outputs = nullptr;
};

Levels levelsOf (Cue& c)
{
    switch (c.type)
    {
        case CueType::Audio: return { &c.audio.mainDb, &c.audio.outputDb };
        case CueType::Video: return { &c.video.mainDb, &c.video.outputDb };
        case CueType::Mic: return { &c.mic.mainDb, &c.mic.outputDb };
        default: return {};
    }
}

struct Visual
{
    Geometry* geometry = nullptr;
    double* opacity = nullptr;
};

Visual visualOf (Cue& c)
{
    switch (c.type)
    {
        case CueType::Video: case CueType::Camera: return { &c.video.geometry, &c.video.opacity };
        case CueType::Text: return { &c.text.geometry, &c.text.opacity };
        default: return {};
    }
}

// Ausgang aus „sliderLevel/<n>“ bzw. „level/<ein>/<n>“; −1 = keine gültige Angabe
int outputIndex (const std::vector<std::string>& p)
{
    std::string s;
    if (p[0] == "sliderLevel" && p.size() >= 2) s = p[1];
    else if (p[0] == "level" && p.size() >= 3 && p[1] == "0") s = p[2];
    else if ((p[0] == "sliderLevel" || p[0] == "level") && p.size() == 1) return 0; // Hauptpegel
    else return -1;
    char* end = nullptr;
    const long n = std::strtol (s.c_str(), &end, 10);
    return end != s.c_str() && *end == 0 && n >= 0 && n <= 64 ? (int) n : -1;
}

double* slot (Cue& c, const std::vector<std::string>& p, bool forWrite)
{
    if (p.empty()) return nullptr;
    const auto& name = p[0];
    if (name == "sliderLevel" || name == "level")
    {
        auto lv = levelsOf (c);
        const int out = outputIndex (p);
        if (lv.main == nullptr || out < 0) return nullptr;
        if (out == 0) return lv.main;
        if ((int) lv.outputs->size() < out)
        {
            if (! forWrite) return nullptr; // fehlender Ausgang = 0 dB (siehe getCueProperty)
            lv.outputs->resize ((size_t) out, 0.0);
        }
        return &(*lv.outputs)[(size_t) out - 1];
    }
    auto v = visualOf (c);
    if (v.geometry == nullptr) return nullptr;
    if (name == "opacity") return v.opacity;
    if (name == "translationX") return &v.geometry->translateX;
    if (name == "translationY") return &v.geometry->translateY;
    if (name == "scaleX") return &v.geometry->scaleX;
    if (name == "scaleY") return &v.geometry->scaleY;
    if (name == "rotation" || name == "rotationZ") return &v.geometry->rotateZ;
    if (name == "rotationX") return &v.geometry->rotateX;
    if (name == "rotationY") return &v.geometry->rotateY;
    return nullptr;
}
} // namespace

std::optional<double> getCueProperty (const Cue& c, const std::vector<std::string>& path)
{
    auto& m = const_cast<Cue&> (c); // nur lesen: slot schreibt ohne forWrite nichts
    if (double* p = slot (m, path, false)) return *p;
    if (! path.empty() && (path[0] == "sliderLevel" || path[0] == "level") && levelsOf (m).main != nullptr && outputIndex (path) > 0)
        return 0.0; // nicht gesetzter Ausgangspegel
    return std::nullopt;
}

bool setCueProperty (Cue& c, const std::vector<std::string>& path, double value)
{
    double* p = slot (c, path, true);
    if (p == nullptr || std::isnan (value)) return false;
    const auto& name = path[0];
    if (name == "sliderLevel" || name == "level") value = value <= -60.0 ? kSilentDb : std::min (value, 12.0);
    else if (name == "opacity") value = std::clamp (value, 0.0, 1.0);
    else if (name == "scaleX" || name == "scaleY") value = std::max (value, 0.01);
    else if (name.rfind ("rotation", 0) == 0) value = std::fmod (value, 360.0);
    *p = value;
    // Seitenverhältnis halten: Skalierung auf beide Achsen
    if ((name == "scaleX" || name == "scaleY"))
        if (auto v = visualOf (c); v.geometry != nullptr && v.geometry->lockAspect)
            v.geometry->scaleX = v.geometry->scaleY = value;
    return true;
}
} // namespace avc
