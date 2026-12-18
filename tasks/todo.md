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
- [x] Repo, CMake-Projekt, JUCE per FetchContent, FFmpeg-Prebuilt in CI
- [x] GitHub-Actions: Windows-Build + Installer-Artefakt + Tests

### M1 – Cue-Engine (core)
- [x] Gemeinsame Cue-Eigenschaften: Nummer, Name, Pre-Wait, Dauer, Post-Wait, Continue-Modus (keiner / Auto-Continue / Auto-Follow), Armed, Flagged, Farbe, Notizen, Ziel
- [x] Zustände: geladen, läuft, pausiert, kaputt (mit Begründung)
- [x] GO, Playhead/Standby, Stop, Pause/Resume, Panic (alles ausblenden), Load-to-Time
- [x] Cue-Listen und Cue-Carts
- [x] Gruppen: Start First And Enter, Start First, Start Random (Round Robin), Playlist (Shuffle, Loop, Crossfade), Timeline
- [x] Steuer-Cues: Start, Stop, Pause, Load, Reset, GoTo, Target, Arm/Disarm, Devamp, Wait, Memo
- [x] Fade-Cue (Pegel, Deckkraft, Geometrie; Kurven linear/S-Kurve; „Stop target when done“)
- [x] Workspace speichern/laden (JSON, relative Medienpfade), Autosave, Undo/Redo

### M2 – Audio
- [x] Gerätewahl ASIO/WASAPI, bis 64 Ausgänge, Output-Patches mit Kanalnamen
- [x] Audio-Cue: WAV/AIFF/FLAC/MP3/AAC, Start-/Endzeit, Play-Count, Endlosschleife, Slices, Devamp
- [x] Matrix-Mixer (Dateikanäle × Cue-Ausgänge), Main-Level, Gangs, Trim
- [x] Rate mit/ohne Tonhöhenerhalt, integrierte Fade-Hüllkurve
- [x] Vorladen (Pre-Roll) für verzögerungsfreien Start, Vorhören (Audition) auf eigenem Patch

### M3 – Oberfläche
- [x] Cue-Liste mit Spalten wie QLab, Drag-and-Drop von Dateien, Nummerierung
- [x] Inspector-Tabs: Basics, Triggers, I/O, Time & Loops (Wellenform), Levels, Trim, Geometrie, Video FX
- [x] GO-Bereich mit Standby-Anzeige, Notizen, Liste aktiver Cues mit Restzeiten
- [x] Tastenkürzel wie QLab (Leertaste = GO, Esc = Panic, P = Pause …), Show-Modus (Bearbeiten gesperrt)

### M4 – Video
- [x] Stages: Ausgabe auf beliebige Bildschirme, Vollbild, Monitorfenster
- [x] Video-Cue: Datei, Fit/Fill/Stretch oder Custom (Position, Skalierung, 3D-Rotation, Anker, Crop), Deckkraft, 1001 Layer, Hold at end
- [x] Bild-Cues (PNG/JPG), Text-Cues (Schrift, Farbe, Ausrichtung)
- [x] Blend-Modes, Basis-Video-Effekte, Ton aus Videodateien über Audio-Patch
- [x] Synchronisation Video ↔ Audio-Takt

### M5 – Profi-Härtung
- [x] Workspace-Statusfenster (Warnungen: fehlende Dateien, kaputte Cues)
- [x] Dateisuche für fehlende Medien, „Workspace sammeln“ (alle Medien in einen Ordner)
- [x] Absturzsicherheit: Autosave, Wiederherstellung, Log-Datei
- [x] Lasttest: 50 gleichzeitige Audio-Cues, 4 Videos parallel in 1080p (siehe J)

### M6 – Prüfung
- [x] Alle Unit-Tests grün (lokal und CI)
- [x] CI-Build erzeugt installierbares Setup
- [ ] Abnahme-Checkliste am Windows-Rechner (Starts, Fades, Panic, Video auf 2. Bildschirm)

## Stufen 2–4 („alles, was noch fehlt“)

- [x] Show Control: OSC (QLab-Befehle, Port 53000), MIDI/MSC, MTC senden/empfangen, Network-/MIDI-/Script-Cues
- [x] Licht: Art-Net/sACN, Patch, Licht-Cues mit Befehlszeilen, Dashboard
- [x] Mic-Cues (Live-Eingänge über Matrix)
- [x] Time-Stretch (Rate mit Tonhöhenerhalt), integrierte Ein-/Ausblendungen, Video-Effekte
- [x] Streaming langer WAV/AIFF-Dateien (Speicherabbild, Vorauslesen, kein RAM-Verbrauch)
- [x] LTC: Timecode-Cues senden LTC über einen Audio-Ausgang; LTC-Empfang an einem Geräteeingang; echtes Drop-Frame
- [x] Kamera-Cues: Live-Bild (DirectShow), geteilte Geräte, Geometrie/Effekte/Fades wie Video, Testbild
- [x] Objekt-Audio: Klangobjekte im Raum, Lautsprecherpositionen je Patch, Positions-Fades, Raumansicht zum Ziehen
- [x] NDI (Laufzeit wird dynamisch geladen, siehe H)
- [x] Mehrere Audiogeräte gleichzeitig (siehe G)

## Abgleich mit dem QLab-5-Handbuch (05.12.2026) – fehlt noch

Cue-Typen und Wiedergabe
- [x] MIDI-File-Cue (Standard-MIDI-Datei abspielen)
- [x] Audio-Effekte (VST3) je Audio-Cue und auf allen Geräteausgängen; offen: Effekte je Patch-Ausgang, Fades über Effektzustände
- [x] Fade-Kurven: parametrische Kurve; 2D-Pfad-Fades (Video-Position, Objekt-Audio), Rate-Fades für Audio; offen: frei gezeichnete Kurve, Rate-Fades für Video
- [x] „Fade-Aktion zurücknehmen“, „Parameter vom Ziel übernehmen“
- [x] Uhrzeit-Auslöser (Wall Clock) je Cue

