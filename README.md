# AVC Studio

Show-Steuerung für Theater, Events und Installationen – Audio, Video und Text in Cue-Listen,
ausgelöst per GO. Vorbild ist [QLab 5](https://qlab.app/docs/v5/); AVC Studio läuft unter Windows 10/11
und unterstützt ASIO-Audiogeräte.

## Funktionen (Ausbaustufe 1)

**Cues und Abläufe**
- Cue-Listen mit Playhead/Standby, GO (Leertaste), STOP (Esc: alles ausblenden – zweimal = sofort stoppen)
- Pre-Wait, Post-Wait, Auto-Continue, Auto-Follow; der Playhead überspringt mitlaufende Cues
- Gruppen: *Erstes Kind starten und betreten*, *Erstes Kind starten*, *Zufällig* (jedes Kind einmal, dann neu),
  *Playlist* (mit Crossfade, Zufallsreihenfolge, Wiederholen) und *Timeline* (alle gleichzeitig)
- Steuer-Cues: Start, Stop (optional mit Ausblenden), Pause, Load (Laden bei Zeit), Reset, GoTo, Target,
  Arm, Disarm, Devamp, Wait, Memo
- Fade-Cues für Haupt- und Ausgangspegel, Deckkraft, Position, Skalierung und Rotation
  (Kurven: linear, S-Kurve, schnell, langsam; absolut oder relativ; Ziel danach stoppen)
- Cue-Carts (Raster mit Einspielern, Tastenkürzel je Cue)
- Erneuter Start eines laufenden Cues: nichts tun, stoppen, Panik, neu starten oder zusätzlich starten
- Rückgängig/Wiederholen für jede Bearbeitung, Kopieren/Einfügen, Gruppieren, Neu nummerieren
- Show-Modus (F12) sperrt alle Bearbeitungen

**Audio**
- ASIO, WASAPI und DirectSound; Audio-Patches verteilen Cue-Ausgänge auf beliebige Gerätekanäle
- Sampelgenaue Starts (die Engine plant mit Vorlauf), lückenloses Auto-Follow
- Matrix-Mixer je Cue (Dateikanäle × Cue-Ausgänge) mit Haupt- und Ausgangspegeln, Trim
- Start-/Endzeit, Wiederholungen, Endlosschleifen, Slices mit eigenen Wiederholungen, Devamp
- Rate 0,03–33 mit hochwertiger Samplerate-Wandlung
- Knackfreies Stoppen und Pausieren, Vorhören über einen eigenen Patch
- WAV, AIFF, FLAC, MP3, Ogg sowie über FFmpeg M4A/AAC und die Tonspur von Videodateien
- Lange WAV-/AIFF-Dateien (ab 2 Minuten) werden von der Platte gestreamt statt in den Arbeitsspeicher geladen
- Objekt-Audio: Klangobjekte im Raum platzieren (ziehen), Lautsprecherpositionen je Patch, Positionen per Fade bewegen

**Video**
- Stages mit fester Auflösung, Ausgabe als Vollbild auf beliebigen Bildschirmen; mehrere Ausgänge je Stage mit Eckpunkt-Entzerrung, weichen Kanten und Masken; HAP, HAP Alpha und HAP Q werden direkt auf der Grafikkarte entpackt; Stage-Bild als NDI-Quelle oder Spout-Sender (Windows) für andere Programme
- Video- und Bild-Cues (H.264, HEVC, ProRes, Hap, Photo-JPEG, PNG/JPG …) über FFmpeg
- Einpassen/Ausfüllen/Strecken oder freie Geometrie (Position, Skalierung, 3D-Rotation, Anker, Beschnitt)
- 1001 Ebenen, Deckkraft, Blend-Modi, „letztes Bild halten“
- Text-Cues (Schrift, Größe, Farbe, Hintergrund, Ausrichtung)
- Kamera-Cues: Live-Bild von Webcams und Capture-Karten (DirectShow) mit Geometrie, Effekten und Fades; Testbild; NDI-Quellen (ndi:Name); Spout-Sender anderer Programme (spout:Name, Windows); Webseiten als Ebene mit durchsichtigem Hintergrund (Edge oder Chrome nötig, Ton über das Standard-Audiogerät)
- Audio ist die Master-Uhr: Bild und Ton laufen synchron

**Show Control**
- OSC-Empfang auf Port 53000 mit QLab-kompatiblen Befehlen (`/go`, `/stop`, `/panic`, `/cue/5/start`, `/playhead/next` …);
  Pegel und Geometrie wie QLab: `/cue/5/sliderLevel/0 -6`, `/cue/5/translationX 100`, `/cue/5/scaleX`, `/cue/5/rotation`, `/cue/5/opacity`, relativ mit `/+` bzw. `/-` (z. B. `/cue/5/sliderLevel/0/- 1`)
- Show-Verbindung: „Pult-Szene“ (Menü Cue) ruft mit GO eine Szene an der Allen & Heath Avantis ab (TCP 51325, Basis-MIDI-Kanal ab Werk 12).
- Unterstützte Pulte (Einstellungen → Netzwerk, Zeile „Name; IP; 51325; avantis|dlive|sq; MIDI-Kanal“): Avantis, dLive (Surfaces S3000/S5000/S7000 und MixRack, mehr Kanäle) und SQ (SQ-5, SQ-5+ …; Pegel setzt Linear Taper voraus, ab Werk; Pegel −60 … +10 dB). Mute, Pegel und Szenenabruf; Werte nach den Protokoll-Dokumenten von Allen & Heath, noch nicht an echten dLive-/SQ-Pulten geprüft.
- Weitere Pult-Befehle (Netzwerk-Cue, Inspector „Pult-Send“, „Pult-Panorama“, „Pult-Softkey“): `/send eingang 5 aux 2 -10` (Send-Pegel von Eingang an Aux oder FX-Send, alle drei Pulte; Avantis/dLive per SysEx, SQ per NRPN), `/pan eingang 5 -30` (Panorama zum LR, −100 … 100, nur SQ) und `/softkey 3` (Softkey 1–16, nur SQ). Für Avantis/dLive sind Panorama und Softkeys in den veröffentlichten Protokollen nicht beschrieben und deshalb nicht eingebaut.
- Midas M32 sowie Yamaha CL/QL, TF und DM7 (Netzwerk-Ziel „Name; IP; Port; m32|yamaha-cl|yamaha-tf|dm7“, Standard-Ports 10023 / 49280 / 49280 / 49900): M32 und DM7 per OSC über UDP, CL/QL und TF per Textbefehlen über TCP. Mute, Pegel und Panorama (Eingang), M32 und DM7 zusätzlich Sends, Busse, DCA; DM7 auch Mute-Gruppen; Szenen für CL/QL, TF und DM7 (M32: Szenenabruf nicht eingebaut). CL/QL und TF decken nur die Eingänge ab, weil Bus-, DCA- und Send-Befehle in den geprüften Unterlagen fehlen. Midas HD96: ohne dokumentierte Netzwerksteuerung nicht eingebaut.
- Darstellung: dunkel (Standard), hell oder wie Windows, umschaltbar im Menü „Einstellungen → Darstellung“ (wirkt sofort in allen offenen Fenstern, wird gemerkt).
- Video-Effekte je Cue: Weichzeichner, Mosaik, Vignette und Chroma-Key wirken zusammen mit der Farbkorrektur; dazu fünf weitere Mischmodi (Inspector → Effekte / Blend-Modus).
- Vorhören (V) auch für Video, Text, Kamera und Licht: nur in der Video-Vorschau bzw. im Licht-Dashboard, nichts geht an Beamer oder Lichtpult.
- Fernbedienung mit Rollen: Hauptkennwort darf alles; weitere Zugangscodes können nur ansehen, steuern oder bearbeiten (Einstellungen → Show Control).
- „Pult-Mute“ (Menü Cue) schaltet mit GO einen Kanal der Avantis stumm oder gibt ihn frei: Eingang, Gruppe, Aux, Matrix, FX, Main, DCA oder Mute-Gruppe (Nachricht z. B. `/mute dca 2 an`). Dieselbe Cue-Art setzt auch Pegel (`/fader dca 2 -10`, −54 bis +10 dB oder `-inf`); mit „Wert über die Zeit senden“ (Reiter Netzwerk) fährt der Cue den Fader als Fade.
  IP-Adresse unter Einstellungen → Netzwerk eintragen.
- Netzwerk-Cues (OSC oder UDP an beliebige Ziele), MIDI-Cues (Noten, CC, Programmwechsel, SysEx, MIDI Show Control)
- MIDI-Auslöser je Cue, MSC-Empfang (GO, STOP, RESUME, RESET)
- Timecode-Cues erzeugen MTC oder LTC (über einen Audio-Ausgang); empfangener MTC oder LTC (Geräteeingang) löst Cues zu festen Zeiten aus, Drop-Frame inklusive
- OSC-Antworten und Abfragen wie QLab (`/reply`, `/cueLists`, `/runningCues`, `/listen`-Updates), MSC-Broadcast
- OSC bearbeiten wie QLab: `/new`, `/delete_id`, `/move`, `/select`, `/cue/selected/…`, `/cue/active/…`, Farbe, Weiterlaufen, Ziel; mit Kennwort/Zugangscodes über `/connect/<Show> <Kennwort>` (Rollen ansehen, steuern, bearbeiten).
- Übersteuerungen (MIDI, MSC, SysEx, Netzwerk, Timecode, Art-Net) und Timecode-Statusfenster
- Fernbedienung im Browser (Tablet/Handy im selben Netz, optional mit Kennwort): GO, Stopp, Playhead und Cues bearbeiten (Name, Zeiten, Pegel, Geometrie …; im Show-Modus gesperrt)
- Hardware-Test (Werkzeuge → Hardware-Test …): prüft Audio (mit Testton), MIDI, Netzwerk-Ziele, Avantis-Mute, Kameras, Bildschirme, Licht (Scheinwerfer an), Fernbedienung und Speicher; Bericht als Textdatei in Dokumente/AVC Studio/Testberichte mit Liste aller Fehler
- Backup-Rechner: alle Bedienbefehle werden per OSC gespiegelt, jede Workspace-Änderung per TCP (OSC-Port + 1) übertragen;
  der Backup übernimmt sie ohne Unterbrechung und sichert sie in seine eigene Datei (Medien in gleicher Ordnerstruktur ablegen); fällt der Hauptrechner aus
  (keine Lebenszeichen mehr), schaltet der stumm mitlaufende Backup Ton und Licht automatisch frei
- Einfache Bedienoberfläche für Laien (GO, Stop, Pause, Panik; Strg+Umschalt+E)
- Elgato Stream Deck: eigenes Plugin (GO mit Standby-Anzeige, STOP, Pause, Playhead, einzelne Cues mit Zustand,
  eigene OSC-Befehle, Drehregler am Stream Deck +) – siehe `streamdeck/LIESMICH.md`
- MIDI-Datei-Cues (Standard-MIDI-Dateien mit Tempo und Durchläufen)
- Script-Cues in JavaScript (`avc.go()`, `avc.start("5")`, `avc.osc(…)` …)

**Licht**
- Art-Net und sACN (E1.31), Licht-Patch mit Scheinwerfern und Parametern
- Licht-Bibliothek mit eingebauten Gerätetypen, Auto-Patch, Gruppen; Import von Gerätedateien (GDTF und Open Fixture Library)
- Licht-Cues mit Befehlszeile (`1-4 @ 50`, `Front blau = 100`, `alle @ 0`), Fadezeit und Kurve
- Licht-Dashboard mit Fadern, Werte als Licht-Cue speichern

**Weitere Cues und Funktionen**
- Mic-Cues: Live-Eingänge über Matrix und Patch
- Rate mit Tonhöhenerhalt (Time-Stretch), Ein-/Ausblenden direkt im Audio- und Video-Cue
- Video-Effekte: Helligkeit, Kontrast, Sättigung, Gamma, Invertieren, Einfärben

**Betriebssicherheit**
- Lautheit angleichen (EBU R 128): Einspieler messen und per Trim auf gleiche Lautheit bringen, ohne zu übersteuern
- Countdown für die Bühne im Browser (Adresse der Fernbedienung + /countdown): große Restzeit, Warnfarben, optional Uhrzeit
- Ab hier proben (Strg+Umschalt+G): stellt Licht, laufende Loops und Pegel so her, als wäre die Show bis zum gewählten Cue gelaufen
- Talkback-Ansagen: Text im Cue („Achtung, Gewitter“) wird gesprochen, sobald der Cue Standby ist (Windows-Sprachausgabe, eigener Patch)
- Probennotizen per Taste (Strg+Umschalt+N) am laufenden Cue, später abhaken oder als PDF weitergeben
- Cue-Liste als PDF (zum Drucken für Inspizienz, Ton, Licht) oder CSV für Excel exportieren (Strg+P)
- Show-Protokoll für die Abendmeldung: jeder Bedienbefehl mit Uhrzeit, Quelle und Fehlern als CSV (Ordner „Show-Protokolle“ neben dem Workspace)
- Vorab-Prüfung vor Einlass (Strg+Umschalt+P): Ampel für Audiogeräte, Dateien, Bildschirme, Licht, MIDI, Backup-Rechner und Speicherstand
- Werkzeuge: Suchen/Ersetzen, Launcher (Strg+K), Cue-Eigenschaften einfügen, Fade zurücknehmen, Werte vom Ziel,
  Uhrzeit-Auslöser, Cue-Folge aufnehmen, Workspace-Vorlagen, verwandte Cues hervorheben
- VST3-Effekte je Audio-Cue und auf allen Geräteausgängen; parametrische Fade-Kurven, 2D-Pfad-Fades, Rate-Fades
- Automatische Sicherung alle 30 Sekunden, Wiederherstellung nach einem Absturz
- Speichern über eine temporäre Datei plus `.bak`-Sicherung
- Statusfenster mit allen Problemen (fehlende Dateien, fehlende Ziele) und Protokoll
- Fehlende Dateien in einem Ordner suchen; Workspace samt Medien in einen Ordner sammeln
- Doppel-GO-Schutz (einstellbare Mindestzeit zwischen zwei GOs)
- Showbetrieb: kein Standby oder Bildschirmschoner; fällt das Audiogerät aus, wird gewarnt und nicht still auf ein anderes gewechselt;
  GO wartet nie auf eine Datei (ein noch ladender Ton startet, sobald er da ist)

### Neu: Wünsche aus der QLab-Community

- **Pegel mehrerer Cues ändern** (Werkzeuge): alle markierten Cues um z. B. +3 dB ändern oder auf einen Wert setzen; Gruppen samt Inhalt
- **Cue-Marker:** Rechtsklick in die Wellenform (oder Feld „Cue-Marker“, z. B. `0:12 = 5`) startet an dieser Stelle einen Cue, je Start einmal; Schleifen, Devamp und Slice-Sprünge werden berücksichtigt, ein Fade der Rate während der Wiedergabe nicht
- **Taktraster:** Tempo, Schläge je Takt und erster Takt; Slices, Start/Ende und Marker rasten auf Takte ein (Alt = frei)
- **Farbfilter:** Lee-/Rosco-Auswahl im Licht-Cue und Licht-Dashboard für RGB-Scheinwerfer (Bildschirm-Näherung, keine Messwerte)
- **Vom Lichtpult aufnehmen:** Licht-Dashboard liest kurz den Art-Net-Eingang (Port 6454) und legt daraus einen Licht-Cue an
- **Licht-Dashboard auf dem Tablet:** Adresse der Fernbedienung + `/licht`


## Tastenkürzel

Die Belegung folgt QLab 5 (Strg statt ⌘) und lässt sich unter Einstellungen → Tastenbelegung ändern.

| Taste | Aktion |
|---|---|
| Leertaste | GO |
| Esc / Esc zweimal | alles ausblenden (STOP) / sofort stoppen |
| `[` / `]` | alle pausieren / fortsetzen (deutsche Tastatur: AltGr+8 / AltGr+9) |
| V / L / P | Vorhören / Auswahl laden / Auswahl pausieren-fortsetzen |
| S / S zweimal | Auswahl ausblenden / sofort stoppen |
| N, Q, O, T | Nummer, Name, Notizen, Ziel bearbeiten |
| E, D, W | Pre-Wait, Dauer, Post-Wait bearbeiten |
| C / F | Fortsetzung wechseln / markieren |
| Strg+0 … 9 | neuer Cue: Gruppe, Audio, Mikrofon, Video, Kamera, Text, Licht, Fade, Netzwerk, MIDI |
| ↑ / ↓, Strg+Umschalt+↑/↓ | Playhead bewegen |
| Strg+↑ / Strg+↓ | Auswahl bewegen |
| Strg+Alt+↑ / ↓ | Auswahl verschieben |
| `=` / `-` | Playhead zur nächsten / vorherigen Sequenz |
| `>` / `<` | alle Gruppen auf- / zuklappen |
| Strg+T / Strg+R / Strg+D | Laden bei Zeit / neu nummerieren / Nummern löschen |
| Strg+J / Strg+Alt+J / Strg+Umschalt+J | Cue auswählen / Playhead auf Cue / zu den Zielen springen |
| Strg+Umschalt+T / Strg+Umschalt+R | Pegel vom Ziel / Fade umkehren |
| Strg+I / Strg+L / Strg+B | Inspector / Seitenleiste / Status und Warnungen |
| Strg+Umschalt+[ / ] | Bearbeiten- / Show-Modus |
| Strg+Umschalt+O / Strg+Umschalt+D / Strg+, | Übersteuerungen / Licht-Dashboard / Einstellungen |
| Strg+F, Strg+K, Strg+Umschalt+V | Suchen, Launcher, Eigenschaften einfügen |

## Installation

Unter [Releases](../../releases) liegt immer der neueste Build (`AVC-Studio-Setup.exe` oder die portable ZIP-Datei).

## Selbst bauen

Voraussetzungen: Visual Studio 2022, CMake ≥ 3.22, FFmpeg 7.1 als „shared“-Build (z. B. BtbN LGPL).

```
cmake -S . -B build -A x64 -DAVC_FFMPEG_DIR=C:\pfad\zu\ffmpeg
cmake --build build --config Release
ctest --test-dir build -C Release
```

JUCE wird beim Konfigurieren automatisch geladen. Nur den Kern (ohne JUCE/FFmpeg) bauen und testen:
`cmake -S . -B build -DAVC_BUILD_APP=OFF -DAVC_BUILD_MEDIA_TESTS=OFF`.

## Aufbau

| Ordner | Inhalt |
|---|---|
| `core/avc` | Cue-Modell, Engine (GO, Waits, Gruppen, Steuer-Cues), Workspace-Datei – ohne JUCE |
| `media/audio` | Audio-Engine (Stimmen, Matrix, Patches), Dateicache, gemeinsame Uhr |
| `media/video` | FFmpeg-Dekodierung, Video-Engine (Ebenen, Geometrie, Fades) |
| `app` | Oberfläche (JUCE), OpenGL-Ausgabe der Stages |
| `tests` | Kern-Tests und Audio-/Video-Tests |

## Lizenz

AVC Studio steht unter der GNU Affero General Public License v3 (siehe `LICENSE.md`).
Verwendete Fremdsoftware: siehe `THIRD-PARTY.md`.
AVC Studio ist ein eigenständiges Projekt und steht in keiner Verbindung zu Figure 53 (QLab).
