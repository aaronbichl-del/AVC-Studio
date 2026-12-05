// AVC Studio – Workspace: Cue-Listen, Einstellungen, Speichern/Laden
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Cue.h"

#include <functional>
#include <string>
#include <vector>

namespace avc
{
struct PatchRoute
{
    int cueOutput = 0;
    int deviceOutput = 0;
    double db = 0.0;
};

// Audio-Output-Patch: verteilt Cue-Ausgänge auf Kanäle des Audiogeräts
struct AudioPatch
{
    std::string id = makeId();
    std::string name = "Patch 1";
    int cueOutputs = 2;                   // Anzahl Cue-Ausgänge (Spalten der Cue-Matrix)
    std::vector<PatchRoute> routes;       // leer = Ausgang n → Gerätekanal n
    std::vector<std::string> outputNames; // Namen der Cue-Ausgänge
    double masterDb = 0.0;
};

struct StageOutput
{
    int displayIndex = 1;    // 0 = Hauptbildschirm, −1 = nur Vorschaufenster
    bool fullscreen = true;
    int x = 0, y = 0, width = 0, height = 0; // Ausschnitt der Stage (0 = ganze Stage)
};

// Video-Stage: virtuelle Bühne mit fester Pixelgröße, ausgegeben auf Bildschirme
struct VideoStage
{
    std::string id = makeId();
    std::string name = "Stage 1";
    int width = 1920, height = 1080;
    std::vector<StageOutput> outputs { StageOutput {} };
};

struct WorkspaceSettings
{
    std::vector<AudioPatch> patches;
    std::vector<VideoStage> stages;
    std::string auditionPatch;      // leer = kein Vorhören
    double panicDuration = 1.0;     // Sekunden
    double defaultFadeDuration = 5.0;
    double minimumGoInterval = 0.0; // Schutz gegen Doppel-GO (Sekunden)
    std::string audioDeviceType;    // z. B. "ASIO", "Windows Audio"
    std::string audioDeviceName;
    double sampleRate = 48000.0;
    int bufferSize = 256;
    int deviceOutputs = 2;          // Anzahl genutzter Gerätekanäle (Anzeige, Patch-Editor)
};

class Workspace
{
public:
    Workspace ();
    explicit Workspace (bool withDefaults);

    std::vector<std::unique_ptr<Cue>> lists; // CueList- und CueCart-Cues
    WorkspaceSettings settings;
    std::string filePath;                    // leer = noch nicht gespeichert

    Cue* find (const CueId& id) const;
    Cue* findByNumber (const std::string& number) const;
    Cue* listOf (const Cue* c) const;        // oberste Liste, in der c liegt
    void forEach (const std::function<void (Cue&)>& fn) const;

    bool isNumberUsed (const std::string& number, const Cue* except = nullptr) const;
    std::string nextNumber (const Cue* after) const;

    const AudioPatch* findPatch (const std::string& id) const;
    const VideoStage* findStage (const std::string& id) const;

    Cue* addList (CueType type = CueType::CueList);

    // JSON (UTF-8). Medienpfade werden relativ zum Workspace-Ordner gespeichert, wenn möglich.
    std::string toJson (bool pretty = true) const;
    bool fromJson (const std::string& json, std::string& error);

    // Nur die Cue-Daten (für Rückgängig, Zwischenablage)
    std::string cuesToJson (const std::vector<const Cue*>& cues) const;
    std::vector<std::unique_ptr<Cue>> cuesFromJson (const std::string& json, bool newIds) const;

    bool save (const std::string& path, std::string& error);
    bool load (const std::string& path, std::string& error);

    std::string resolvePath (const std::string& stored) const;  // relativ → absolut
    std::string storePath (const std::string& absolute) const;  // absolut → relativ, wenn im Workspace-Ordner

    static std::string formatNumber (double v);
};
} // namespace avc