Show Control
- [x] OSC-Antworten und Abfragen (/reply, /listen, /ignore), Show-Control-Broadcast (OSC und MSC)
- [x] Übersteuerungen (Override): MIDI, MSC, SysEx, Netzwerk, Timecode, Art-Net global stummschalten
- [x] Timecode-Statusfenster
- [x] Fernbedienung (QLab Remote): als Weboberfläche im lokalen Netz (mit Kennwort)
- [x] Elgato Stream Deck: eigenes Plugin über OSC (Tasten mit Standby/Cue-Zustand, Drehregler), im Installer; mit Fake-Stream-Deck gegen die App getestet; offen: Test an echter Hardware, Pegel/Geometrie-Drehregler
- [ ] Zusammenarbeit mehrerer Rechner an einem Workspace

Werkzeuge
- [x] Suchen (und Ersetzen) in der Cue-Liste, Launcher (Cue per Nummer anspringen)
- [x] Cue-Eigenschaften einfügen (Auswahl, welche Eigenschaften)
- [x] Cue-Folge aufnehmen (Record Cue Sequence), verwandte Cues hervorheben, Ziel-Cues anspringen
- [x] Workspace-Vorlagen
- [x] Licht-Bibliothek (Gerätedefinitionen mit Parametern), Auto-Patch (siehe F)

## Vollausbau „alles, was QLab hat“ (05.12.2026, Auftrag: „es muss perfekt werden“)

Reihenfolge: kleine Lücken zuerst, je Punkt Test + CI-Prüfung, dann Download-Ordner aktualisieren.
- [x] A Cue-Vorlagen (Standardwerte je Cue-Typ), Kennwortschutz (Passcodes für Bearbeiten/Show-Modus/Einstellungen), Playhead folgt Auswahl, Auto-Load (Playhead-Kopplung und Vorladen gab es schon)
- [x] B Netzwerk-Cues: OSC-Fades (Zahlwert über Zeit mit Kurve), TCP (SLIP), Befehlsauswahl für AVC/QLab; MIDI-Cues: Fades für Controller/Pitch-Bend (OSC über UDP/TCP live geprüft)
- [x] C Fade-Kurven frei zeichnen, Rate-Fades für Video (Bild und Ton), Fades von Effektparametern (VST3; Zustand wird beim nächsten Start wiederhergestellt)
- [x] D Effekte je Patch-Ausgang (Summenbus je Patch, Einstellungen → Audio-Patches)
- [x] E Video-Ausgänge: mehrere Ausgänge je Stage, Eckpunkt-Entzerrung (projektiv), weiche Kanten, Masken, Testbild (live unter Xvfb geprüft)
- [x] F Licht-Bibliothek (22 eingebaute + eigene Gerätetypen), Licht-Gruppen in der Befehlszeile, Auto-Patch mit Anzahl (Universumswechsel)
- [x] G Mehrere Audiogeräte gleichzeitig: Audiogerät je Patch, Drift-Ausgleich (PI-Regler, Resampling), getestet mit simuliertem Takt; offen: Test mit echten Geräten unter Windows
- [x] H NDI senden (je Stage, Video-Stages → NDI-Ausgang) und empfangen (Kamera-Cue, Gerät „ndi:Name“); Laufzeit wird dynamisch geladen; mit NDI-Attrappe geprüft, offen: Test mit echter NDI-Laufzeit unter Windows, NDI-Ton
- [x] I Workspace-Abgleich mit dem Backup-Rechner: jede Änderung geht per TCP (OSC-Port + 1) an den Backup, der sie ohne Anhalten laufender Cues übernimmt, in seine Datei sichert und seine Backup-Rolle behält; nach Verbindungsabbruch wird der Stand erneut geschickt – Tests (Rahmen, TCP, Neustart) und Live-Probe geprüft. Gemeinsames Bearbeiten an mehreren Rechnern gleichzeitig bleibt offen.
- [x] J Lasttest (tests/LoadTests.h): 50 Stereo-Audio-Cues mit Rate/SRC auf 16 Ausgängen = 15 % Echtzeit auf 2 Kernen; 4 × 1080p30 gleichzeitig: 0 von 916 Abfragen zu spät. Messung auf dem Show-Rechner unter Windows steht noch aus.
- [x] K Stream Deck: Drehregler „Pegel / Geometrie“ (Pegel je Ausgang, Position, Größe, Drehung, Deckkraft; drücken = Grundwert) über neue QLab-kompatible OSC-Eigenschaften inkl. relativ /+ /- – Kerntest, OSC-Live-Probe und Plugin gegen laufende App geprüft
- [ ] L Bedienung und Aufbau so nah an QLab 5 wie rechtlich möglich (Fensteraufbau, Tastenkürzel, Spalten, Inspector-Reiter, Abläufe; keine Namen, Logos, Symbole oder Grafiken von Figure 53)
  - [x] Tastenkürzel und Inline-Bearbeitung wie QLab, eigener Trigger-Reiter, Tastenbelegung, Statuszeile
  - [x] Spalten ein-/ausblenden (Rechtsklick auf die Kopfzeile, Fenster → Spalten…), eigene Notizen-Spalte; je Workspace gespeichert
- [x] M Wünsche aus der QLab-Gemeinde (Auftrag 05.12., 22:11):
  - [x] Browser als Video-Eingang: Kamera-Cue → Webseite (web:URL), kopfloses Edge/Chrome über DevTools, Alpha erhalten, Ton über das Standard-Audiogerät von Windows – Test und Live-Bild geprüft
  - [x] NDI als Eingang (siehe H)
  - [x] Loop-Crossfade für Audio (Überblendzeit am Loop-Punkt; Zeit & Loops → Loop-Überblendung)
  - [x] Netzwerk-Patches einzeln ein-/ausschalten (Häkchen; OSC /networkPatch/<Name>/enabled; Script avc.setNetworkPatch; MIDI über Script-Cue) – live geprüft
  - [x] Playhead in Playlist-Gruppen halten (Gruppe → „Playhead halten“)
  - [x] Während der Wiedergabe zu Slice-Markern springen (Alt+→/←, OSC /cue/<n>/nextSlice, previousSlice, sliceJump; Audio und Video)
  - [x] Einfache Bedienoberfläche (Fenster → Einfache Bedienung, Strg+Umschalt+E; Workspace kann so starten; Vollansicht mit Kennwort) und Backup-Spiegelung aller Bedienbefehle per OSC (Show Control → Backup-Rechner) – live geprüft; Workspace-Abgleich siehe Block I

