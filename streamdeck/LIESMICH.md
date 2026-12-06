# AVC Studio – Stream-Deck-Plugin

Steuert AVC Studio mit einem Elgato Stream Deck (auch Stream Deck +, Mini, XL, Mobile). Das Plugin spricht OSC
(wie QLab, Port 53000) und braucht keine weiteren Programme.

## Installieren
- Das Setup kopiert das Plugin automatisch in die Stream-Deck-Software (`%APPDATA%\Elgato\StreamDeck\Plugins`) –
  nichts extra öffnen oder installieren. Läuft die Stream-Deck-Software, wird sie kurz beendet und neu gestartet.
- Portable Version oder Stream Deck erst später installiert: in AVC Studio *Werkzeuge → Stream-Deck-Plugin installieren …*
  (kopiert das Plugin ebenfalls direkt). Voraussetzung: Stream-Deck-Software 6.4 oder neuer.
- In AVC Studio muss unter *Einstellungen → Show Control* „OSC“ eingeschaltet sein (Standard, Port 53000).

## Aktionen
| Aktion | Wirkung | Anzeige auf der Taste |
|---|---|---|
| GO | nächsten Cue starten | Nummer und Name des Standby-Cues |
| STOP | alles ausblenden und stoppen (wie Esc) | |
| Sofort stoppen | alles sofort stoppen | |
| Alle pausieren / fortsetzen | Pause bzw. Weiter | |
| Playhead zurück / vor | Standby verschieben | |
| Cue starten / stoppen / pausieren | einzelner Cue (Nummer einstellen) | Name, Zustand (läuft, wartet, pausiert, kaputt), Farbe |
| Eigene OSC-Nachricht | beliebiger Befehl, z. B. `/cue/5/load 10` | |
| Playhead (Drehregler, Stream Deck +) | drehen = Playhead, drücken/tippen = GO | Standby-Cue im Display |
| Pegel / Geometrie (Drehregler, Stream Deck +) | drehen = Pegel (Haupt oder Ausgang n), Position X/Y, Größe, Drehung oder Deckkraft eines Cues (leere Nummer = Standby-Cue); drücken/tippen = Grundwert | Wert und Balken im Display |

Jede Aktion hat die Felder *Rechner* (IP-Adresse, 127.0.0.1 = derselbe Rechner) und *OSC-Port*; so lässt sich
AVC Studio auch auf einem anderen Rechner im Netz steuern. Ist AVC Studio nicht erreichbar, zeigen die Tasten
„keine Verbindung“.

## Bitfocus Companion
Wer Companion nutzt: Modul „Generic OSC“ mit Ziel-Port 53000 und den QLab-kompatiblen Befehlen
(`/go`, `/panic`, `/cue/<nummer>/start` …) verwenden.

## Entwicklung
- Code: `de.avcstudio.streamdeck.sdPlugin/bin/plugin.js` (Node.js 20, ohne Fremdpakete).
- Bilder neu erzeugen: `python3 streamdeck/make-images.py` (ImageMagick).
- Die CI packt den Ordner als `AVC-Studio.streamDeckPlugin` (ZIP) und legt ihn in Installer, portable Version und Download-Seite.
