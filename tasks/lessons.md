# Lektionen

## doctest findet eigene `toString`-Funktionen per ADL (0.1)
- Fehler: Freie Funktionen `toString (Enum)` im Namensraum `avc` lieferten `const char*`; doctest rief sie beim Ausgeben
  von Vergleichen auf und scheiterte beim Verketten.
- Regel: Umwandlungsfunktionen für Enums heißen `enumName`/`parseEnum`, nie `toString`.

## Ende einer Gruppe = Ende des letzten Kindes, nicht der Takt, in dem es bemerkt wurde (0.1)
- Fehler: Auto-Follow nach einer Gruppe startete erst beim nächsten Engine-Takt (bis zu 0,5 s zu spät im Test).
- Regel: Endzeiten immer aus den gemeldeten Zeitpunkten ableiten (childEnd), nie aus „jetzt“.

## Umlaute in JUCE-Strings (übernommen aus Klangwerk)
- `juce::String ("ä")` liest ASCII → Assertion und falsche Zeichen. Immer `tr()`/`fromUTF8` verwenden;
  nach jeder Oberflächenänderung die App unter Xvfb starten und auf „Assertion failure in juce_String.cpp“ prüfen.

## Farbschema: Dunkelgrau und Orange (0.2)
- Wunsch des Nutzers: Oberfläche in Dunkelgrau mit Orange als Akzent (kein Blau). GO-Knopf, Auswahl, Schalter und Reiter orange;
  Signalfarben nur für Zustände (Pre-Wait gelb, Pause blau, Panik/Fehler rot, Pegelanzeige grün–gelb–rot).
- Regel: Neue Oberflächenteile nur mit Farben aus `colours::` in Theme.h gestalten; vor dem Zeigen per Bildschirmfoto prüfen.

## MSVC: keine Lambdas in Lambdas in Lambdas (0.3)
- Fehler: `std::find_if` mit Lambda innerhalb eines `write (…, [](Cue&){ … })`-Lambdas, das selbst in einem Lambda steht,
  baute unter GCC, aber MSVC brach mit C2440 ab – die CI war drei Commits lang rot, ohne dass es auffiel.
- Regel: Tief verschachtelte Lambdas durch einfache Schleifen ersetzen; nach jedem Push den CI-Lauf prüfen, nicht erst am Ende.

## switch: neuen case nie zwischen zusammengefasste cases setzen (0.3)
- Fehler: `case CueType::MidiFile:` landete zwischen `case Video:` und `case Camera:` – Video-Cues wurden als MIDI-Datei gespeichert.
- Regel: Vor dem Einfügen eines case den Block davor und danach lesen; der JSON-Rundlauf-Test hat es gefunden.

- FFmpegs PNG-Decoder nicht mit einem Kontext für mehrere unabhängige PNG-Bilder benutzen: Die Farbwerte driften von Bild zu Bild. Je Bild einen frischen Kontext öffnen und Tests mit sich ändernden Inhalten schreiben, nicht nur mit Standbildern.
- Chrome kopflos: `--default-background-color` schließt die Startseite; Screencast/Bildschirmfoto erst nach `Page.loadEventFired`; Bildschirmfotos sind vormultipliziert.
- Tests mit externen Programmen (Edge/Chrome) brauchen auf CI-Rechnern großzügige Startzeiten (Erststart eines frischen Profils > 10 s); Dateien, die ein anderer Prozess schreibt, erst bei vollständigem Inhalt lesen.
- Startbildschirm: Blockierende Arbeit auf dem Nachrichten-Thread nie während einer laufenden Animation starten. Erst die Einblendung abspielen, dann laden und die Animationsuhr um die Ladezeit anhalten, damit nichts springt.
- Kindprozesse (Chrome/Edge) über ihre eigene Schnittstelle beenden (Browser.close), nicht nur den Startprozess abschießen – sonst bleiben Unterprozesse und gesperrte Temp-Ordner zurück. Nach Tests prüfen, ob Temp-Ordner und Prozesse verschwunden sind.
- Oberflächen-Abläufe unter Xvfb lassen sich mit XTest per ctypes klicken (/tmp/xclick/xclick.py); Tastatur braucht ohne Fenstermanager XSetInputFocus.
- Unter Windows: Vor `#include <windows.h>` immer `NOMINMAX` setzen (und `(std::min)` schreiben), sonst bricht `std::min/std::max` – unter Linux fällt das nicht auf. Windows-spezifischen Code nach dem Push immer am CI-Ergebnis prüfen.
- JUCE-Tooltips erscheinen nur, wenn irgendwo ein `juce::TooltipWindow` existiert. Nach dem Setzen von Tooltips immer per Bildschirmfoto mit Maus-Verweilen prüfen. Eigene `drawTooltip` braucht eine passende `getTooltipBounds`, sonst wird mehrzeiliger Text abgeschnitten.
- Ersetzen per Python-Slice (`s[s.index(A):s.index(B)]`): B muss *nach* A gesucht werden (`s.index(B, i)`), sonst ist der Slice leer und `replace('', …)` setzt den Text an den Dateianfang. Nach jeder Ersetzung `git diff --stat` ansehen.
- Zusatz-Plugins (Stream Deck usw.) nicht per „Datei öffnen“ aus dem Setup installieren – das hängt von Dateizuordnungen ab. Dateien direkt in den Plugin-Ordner der Zielsoftware kopieren und die Software neu starten.
- Eingabefelder nie im eigenen Rückruf löschen: `controller.edit` meldet synchron, die Liste baut neu auf und löschte das
  TextEditor-Objekt, dessen `onReturnKey` gerade lief (Absturz). Regel: Felder „zurückziehen“ (ausblenden, asynchron freigeben),
  Neuaufbau des Inspectors auf Änderungsmeldungen hin nur asynchron.