- [ ] N Restlücken zu QLab (Auftrag 06.12., 05:54):
  - [x] Spout senden (je Stage, Einstellungen → Video-Stages → Spout-Ausgang) und empfangen (Kamera-Cue „spout:Name“, Spout-Sender in der Geräteliste); SpoutDX (BSD-2) fest eingebunden. Unter Linux nicht prüfbar: Windows-Build muss grün sein, Test mit echtem Spout-Programm (z. B. Spout-Demo, OBS-Spout-Plugin) steht aus
  - [x] Lichtgeräte-Dateien importieren: GDTF (.gdtf) und Open Fixture Library (.json), jeder DMX-Modus ein Gerätetyp, Fein-Kanäle und ungenutzte Kanäle; importierte Typen in der Auswahlliste – Tests und Ablauf in der Oberfläche (Klicks über XTest) geprüft
  - [x] Bearbeiten über die Browser-Fernbedienung: Stift je Cue öffnet ein Blatt (Nummer, Name, Notizen, Pre-/Post-Wait, Dauer, Fortsetzen, Pegel, Bildgeometrie, Farbe, Aktiviert, Markiert); im Show-Modus gesperrt; Rückgängig wie jede Bearbeitung – Kerntest, API mit curl und Seite im Handy-Format (Chrome) geprüft

- [x] O Nützliches über QLab hinaus (Auftrag 06.12., 06:27 – „alles“):
  - [x] O1 Vorab-Prüfung (Werkzeuge → Vorab-Prüfung, Strg+Umschalt+P): Ampel mit Audiogerät(en), Dateien, Zielen, Bildschirmen, NDI/Spout, Licht, MIDI-Eingang, Backup (TCP), Speicherstand, Plattenplatz, Show-Modus – per Bildschirmfoto geprüft
  - [x] O2 Show-Protokoll: GO, Stopp, Pause, Cue-Befehle mit Uhrzeit (ms), Quelle (Bedienung, OSC, MIDI, Timecode, Uhrzeit, Script, Fernbedienung) und Fehler; laufend als CSV (Excel-tauglich) in „Show-Protokolle“ neben dem Workspace, eine Datei je Tag; Datei → Show-Protokolle öffnen – live per OSC geprüft
  - [x] O3 Medien einsammeln: gab es schon (Status → „Workspace mit Medien sammeln …“), jetzt auch mit Masken der Video-Ausgänge
  - [x] O4 Cue-Liste exportieren (Datei → Strg+P): PDF (A4 quer, Seitenzahlen, Umbruch langer Notizen, Umlaute) und CSV für Excel; eigener kleiner PDF-Erzeuger im Kern – Kerntest, qpdf/pdftotext und Export aus der App geprüft
  - [x] O5 Probennotizen: Strg+Umschalt+N am zuletzt gestarteten laufenden Cue (sonst Standby), Cue wird markiert; Fenster (Strg+Umschalt+M) zum Abhaken, Löschen, Springen, als PDF; im Workspace gespeichert – Ablauf per XTest-Klicks geprüft
  - [x] O6 Countdown-Anzeige: Browserseite <Fernbedienung>/countdown (ohne Kennwort, nur lesen), große Restzeit des wichtigsten laufenden Cues, Farbe gelb ab 15 s, rot ab 5 s, Pre-Wait blau, Fortschrittsbalken; ?cue=5 und ?uhr=1 – per Chrome-Bildschirmfoto geprüft
  - [x] O7 Lautheit angleichen (Werkzeuge): Messung nach ITU-R BS.1770-4 / EBU R 128 (K-Filter, Gates), fortlaufend auch für gestreamte Dateien; Trim auf Ziel-LUFS, Spitze bleibt unter −1 dBFS; Auswahl oder alle Audio-Cues – EBU-Referenz (±0,1 LU bei 44,1/48/96 kHz) und Ablauf in der App geprüft
  - [x] O8 Ab hier proben (Wiedergabe, Strg+Umschalt+G): alles stoppen, Licht von null, alle Licht-Cues davor sofort (Tracking), nicht gestoppte Endlos-Cues starten, Fades darauf sofort am Ziel, ohne Folge-Cues; Playhead auf den Cue. Nebenbei: „Laden auf Zeit“ setzt Fades und Licht jetzt an der richtigen Stelle fort – Kern-, Licht- und Live-Test
  - [x] O9 Automatische Übernahme: Hauptrechner sendet alle 250 ms /avc/heartbeat; Backup ist stumm (Ton weich, Art-Net/sACN aus), solange Lebenszeichen kommen; bleiben sie länger als die eingestellte Zeit aus, übernimmt er (Meldung, Statuszeile rot, Protokoll); zurück nur per Knopf; ohne Lebenszeichen bleibt er hörbar – Audio-Test und Live-Ablauf geprüft
  - [x] O10 Talkback-Ansagen: Cue-Feld „Ansage“ wird gesprochen, sobald der Cue Standby wird, über den Patch unter Einstellungen → Workspace → „Ansagen über“; Windows-Sprachausgabe (SAPI), sonst Hinweiston; Synthese im Hintergrund mit Zwischenspeicher – Ablauf mit Hinweiston unter Linux geprüft, Sprache nur unter Windows prüfbar
  - [x] O11 HAP über die Grafikkarte: eigener Rahmenleser (Snappy, Stücke, unkomprimiert), DXT-Blöcke gehen unverändert als S3TC-Textur auf die Grafikkarte, HAP Q per YCoCg-Shader; HAP Q Alpha/HAP R über FFmpeg; ohne S3TC entpackt der Prozessor – Vergleich mit FFmpeg (5 Testdateien), Decoder-Test und Bühnenbild (GPU- und Prozessor-Weg) geprüft

## Spätere Stufen

- Stufe 2: Show Control – OSC (QLab-kompatibles Wörterbuch), MIDI/MSC, Timecode (LTC/MTC), Network-/MIDI-Cues, Fernsteuerung
- Stufe 3: Licht – Art-Net/sACN, Patch, Light-Cues, Dashboard
- Stufe 4: Mic-/Camera-Cues, NDI, Object Audio, Scripting

## Review (Stand 0.1.0, 05.12.2026)

- Windows-Build in GitHub Actions grün: Kern-Tests (25 Fälle) und Medien-Tests (Audio 9, Video 8) laufen dort und unter Linux mit ASan.
- Oberfläche unter Linux/Xvfb gestartet: Cue-Liste, Inspector, laufende Cues, GO und die OpenGL-Stage-Ausgabe
  (Software-GL) per Bildschirmfoto geprüft.
