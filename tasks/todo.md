# AVC Studio – Plan Ausbaustufe 1 (Cue-Liste + Audio + Video)

Vorbild: QLab 5 (https://qlab.app/docs/v5/). Ziel: professioneller Live-Einsatz im Theater/Event.

## Rahmen (entschieden)

- Plattform: nur Windows 10/11 (x64), Installer (Inno Setup) per GitHub Actions
- Technik: C++20, JUCE 8 (Audio, ASIO/WASAPI, UI), CMake
- Video: FFmpeg-Decoding (H.264/H.265, ProRes, Hap, Photo-JPEG …) + OpenGL-Ausgabe
- Repository: neues privates Repo `aaronbichl-del/avc-studio`

## Architektur

```
avc-studio/
├─ core/      reines C++ ohne JUCE: Cue-Modell, Cue-Listen, Playhead/GO,
│             Timing-Engine, Gruppen-Modi, Fade-Kurven, Workspace-JSON
├─ audio/     Gerätewahl (ASIO/WASAPI), Output-Patches, Audio-Cue-Player,
│             Matrix-Mixer, Fades, Echtzeit-sicher (keine Allokation/Locks im Audio-Thread)
├─ video/     Decoder-Threads (FFmpeg), Stages = Ausgabefenster je Bildschirm,
│             Layer-Compositing, Geometrie, Deckkraft, Blend-Modes, Text-Cues
├─ ui/        Workspace-Fenster: Cue-Liste, Inspector, GO/Standby, aktive Cues,
│             Patch-/Stage-Editor, Wellenform, Statusfenster
├─ tests/     Unit-Tests für core (laufen lokal und in CI)
└─ installer/ Inno-Setup-Skript
```

Kern-Grundsatz: Der Audio-Takt ist die Master-Uhr. Cue-Starts werden sampelgenau geplant, die UI liest nur Zustände.

## Meilensteine

### M0 – Grundgerüst
- [ ] Repo, CMake-Projekt, JUCE per FetchContent, FFmpeg-Prebuilt in CI
- [ ] GitHub-Actions: Windows-Build + Installer-Artefakt + Tests

### M1 – Cue-Engine (core)
- [ ] Gemeinsame Cue-Eigenschaften: Nummer, Name, Pre-Wait, Dauer, Post-Wait, Continue-Modus (keiner / Auto-Continue / Auto-Follow), Armed, Flagged, Farbe, Notizen, Ziel
- [ ] Zustände: geladen, läuft, pausiert, kaputt (mit Begründung)
- [ ] GO, Playhead/Standby, Stop, Pause/Resume, Panic (alles ausblenden), Load-to-Time
- [ ] Cue-Listen und Cue-Carts
- [ ] Gruppen: Start First And Enter, Start First, Start Random (Round Robin), Playlist (Shuffle, Loop, Crossfade), Timeline
- [ ] Steuer-Cues: Start, Stop, Pause, Load, Reset, GoTo, Target, Arm/Disarm, Devamp, Wait, Memo
- [ ] Fade-Cue (Pegel, Deckkraft, Geometrie; Kurven linear/S-Kurve; „Stop target when done“)
- [ ] Workspace speichern/laden (JSON, relative Medienpfade), Autosave, Undo/Redo

### M2 – Audio
- [ ] Gerätewahl ASIO/WASAPI, bis 64 Ausgänge, Output-Patches mit Kanalnamen
- [ ] Audio-Cue: WAV/AIFF/FLAC/MP3/AAC, Start-/Endzeit, Play-Count, Endlosschleife, Slices, Devamp
- [ ] Matrix-Mixer (Dateikanäle × Cue-Ausgänge), Main-Level, Gangs, Trim
- [ ] Rate mit/ohne Tonhöhenerhalt, integrierte Fade-Hüllkurve
- [ ] Vorladen (Pre-Roll) für verzögerungsfreien Start, Vorhören (Audition) auf eigenem Patch

### M3 – Oberfläche
- [ ] Cue-Liste mit Spalten wie QLab, Drag-and-Drop von Dateien, Nummerierung
- [ ] Inspector-Tabs: Basics, Triggers, I/O, Time & Loops (Wellenform), Levels, Trim, Geometrie, Video FX
- [ ] GO-Bereich mit Standby-Anzeige, Notizen, Liste aktiver Cues mit Restzeiten
- [ ] Tastenkürzel wie QLab (Leertaste = GO, Esc = Panic, P = Pause …), Show-Modus (Bearbeiten gesperrt)

### M4 – Video
- [ ] Stages: Ausgabe auf beliebige Bildschirme, Vollbild, Monitorfenster
- [ ] Video-Cue: Datei, Fit/Fill/Stretch oder Custom (Position, Skalierung, 3D-Rotation, Anker, Crop), Deckkraft, 1001 Layer, Hold at end
- [ ] Bild-Cues (PNG/JPG), Text-Cues (Schrift, Farbe, Ausrichtung)
- [ ] Blend-Modes, Basis-Video-Effekte, Ton aus Videodateien über Audio-Patch
- [ ] Synchronisation Video ↔ Audio-Takt

### M5 – Profi-Härtung
- [ ] Workspace-Statusfenster (Warnungen: fehlende Dateien, kaputte Cues)
- [ ] Dateisuche für fehlende Medien, „Workspace sammeln“ (alle Medien in einen Ordner)
- [ ] Absturzsicherheit: Autosave, Wiederherstellung, Log-Datei
- [ ] Lasttest: 50 gleichzeitige Audio-Cues, 4 Videos parallel in 1080p

### M6 – Prüfung
- [ ] Alle Unit-Tests grün (lokal und CI)
- [ ] CI-Build erzeugt installierbares Setup
- [ ] Abnahme-Checkliste am Windows-Rechner (Starts, Fades, Panic, Video auf 2. Bildschirm)

## Spätere Stufen

- Stufe 2: Show Control – OSC (QLab-kompatibles Wörterbuch), MIDI/MSC, Timecode (LTC/MTC), Network-/MIDI-Cues, Fernsteuerung
- Stufe 3: Licht – Art-Net/sACN, Patch, Light-Cues, Dashboard
- Stufe 4: Mic-/Camera-Cues, NDI, Object Audio, Scripting

## Review

(wird nach Abschluss ergänzt)
