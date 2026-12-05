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