- Offen:
  - Rate mit Tonhöhenerhalt (Time-Stretch) fehlt; Rate ändert die Tonhöhe wie ein Bandgerät.
  - Integrierte Fade-Hüllkurve im Audio-Cue fehlt (Fades über Fade-Cues gehen).
  - Video-Effekte (außer Blend-Modi) fehlen; Ton aus Videodateien ist eingebaut, aber nur offline getestet.
  - Audiodateien liegen vollständig im Arbeitsspeicher (sehr lange Dateien brauchen viel RAM, Streaming fehlt).
  - Nur ein Audiogerät gleichzeitig.
  - Lasttest und Abnahme am echten Windows-Rechner (ASIO-Gerät, zweiter Bildschirm, GPU) stehen aus.


## Review (Stand 05.12.2026, Stufen 2–4)

- Lokal (Linux, ASan): Kern 29 Testfälle / 1485 Prüfungen, Medien 26 Testfälle / 403 Prüfungen grün.
  Neu geprüft: LTC-Rundlauf bei 24/25/29,97df/30 fps und 44,1/48/96 kHz, LTC aus der AudioEngine,
  Streaming mit Sprung zurück (Slices), Kamera über lavfi-Testbild, Objekt-Audio mit Positions-Fade.
- Oberfläche per Bildschirmfoto: LTC-Cue (Pegel am gewählten Ausgang), Kamera-Cue auf der Stage-Ausgabe, Raumansicht.
- Windows-CI grün bis „Kamera-Cues“; Objekt-Audio lief zuletzt.
- Offen: NDI, mehrere Audiogeräte, Lasttest und Abnahme am echten Windows-Rechner (ASIO, Kamera, zweiter Bildschirm).

## Review (05.12.2026, Werkzeuge, Show Control, Audio/Video-Ausbau)

- Kern 37 Testfälle / 1569 Prüfungen, Medien 28 Testfälle / 417 Prüfungen grün (Linux, ASan).
- Live geprüft: OSC-Abfragen mit /reply, /listen-Updates, Browser-Fernbedienung (Kennwort, GO), VST3-Hosting mit
  selbst gebautem Test-Plugin (Zustand, Umgehen, 4 Kanäle), MIDI-Datei-Länge, Oberflächen per Bildschirmfoto.
- Startbildschirm 5 s mit animiertem Logo; neues Programmsymbol.
- Offen: Zusammenarbeit mehrerer Rechner, Licht-Bibliothek, NDI, mehrere Audiogeräte, Abnahme am Windows-Rechner.

## Erklärungen beim Verweilen mit der Maus (06.12.2026)

- [x] Ursache: es gab kein `juce::TooltipWindow` – gesetzte Tooltips erschienen nie. Jetzt ein Fenster für die ganze App (700 ms).
- [x] Werkzeugleiste, GO/STOP/Pause/Weiter, Video-Ausgabe, Show-Modus, Einstellungen: Erklärung plus aktuelles Tastenkürzel
      (live aus der Tastenbelegung, deutsch beschriftet: „Strg+Umschalt+P“).
- [x] Cue-Liste: Spaltenköpfe (mit Bearbeitungstaste), Zustandssymbol (Standby, läuft, pausiert, geladen, defekt mit Grund),
      Typ-Abzeichen, Gruppen-Dreieck, Markierung, Fortsetzungspfeil.
- [x] Statuszeile (Audiogerät, Probleme, Backup, Übersteuerungen), laufende Cues (Pause/Stopp), einfache Bedienung.
- [x] Mehrzeilige Tooltips: Größe aus demselben umgebrochenen Layout wie das Zeichnen (vorher abgeschnitten).
- [x] Geprüft unter Xvfb mit XTest-Mausbewegung und Bildschirmfotos.

## Auslöser per Maus wählen (06.12.2026)

- [x] Reiter „Trigger“: Textfelder durch Auswahlknöpfe ersetzt (Wert anzeigen, Klick öffnet Auswahl, „×“ entfernt).
- [x] Taste: Tastatur-Raster zum Anklicken (F1–F12, Ziffern, Buchstaben QWERTZ, Num 0–9, Sondertasten) mit Strg/Alt/Umschalt,
      oder einfach drücken; mit Befehlen belegte Tasten sind abgeblendet und gesperrt, die Leertaste bleibt GO.
- [x] Uhrzeit: Raster für Stunde und Minute, Sekunde, „Jetzt“; Wochentage als Schalter plus Täglich, Mo–Fr, Sa + So.
- [x] Timecode: Stunde/Minute/Sekunde/Bild und „Empfangenen Timecode übernehmen“.
- [x] MIDI: Art, Kanal, Nummer (mit Notennamen), Wert; „Lernen“ übernimmt die nächste eingehende Nachricht
      (`ShowControl::midiLearn`, löst währenddessen keine Cues aus).
- [x] Geprüft unter Xvfb: F5 per Klick, Strg+F8 per Tastendruck, 19:30, Sa + So, MIDI Note C3 übernommen und angezeigt.

## Video-Vorschau (06.12.2026)

- [x] Karte „Video-Vorschau“ oben in der Seitenleiste: zeigt live das Bild einer Video-Stage (Monitor-Renderer der Stage),
      im Seitenverhältnis der Stage; bei mehreren Stages Auswahl per Liste.
- [x] Fenster → Video-Vorschau (Strg+Alt+P) blendet sie aus; ausgeblendet wird nicht gerendert.
- [x] Passt sich an, wenn Stages angelegt, umbenannt oder in der Größe geändert werden.
- [x] Geprüft unter Xvfb: Video-Cue mit GO gestartet, Bild erscheint in der Vorschau; Aus- und Einblenden.

## Stream-Deck-Plugin direkt im Setup (06.12.2026)

- [x] Problem: Das Setup öffnete `AVC-Studio.streamDeckPlugin` per Doppelklick-Verknüpfung – Windows fragte nach einem Programm, die Installation klappte nicht.
- [x] Setup kopiert den Plugin-Ordner direkt nach `%APPDATA%\Elgato\StreamDeck\Plugins\de.avcstudio.streamdeck.sdPlugin` (immer, keine Option mehr);
      laufende Stream-Deck-Software wird vorher beendet und danach neu gestartet; Deinstallation entfernt das Plugin.