- JUCE-Viewports, Knöpfe und Klappmenüs nehmen standardmäßig den Tastaturfokus und schlucken Pfeiltasten/Leertaste.
  Regel: Im Hauptfenster haben nur Textfelder Fokus; ein globaler Mauszuhörer gibt ihn sonst an die Liste zurück.
  JUCE meldet `onFocusLost` verzögert – offene Eingaben vor einem Neuaufbau selbst übernehmen.
- Standbilder: Bei FFmpegs Bild-Demuxer nie vor dem ersten Lesen suchen (`av_seek_frame` springt hinter das einzige Bild).
  Neue Medienarten immer mit einem echten Ende-zu-Ende-Test (Probe → Dekoder → Engine liefert Bild) absichern.
- Shader-Quelltext nur ASCII (auch Kommentare): JUCE-Assertion, manche Treiber lehnen sonst den Shader ab.
- Hintergrund-Threads, die Dateien dekodieren, fangen alle Ausnahmen (bad_alloc!) – sonst beendet Windows das Programm.
- Begriffe: Der Nutzer will „Loop“, nicht „Schleife“ (Knopf, Menü, Rückgängig-Texte). Fachbegriffe aus QLab englisch lassen, wenn sie im Theater so üblich sind.
- Browser-Quellen-Test auf CI: Edge startet dort manchmal zu langsam. Auf CI (Umgebungsvariable CI) einmal neu versuchen, dann mit Hinweis überspringen; lokal bleibt es ein Fehler.
- Absturzbericht: Im Absturz nichts Neues anfordern, was vom Absturz beschädigt sein kann – Zustand und letzte Meldungen vorab in feste Puffer kopieren
  und nur noch schreiben. Prüfen immer mit absichtlichen Abstürzen (`AVC_TEST_CRASH`), nicht nur durch Lesen des Codes.
- Eigene Prüfhilfen (Umgebungsvariablen) brauchen immer einen Ausschalter, damit Prüfläufe keine Sitzungsmarker/Dialoge des echten Betriebs auslösen (`AVC_NO_RECOVERY`).
- XTest-Helfer: Befehle heißen `click:x,y`, `key:space`, `combo:Control_L+k` (mit Doppelpunkt) – ohne Doppelpunkt passiert nichts, ohne Fehlermeldung.

## Pultmodell vor dem Planen erfragen (12.12.2026)
- Fehler: Show-Verbindung für die GLD-80 geplant, gebraucht wird die Avantis.
- Regel: Bei Arbeiten für bestimmte Hardware das Modell nicht aus früheren Projekten ableiten, sondern bestätigen lassen.

## Wiedergabezeiten nicht statisch ausrechnen (12.12.2026)
- Fehler (in der Durchsicht gefunden): Cue-Marker-Zeiten aus Start/Slices berechnet; Loop-Überblendung, Devamp und Sprünge fehlten.
- Regel: Alles, was an der Dateiposition hängt, über `PlaybackProgram` verfolgen – dieselbe Logik wie die Ton-Engine.
- Regel: `Inspector::write` wirkt auf alle markierten Cues – Werte je Cue im Lambda berechnen, nie vom primären Cue kopieren.
- Nie im Prädikat von `remove_if`/`erase_if` dieselbe Liste durchsuchen (verschobene `unique_ptr` sind leer); erst bestimmen, dann entfernen. Dauertest mit Netzbefehlen vor größeren Lieferungen.

## Fremde Eingaben immer fangen (13.12.2026)
- Fehler (durch Zufallstest gefunden): nlohmann::json wirft `type_error` bei falsch typisierten Feldern, `std::stol` wirft bei großen Zahlen – beides ließ Dateien und Befehle abstürzen.
- Regel: Jede Stelle, die Dateien, Netzwerk oder Zwischenablage einliest, hat ein `try/catch` und lässt den bisherigen Zustand unverändert; erst am Ende zuweisen.
- Regel: Vor Auslieferung `tests/FuzzCore.cpp` laufen lassen (`/tmp/fuzzcore 100000 <Startwert> <Ordner mit .avcs>`).
- Regel: Positionen aus einer umgewandelten Kopie (`toLowerCase`) nie im Original verwenden – bei UTF-8 ändert sich die Länge.

## Protokolltabellen: Hexwerte nicht „umrechnen“ (14.12.2026)
- Fehler beinahe: Softkey-Noten stehen im SQ-Protokoll schon in Hex („30“ = 0x30); eine Zwischenantwort rechnete sie fälschlich als Dezimal um (0x1E). Die Beispielzeile des Dokuments (`94 36 7F` = Softkey 7) deckte es auf.
- Regel: Neue Pult-Befehle nur bauen, wenn das Protokolldokument sie zeigt; Tabellenformeln an mindestens einem Beispiel des Dokuments gegenprüfen und das im Test festhalten.

## Pulte mit anderen Übertragungsarten
- Bevor ein Test „Verbindung“ meldet: UDP-Pulte (M32, DM7) dürfen nicht per TCP geprüft werden. Die Übertragungsart hängt am Pultstyp, nicht nur am Häkchen „Pult“.
- Zahlen aus Protokoll-Dokumenten (Ports, Befehlspfade) nur als belegt einbauen, wenn eine Quelle sie nennt; sonst im Text als ungeprüft kennzeichnen.
