# Abnahme auf dem Show-Rechner (Windows)

Was hier unter Linux nicht geprüft werden kann. Vor jeder Show einmal durchgehen und abhaken.

## Audio
- [ ] ASIO-Gerät auswählen, 16 Kanäle ausgeben, Latenz bei 128 Samples ohne Knacken
- [ ] Stecker des Interfaces im Betrieb ziehen: Warnung erscheint, Wiedergabe kommt nach dem Einstecken zurück
- [ ] 50 Audio-Cues gleichzeitig, CPU-Last unter 50 %

## Bild
- [ ] Zweiter Bildschirm / Beamer: Stage-Ausgabe auf dem richtigen Schirm, Vollbild
- [ ] Kabel des Beamers im Betrieb ziehen und stecken: Ausgabe kommt zurück (noch nicht gebaut: bitte probieren und melden)
- [ ] Vier 1080p-Videos gleichzeitig ohne Ruckeln, JPEG/PNG als Standbild

## Steuerung
- [ ] MIDI-Gerät: MIDI Learn, Note/Program Change löst GO aus; MIDI-Takt am selben Eingang stört nicht
- [ ] Zeitcode (MTC/LTC) laufen lassen, Cues starten pünktlich
- [ ] Stream Deck mit echtem Gerät: Tasten, Anzeige, Plugin
- [ ] OSC von zweitem Rechner / Tablet-Fernbedienung im WLAN

## Betriebssicherheit
- [ ] Rechner nach Sleep/Ruhezustand prüfen: kein Standby während der Show
- [ ] Absichtlich Prozess im Task-Manager beenden: Wiederherstellungsdialog, „Fortsetzen“ stellt den Stand her
- [ ] Absturzbericht (`Dokumente\AVC Studio\Absturzberichte`) enthält `.dmp`
- [ ] Spielplan: Vorwarnung erscheint, „Heute nicht starten“ wirkt
- [ ] Explorer: Dateien und Ordner ins Fenster ziehen, auch viele auf einmal
- [ ] Workspace auf USB-Stick/Netzlaufwerk: Stick im Betrieb ziehen – Warnung, kein Absturz
- [ ] Backup-Rechner: Umschalten bei Ausfall
- [ ] Fernbedienung: Werkzeuge → Fernbedienung einschalten, Windows-Firewall „Zugriff zulassen“, QR-Code mit Tablet scannen, GO per Browser
- [ ] Hardware-Test mit echten Geräten durchlaufen (Werkzeuge → Hardware-Test …): alle Tests, Testton, Avantis-Mute (unkritischer Kanal), Scheinwerfer an, Bericht speichern und prüfen
- [ ] dLive (S3000/S7000) bzw. SQ-5+: Ziel „Name; IP; 51325; dlive|sq; Kanal“ anlegen, Hardware-Test → Kanal stumm, Pegel und Szene prüfen
- [ ] Pult-Befehle am echten Pult: Send (Avantis/dLive/SQ), SQ-Panorama, SQ-Softkey (siehe README, „Weitere Pult-Befehle“)
- [ ] M32, Yamaha CL/QL, TF, DM7: Ziel anlegen (m32|yamaha-cl|yamaha-tf|dm7), Hardware-Test, Mute und Pegel eines unkritischen Kanals prüfen; DM7: OSC am Pult freigeben