- [x] Start-Menü-Eintrag „Stream-Deck-Plugin installieren“ und das Öffnen nach dem Setup entfernt.
- [x] Werkzeuge → „Stream-Deck-Plugin installieren …“ (portable Version, Stream Deck später installiert) entpackt ebenfalls direkt (`app/StreamDeckInstall.h`).

### Überprüfung
- Entpack-Test gegen ein wie in der CI gepacktes Plugin: Manifest, Code, Bilder vorhanden; Update ersetzt alten Ordner; fremde ZIP und fehlende Datei werden gemeldet.
- `MainComponent.cpp` Syntaxprüfung in Ordnung. Inno-Skript und Windows-Teil (taskkill, Neustart) prüft der CI-Lauf; an echter Stream-Deck-Software noch zu testen.
## Sieben Punkte vom 12.12.2026

- [x] 1. Loop: Knopf „Loop“ in der Werkzeugleiste (leuchtet orange, Strg+Umschalt+L, Menü Cue); Audio, Video, MIDI-Datei,
      Playlist-Gruppen; erkennt auch endlose Slices und beendet sie beim Ausschalten.
- [x] 2. JPEG im Video-Cue: Ursache Seek vor dem ersten Lesen (Bild-Demuxer) → nie ein Bild; behoben für alle Standbilder.
      EXIF-Drehung, Fotos > 8192 px werden verkleinert. Test mit progressiv, CMYK, Graustufen, 4:4:4, 4032×3024, 9000×6000, .JPG.
- [x] 3. Pfeiltasten: Fokus sprang in den Viewport des Inspectors. Bedienelemente nehmen keinen Fokus mehr, Klick außerhalb von
      Textfeldern und Return/Esc geben ihn an die Liste zurück; Eingaben gehen beim Cue-Wechsel nicht verloren.
- [x] 4. Abstürze: Zellbearbeitung löschte ihr Eingabefeld im eigenen Rückruf (nachgewiesen mit gdb); Inspector-Neuaufbau asynchron;
      Ordner lassen sich hineinziehen; Prüfhilfe AVC_TEST_DROP für Stresstest unter ASan.
- [x] 5. Spielplan (Werkzeuge → Spielplan, Strg+Umschalt+K): Tage/Wochen anklicken oder regelmäßig an Wochentagen (ganzjährig,
      Zeitraum, Ausnahmen); Aktion GO oder bestimmter Cue; nächster Start in der Statuszeile; Backup in Bereitschaft startet nicht.
- [x] 6. Memo-Spalten vor der Nummer: 0–6 (Rechtsklick auf die Kopfzeile), benennbar, Doppelklick bearbeitet, auch im Inspector.
- [x] 7. Zuverlässigkeit: Ausnahmen (Speichermangel, FFmpeg) in Audio-Lade- und Video-Dekoder-Threads abgefangen → Cue defekt statt
      Absturz; riesige Fotos verkleinert; Shader-Quelltext ASCII.

### Überprüfung (12.12.2026)
- Kern 58 Testfälle / 1885 Prüfungen (ASan/UBSan), Medien 45 Testfälle grün (Browser-Test ausgelassen), Standbilder mit 8 Fotovarianten.
- Ganze App mit AddressSanitizer: 30 Runden Hineinziehen (Ordner, Umlaute, kaputte/leere Dateien, HAP, 9000-px-Foto) mit GO,
  Rückgängig und Löschen dazwischen – keine Speicherfehler; Bedienabläufe (Memo-Zellen, Spielplan, Schleife) ebenso.
- Unter Xvfb per XTest: ↓ nach Klick in Inspector-Fläche, Reiter und Felder; Return/Esc; Spielplan-Kalender (KW, Wochentag,
  Ausnahme); Memo-Spalten; JPEG-Cue mit EXIF-Drehung per GO in der Video-Vorschau.
- Windows-CI für den ersten Teil grün (48927172072).

## Macros für den Spielplan (12.12.2026)

- [x] Macro = benannte Liste von Cues mit „Spielen“/„Auslassen“; Anwenden schaltet zuerst alle Macro-Cues ein (kein Anhäufen).
- [x] Playhead überspringt nach GO ausgelassene (deaktivierte) Cues, auch Cues in deaktivierten Gruppen.
- [x] Fenster Werkzeuge → Macros (Strg+Alt+M): anlegen, duplizieren, ausgewählte Cues hinzufügen, „Jetzt anwenden“ (rückgängig machbar).
- [x] Spielplan: Macro je Termin, Rechtsklick auf einen Tag für ein abweichendes Macro, Anzeige im Kalender und bei „Nächste Starts“.
- [x] Beim automatischen Start: Macro anwenden, dann GO (geprüft mit echtem Termin 1 Minute in der Zukunft).
- Tests: Kern 59 Testfälle / 1914 Prüfungen (Macro anwenden, Speichern, Tages-Macro, Playhead-Sprung).

## Betriebssicherheit: Absturzbericht, Wiederherstellung, Vorwarnung (12.12.2026)

- [x] Absturzbericht: Zugriffsfehler und unbehandelte C++-Ausnahmen schreiben `Dokumente/AVC Studio/Absturzberichte/Absturz-<Zeit>.txt`
      (Ursache, Version, System, letzter Zustand, letzte 30 Meldungen, Aufrufliste); unter Windows zusätzlich `.dmp` (Minidump, dbghelp erst im Absturz geladen).
      Die letzten 20 Berichte bleiben. Werkzeuge → „Absturzberichte anzeigen“.
- [x] Sitzungsmarker `%APPDATA%/AVC Studio/Sitzung.json`: wird bei jeder Änderung (höchstens alle 250 ms, sonst alle 5 s) geschrieben und beim
      sauberen Beenden gelöscht. Bleibt er liegen, fragt der nächste Start: „Fortsetzen“ öffnet Workspace (neuere automatische Sicherung bevorzugt)
      und setzt die Playheads zurück; es wird nichts gestartet. „Neu beginnen“ verwirft die Sicherung.
