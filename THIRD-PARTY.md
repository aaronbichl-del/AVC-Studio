# Verwendete Fremdsoftware

| Komponente | Zweck | Lizenz |
|---|---|---|
| JUCE 9.0.5 (juce.com) | Audio-Treiber, Fenster, OpenGL | AGPLv3 (Open-Source-Variante) |
| Steinberg ASIO SDK (über JUCE eingebunden) | ASIO-Treiberunterstützung | GPLv3 (Open-Source-Variante) |
| FFmpeg 7.1 (ffmpeg.org), LGPL-Build von BtbN | Video- und Audio-Dekodierung | LGPL 2.1 oder neuer; als DLLs mitgeliefert und austauschbar |
| Spout SDK 2.007 (SpoutDX, spout.zeal.co, Lynn Jarvis) | Spout senden und empfangen (Windows) | BSD-2-Clause (`third_party/spout/LICENSE.txt`) |
| nlohmann/json 3.11.3 | Workspace-Dateien | MIT-Lizenz (`third_party/nlohmann/LICENSE.MIT`) |
| Signalsmith Stretch und Signalsmith Linear | Rate mit Tonhöhenerhalt (Time-Stretch) | MIT-Lizenz (`third_party/signalsmith/`) |
| Fira Sans (Mozilla/Carrois) | Schrift der Oberfläche | SIL Open Font License 1.1 (`resources/fonts/FiraSans-OFL.txt`) |
| JetBrains Mono | Schrift für Zeiten und Nummern | SIL Open Font License 1.1 (`resources/fonts/JetBrainsMono-OFL.txt`) |
| QR Code generator library (Project Nayuki) | QR-Code der Fernbedienung | MIT-Lizenz (`third_party/qrcodegen/LICENSE.txt`) |
| doctest | Tests (nicht im Programm enthalten) | MIT-Lizenz (`third_party/doctest/LICENSE.txt`) |

| NDI® (Vizrt NDI AB), nur zur Laufzeit | NDI-Quellen empfangen und senden | Wird nicht mitgeliefert; AVC Studio lädt die NDI-Laufzeit des Nutzers (NDI Tools / Runtime) |
| HAP (Vidvox) | Videoformat | Eigene Umsetzung des offenen Formats (Rahmen lesen, Snappy entpacken); kein Fremdcode |

NDI® is a registered trademark of Vizrt NDI AB.
Eine ausführliche Übersicht mit Pflichten und offenen Punkten steht in docs/LIZENZEN.md.

ASIO ist eine Marke der Steinberg Media Technologies GmbH. QLab ist eine Marke von Figure 53, LLC;
AVC Studio steht in keiner Verbindung dazu.

Der Quellcode von FFmpeg ist unter https://ffmpeg.org bzw. https://github.com/BtbN/FFmpeg-Builds erhältlich.
Die FFmpeg-DLLs im Programmordner können durch eigene, kompatible Builds ersetzt werden.

AVC Studio selbst steht unter der GNU Affero General Public License v3 (siehe LICENSE.md).