- [x] Vorwarnung vor Spielplan-Starts: Leiste über der Werkzeugleiste mit Countdown, Uhrzeit und Macro; „Heute nicht starten“ sagt nur diesen
      einen Start ab (bleibt über Absturz/Fortsetzen erhalten), „Wieder einschalten“ macht es rückgängig. Vorwarnzeit im Spielplan wählbar
      (Aus, 1, 2, 5 = Standard, 10, 15, 30, 60 Minuten), gespeichert im Workspace.
- [x] Kern: `SessionState`, `ScheduleEntry::secondsUntil`/`dueDay` (Starttag nach Mitternacht), Tests: Kern 62 Testfälle / 1952 Prüfungen (ASan/UBSan).
- Prüfhilfen: `AVC_TEST_CRASH=segv|throw|abort`, `AVC_TEST_QUIT=<ms>`, `AVC_NO_RECOVERY=1` (kein Sitzungsmarker, kein Dialog).

### Überprüfung (12.12.2026, Xvfb)
- Absichtlicher Absturz (SIGSEGV und Ausnahme): Bericht mit Ursache, Zustand, Meldungen, Aufrufliste.
- `kill -9` nach drei GO: Neustart zeigt Dialog, „Fortsetzen“ lädt Demo, Playhead steht wieder bei Cue 2.
- Sauber beendet: Marker weg, kein Dialog beim nächsten Start.
- Spielplan 3 Minuten voraus: Leiste mit Countdown und Macro „Kurzfassung“; „Heute nicht starten“ → grau; zur Startzeit kein GO, Protokoll
  „übersprungen“; Leiste verschwindet danach.
- Nicht testbar hier: Windows-Minidump (dbghelp) und Windows-Absturzfilter – Windows-CI prüft das Übersetzen.

## Show-Verbindung: Pult (A&H Avantis) und Super Rack (12.12.2026)

- [x] Netzwerk-Ziel „avantis“: TCP 51325, Szene 1–500 als Bankwechsel + Programmwechsel, Basis-MIDI-Kanal wählbar (ab Werk 12)
- [x] Netzwerk-Ziel „Super Rack“: OSC über UDP, Snapshot nach Nummer oder Name
- [x] Cue → „Show-Szene (Avantis + Super Rack)“: Gruppe, die beide Cues gleichzeitig auslöst; Feld „Szene / Snapshot“
- [x] Super Rack: OSC-Empfang (Knopf „Fernsteuerung“, Port 53100, ab Werk aus)
- [ ] Push auf main (wartet auf Freigabe), CI-Läufe prüfen
- [ ] Praxistest an der echten Avantis

### Überprüfung
- Kern 63 Testfälle / 1971 Prüfungen (ASan/UBSan), RackwerkTests bestanden.
- Unter Xvfb: ein GO sendet `bb 00 01 cb 01` (Szene 130, Kanal 12) an ein nachgestelltes Pult und lädt im Super Rack Snapshot 1.

## Super Rack aus der Show-Verbindung entfernt (12.12.2026)
- [x] Cue → „Pult-Szene (Avantis)“: einzelner Netzwerk-Cue, Feld „Avantis-Szene“
- [ ] Push auf main, CI-Lauf prüfen

## Sechs Wünsche aus der QLab-Community (12.12.2026)
- [x] 6 Pegel aller markierten Cues ändern (relativ oder fest), Gruppen samt Kindern
- [x] 5 Cue-Marker: Zeitpunkt in der Datei startet einen Cue (erster Durchlauf); in der Wellenform und als Textfeld
- [x] 4 Taktraster: BPM, Schläge je Takt, erster Takt; Slices und Marker rasten auf Takte ein
- [x] 3 Farbfilter (Lee/Rosco, genähert) für RGB-Scheinwerfer im Licht-Cue
- [x] 2 Licht-Dashboard im Browser (/licht)
- [x] 1 Licht-Cue aus Art-Net-Eingang aufnehmen (eigene Pakete werden ignoriert)
- [x] Push, CI (Lauf 49028861050 grün), Setup im Chat

Überprüfung: 68 Kern-Testfälle (ASan/UBSan) und 46 Medien-Testfälle grün; in der App unter Xvfb geprüft: Marker startet Licht-Cue nach 8 s,
Marker per Rechtsklick (rastet auf den Takt), Aufnahme aus Art-Net-Testpaketen, Farbfilter im Inspector und Dashboard, /licht im Browser, Pegel +3 dB.
Nicht geprüft: echtes Lichtpult, echtes Tablet, Windows-Laufzeit.

## Stabilität (12.12.2026) – umgesetzt
Befund vorab: 8 min Dauerlast ohne Fehler; ThreadSanitizer ohne Meldung; ein OSC-Paket mit ungültigem UTF-8 beendete die App.

- [x] OSC: ungültige Zeichen verwerfen, Befehle in try/catch, JSON ersetzt ungültige Zeichen
- [x] Windows: kein Standby, Bildschirmschoner oder Drosselung
- [x] Audio-Gerät weg (auch abgezogenes ASIO): Warnung, kein stiller Wechsel, Rückkehr zum Gerät
- [x] GO dekodiert nie selbst; Protokolle im eigenen Thread; Dateiprüfungen im Hintergrund
- [x] Netzwerk-Ziel umschalten, Rückgängig und Backup-Abgleich richten nur Geändertes neu ein
- [x] Backup-Lebenszeichen aus dem Engine-Takt mit eigenem Sender (nur solange die Oberfläche lebt)
- [x] Höchstens 8 vorbereitete Video-Decoder; Audiodaten beim Öffnen eines anderen Workspaces frei
- [x] USB-/Netzlaufwerk: Datei ganz laden statt Speicherabbild (einfacher als der geplante Lese-Thread)
- [x] Neu gefunden im Dauertest: Absturz in `Engine::cleanup`, wenn zwei Cues zugleich enden

### Prüfung
74 Kerntests (ASan/UBSan) und 46 Medientests grün; App unter Linux gebaut; defektes OSC-Paket und GO während des Ladens
nachgestellt; Dauerlauf 170 s mit 8345 Befehlen samt Datenmüll ohne Absturz, Speicher 172 → 178 MB.

### Offen
- Nicht auf echtem Windows mit Audio-Interface geprüft (Ausfall/Rückkehr von ASIO dort proben).
- Ein nicht vorbereiteter Video-Decoder öffnet beim GO noch synchron.
- Älterer Fehler (nach Codelesen): Ein- und Ausblendung im selben Cue – die Ausblendung ersetzt die Einblendung.

## Showtauglichkeit: Zuverlässigkeits-Audit (13.12.2026)

Ziel: absolut zuverlässiger Betrieb in einer echten Show. Vorgehen: erst messen und beweisen, dann nur reparieren, was gefunden wird.

- [x] A. Stand gebaut; Kern 75 Tests (2067 Prüfungen, ASan/UBSan) grün; Medientests grün (unter TSan nur Zeitgrenzen der Lasttests verfehlt, weil 5–15× langsamer)
- [x] B. ThreadSanitizer über die Medientests (Audio-, Video-, Netzwerk-Threads): 0 Warnungen
- [x] C. Zufallstests `tests/FuzzCore.cpp` (OSC, Lichtbefehle, Workspace-JSON, Sitzung, Tagesschlüssel): 40 000 + 6 × 150 000 Läufe; zwei echte Fehler gefunden und behoben (siehe unten); HTTP-Fernbedienung mit kaputten Anfragen von Hand geprüft
- [x] D. Audio-Thread per Codedurchsicht (Unteragent): keine Sperren/Allokationen außer `try_lock`; ergänzt: Denormalschutz, Plugin-Ausnahmen werden abgefangen
- [~] E. Dauerlauf: lief bereits in der Sitzung davor (170 s, 8345 Befehle, 172 → 178 MB); hier nicht wiederholt
- [~] F. Fehlerfälle: Audiogerät/Dateien/Absturz geprüft (früher); Bildschirmwechsel im Betrieb und Master-Effekte nach Geräteneustart mit anderer Abtastrate bleiben offen
- [x] G. Abnahme-Checkliste für Windows: `tasks/abnahme-windows.md`

### Gefundene und behobene Fehler
- `Workspace::fromJson` warf bei falsch typisierten Feldern (`"format":-1`) eine Ausnahme → jetzt Fehlermeldung, Arbeitsstand bleibt unverändert; beschädigte Zwischenablage fügt nichts ein.
- Lichtbefehl mit mehr als 9 Ziffern (`std::stol`) warf `out_of_range` → abgelehnt.
- Fernbedienung (HTTP): Server fing keine Ausnahmen; Kopfzeilen-Positionen wurden in einer kleingeschriebenen Kopie mit anderer Bytelänge gesucht → ASCII-Kleinschreibung, `try/catch` je Anfrage (Antwort 500, Server läuft weiter).
- Audio-Thread: `ScopedNoDenormals`; Plugin-Ausnahme schaltet das Plugin auf Bypass.
- MIDI-Takt und Active Sensing werden verworfen (keine Warteschlangenflut im Nachrichten-Thread).

### Zweite Runde (13.12.2026)
- [x] Speichern: Text unter der Sperre erzeugen, Datei ohne Sperre schreiben (`Workspace::writeFile`); Änderungszähler, damit zwischenzeitliche Änderungen „ungespeichert“ bleiben. In der App geprüft (Strg+S schreibt Datei und `.bak`).
- [x] Bildschirmwechsel im Betrieb: `StageManager::checkDisplays` im 250-ms-Takt baut die Ausgabefenster neu auf.
- [x] Effekte werden nach jedem Gerätestart neu aufgebaut (andere Abtastrate).
- Nach Nachprüfung kein Fehler: `refreshEffects` baut Plugins ohne Sperre; `preload` liest nur über den asynchronen Cache.

- [x] Video-Decoder: Öffnen und Stream-Analyse brechen nach 15 s ab (hängende Netzfreigabe blockiert keinen Thread mehr); 46 Medientests grün.

### Noch offen
- `refreshMediaInfo` öffnet Dateien unter `modelLock` (nur beim Laden/Ersetzen).
- Bildschirmwechsel nur unter Windows mit echtem Beamer prüfbar (Checkliste).

## Fernbedienung auf einen Klick (13.12.2026)
- [x] Werkzeuge → „Fernbedienung …“: Schalter ein/aus, Adresse, QR-Code (Nayuki qrcodegen, MIT), „Adresse kopieren“, Kennwortfeld, Hinweis zur Windows-Firewall
- Prüfung: Server startet beim Einschalten (HTTP 200, /api/state), QR-Code per OpenCV ausgelesen = Adresse
- Offen: Firewall-Abfrage von Windows und echtes Tablet nur am Show-Rechner prüfbar

## Pult-Mute für die Avantis (14.12.2026)
- [x] Cue „Pult-Mute (Avantis)“: Kanalart, Nummer, Mute an/aus; Protokoll nach A&H „Avantis MIDI TCP/IP Protocol“ (Note On 7F/3F + Note Off, MIDI-Kanal = Basiskanal + Versatz je Kanalart)
- [x] Kerntest (Bytes für Eingang, Aux, DCA, Mute-Gruppe, FX-Return, Fehlerfälle); Ende-zu-Ende gegen TCP-Testserver: `/mute dca 2 an` → `9f 37 7f 9f 37 00`
- [ ] Praxistest an der echten Avantis (Firmware V2.0 oder neuer, Utility → Control → MIDI: TCP aktiv, Basiskanal prüfen)
- [x] Pegel: `/fader <Art> <Nr> <dB>` per NRPN (Parameter 17); Fade über die Zeit mit dem vorhandenen Netzwerk-Fade (Ende-zu-Ende: −20 → 0 dB in 1 s ergibt 0x44 … 0x6B)

## Hardware-Testassistent
- [x] Fenster mit 13 Tests, Sicherheitsabfragen, Bericht (Datei, Zwischenablage); Avantis-Mute und Lichttest mit Auswahl; im Xvfb geprüft (Bericht, Mute-Bytes 9b 00 7f / 9b 00 3f)
- [ ] Mit echter Hardware am Show-Rechner durchlaufen (Nutzer)
- [x] Zurücksetzen-Knöpfe (∞ / Ende) neben Wiederholungen, MIDI-Durchläufe, Slice-Wiederh., Endzeit und endlosen Dauern (Standbild, Mikro, Timecode, Text)

## Pulte dLive (S3000/S7000) und SQ
- [x] Kanaltabellen und Bytes nach Allen-&-Heath-Protokollen (dLive V1.9, SQ Issue 5), Kerntests (78 Fälle)
- [ ] Am echten dLive/SQ prüfen: Basis-MIDI-Kanal und TCP/IP am Pult freigeben, Mute/Pegel/Szene testen (Hardware-Test); SQ: Fader-Law „Linear Taper“

## Pulte: Sends, Panorama, Softkeys (14.12.2026)
- [x] `/send` (Avantis, dLive: SysEx; SQ: NRPN, Tabellen an den Beispielen des Protokolls geprüft), `/pan` und `/softkey` (nur SQ), Kerntests (79 Fälle), Ende-zu-Ende gegen Testserver (SQ-Bytes wie im Dokument)
- [ ] Am echten Pult prüfen: Avantis/dLive-Send (Ziel-Kanalangabe SndN/SndCH), SQ-Send an Aux und FX, SQ-Panorama, SQ-Softkey (bei manchen Programmen Oktave C2/C4 – am Pult als „Softkey“ belegt lassen)
- [ ] Noch offen: Rückmeldung vom Pult und Zustandsvergleich vor der Show; Panorama/Zuweisungen/Vorverstärker für Avantis/dLive (Protokoll-Dokument liefert sie nicht)

## Menü „Einstellungen“ (14.12.2026)
- [x] Eigenes Menü neben „Datei“ mit „Einstellungen …“ und einem Eintrag je Reiter (springt direkt hin)

## Pulte: Midas M32, Yamaha CL/QL, TF, DM7 (14.12.2026)
- [x] Tabellen, Bytes (OSC/UDP für M32 und DM7, Textbefehle/TCP für CL und TF), Netzwerk-Zeilen, Hardware-Test ohne TCP-Verbindung für UDP-Ziele, Kerntests (80 Fälle), Ende-zu-Ende gegen Testserver
- [ ] Am echten Pult prüfen: M32 (Fader-Kennlinie, Mute), CL/TF (Port 49280 ist nur aus anderen Yamaha-Unterlagen bekannt), DM7 (OSC am Pult freigeben)
- [ ] Offen: M32-Szenenabruf (Befehl nicht belegt), CL/TF-Busse, DCA und Sends, Midas HD96 (kein Netzwerkprotokoll gefunden, nur MIDI-DIN)

## Dunkel- und Hellmodus (14.12.2026)
- [x] Farbwerte veränderbar (Theme.h/.cpp), helle Palette, Umschalten sofort ohne Neustart, Wahl in „darstellung.txt“ (Benutzerordner), Menü „Einstellungen → Darstellung“ (Dunkel, Hell, Wie Windows); im Xvfb in beiden Modi geprüft
- [ ] Offen: Fenster einzeln im Hellmodus durchsehen (Stage-Ausgabe, Spielplan, Makros, Lichtfenster, Hardware-Test), feste Farbwerte in einzelnen Fenstern; „Wie Windows“ folgt dem Wechsel nur beim Start

## Gleichwertig zu QLab 5 (14.12.2026) – geprüfte Lückenliste
Erledigt in Runde 1:
- [x] OSC-Auslöser je Cue (Inspector „OSC-Auslöser“, Adresse wie `/licht/an`), OSC `/undo`, `/redo`, `/save`, `/cue/<n>/reset` (behebt den Fehler der Vorlage „Cue zurücksetzen“)
Offen, in dieser Reihenfolge:
- [x] Timecode: Nachlaufen (Audio und Video, 10 Minuten zurück) und Freewheel, beides als Schalter unter Einstellungen → Show Control; nicht mit echtem MTC/LTC geprüft (kein Gerät im Testsystem)
- [ ] Timecode: Verhalten bei Verlust einstellbar (Cues stoppen), Nachlauf für weitere Cue-Typen
- [x] Mehrere Zugangscodes mit Rollen (ansehen, steuern, bearbeiten) für die Fernbedienung (Einstellungen → Show Control → „Weitere Zugangscodes“, z. B. `1111=ansehen, 2222=steuern`); per HTTP geprüft
- [x] Rollen/Kennwort für OSC (siehe OSC-Wörterbuch)
- [ ] HTTPS für die Fernbedienung
- [x] Vorhören (Taste V) für Video, Text, Kamera und Licht: Bild in der Video-Vorschau (unsichtbare Vorhör-Stage, nie auf einer Ausgabe), Ton über den Vorhör-Patch, Licht in eigener Vorschau-Engine ohne Netzwerkausgabe (Werte im Licht-Dashboard); per Screenshot geprüft
- [x] Mehrere Video-Effekte je Cue (Weichzeichner, Mosaik, Vignette, Chroma-Key, zusätzlich zur Farbkorrektur) und fünf weitere Mischmodi (Farbig abwedeln/nachbelichten, Weiches/Hartes Licht, Ausschluss); per Vorhören-Screenshot geprüft
- [ ] Skripting erweitern (Cue-Eigenschaften lesen und setzen, Cues anlegen)
- [x] OSC-Wörterbuch: `/new <Typ>`, `/delete/<Nr>`, `/delete_id/<Kennung>`, `/move/<Nr> <Index> [<Ziel>]`, `/select/<Nr|next|previous>`, `/select_id`, `/cue/selected|active|playhead/…`, `colorName`, `continueMode`, `cueTargetNumber/ID`, `/showMode`; `/connect/<Show> <Kennwort>` mit Rollen (ansehen, steuern, bearbeiten) auch für OSC (Backup-Rechner ausgenommen); live per UDP geprüft. Offen: `/updates`, `/settings`
- [ ] Benannte Schnappschüsse (Versionen), Warnungen-Fenster mit Sprung zum Cue und Reparatur
- [ ] NetzwerkCue-Vorlagen (ETC EOS, d&b, Meyer Galaxy …)
- [ ] Gleichzeitiges Bearbeiten durch mehrere Rechner (groß)
- [ ] Nicht machbar ohne Zusatz: Blackmagic-Ausgabe (SDK und Hardware nötig), Syphon (nur macOS)

## Lizenzen vor dem Verkauf (18.12.2026)
- [x] Bestandsaufnahme in docs/LIZENZEN.md; Lizenztexte im Installer unter „Lizenzen“; NDI-Markenhinweis; Info-Fenster
- [ ] Entscheidung AGPL oder geschlossene Lizenz (JUCE-/ASIO-Lizenz), anwaltliche Prüfung, Markenrecherche DPMA/EUIPO
