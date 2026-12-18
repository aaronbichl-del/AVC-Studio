# Lizenzübersicht und offene Punkte vor dem Verkauf

Stand: 18.12.2026. Das ist eine technische Bestandsaufnahme, keine Rechtsberatung. Vor dem ersten Verkauf bitte
von einer Anwältin oder einem Anwalt für IT- und Urheberrecht prüfen lassen.

## Grundlage heute

AVC Studio steht unter der GNU Affero General Public License v3 (AGPL-3.0-or-later). Alle Quelldateien tragen die Kennung.
Alle bisherigen Commits stammen aus dieser Arbeit; es gibt keine Fremdautoren, deren Zustimmung für eine andere Lizenz nötig wäre.
Die Rechte liegen damit beim Projektinhaber, der seinen eigenen Code zusätzlich unter anderen Bedingungen vergeben darf.

## Bestandteile

| Komponente | Lizenz | Pflicht beim Weitergeben | Stand |
|---|---|---|---|
| AVC Studio (eigener Code) | AGPL-3.0-or-later | Quellcode anbieten, Lizenztext beilegen | LICENSE.md liegt bei |
| JUCE 9 | AGPLv3 oder kostenpflichtige Lizenz | Unter AGPL: gesamtes Programm als AGPL, Quellcode anbieten. Geschlossenes Programm: JUCE-Lizenz kaufen | Offen: Entscheidung |
| Steinberg ASIO SDK (`JUCE_ASIO=1`) | GPLv3 oder Steinberg-Lizenz | Unter GPL/AGPL erlaubt; geschlossenes Programm braucht Steinbergs Lizenzvertrag | Offen: Entscheidung |
| FFmpeg 7.1 (BtbN, `lgpl-shared`) | LGPL 2.1+ | DLLs getrennt mitliefern (erfüllt), Lizenztext und Hinweis auf Quellcode, Austausch muss möglich bleiben | Hinweis in THIRD-PARTY.md; Build-Skript erzwingt LGPL-Variante |
| Spout (SpoutDX) | BSD-2-Clause | Lizenztext beilegen | im Installer unter Lizenzen |
| nlohmann/json, Signalsmith, QR-Code-Bibliothek | MIT | Lizenztext beilegen | im Installer unter Lizenzen |
| Fira Sans, JetBrains Mono | SIL OFL 1.1 | Lizenztext beilegen, Schrift nicht allein verkaufen | im Installer unter Lizenzen |
| NDI® (Vizrt NDI AB) | NDI-SDK-Lizenz | AVC Studio liefert die NDI-Laufzeit nicht mit, sondern lädt die beim Nutzer installierte; Markenhinweis „NDI® is a registered trademark of Vizrt NDI AB“ im Info-Fenster und in THIRD-PARTY.md | Hinweis eingebaut (Menü Einstellungen → Über AVC Studio) |
| HAP | Format offen, Umsetzung eigen | keine | kein Fremdcode |
| doctest | MIT | nur Tests, nicht im Programm | – |

## Entscheidung, die der Inhaber treffen muss

1. Weg A: AGPL beibehalten und verkaufen. Zulässig; Käufer erhalten Quellcode und dürfen ihn weitergeben. Verkauft werden dann
   Komfort, Installer, Updates, Support und Marke. Keine JUCE- oder ASIO-Lizenz nötig. Risiko: Weitergabe der Kopien.
2. Weg B: Geschlossene Lizenz. Dann JUCE-Lizenz (Stufe nach Umsatz) und ASIO-Lizenz von Steinberg nötig, AGPL-Hinweise entfallen
   für den eigenen Code, FFmpeg-LGPL-Pflichten bleiben. Der eigene Code darf der Inhaber frei neu lizenzieren.
3. Gemischt: AGPL-Ausgabe frei, geschlossene Ausgabe mit gekauften Lizenzen.

## Marke

- Eine einfache Suche nach „AVC Studio“ lieferte keinen Treffer für Show-Control-Software. Das ersetzt keine amtliche Recherche.
- Zu prüfen vor Markenanmeldung: DPMA (Deutschland), EUIPO (EU), USPTO; Klassen 9 und 42. Das Kürzel „AVC“ ist als Videocodec-Bezeichnung
  und in vielen Firmennamen verbreitet, deshalb ist der Wortbestandteil schwach; das Gesamtzeichen und ein eigenes Logo sind sicherer.
- QLab ist eine Marke von Figure 53, LLC. Auf der Website nur sachliche Vergleiche, keine Logos, keine Verwechslungsgefahr.

## Noch offen

- Anwaltliche Prüfung der Lizenzentscheidung und der Marke.
- Installer ist nicht code-signiert (SmartScreen-Warnung).
- Endnutzer-Lizenzvertrag (EULA) und Datenschutzhinweis für die Website erstellen lassen.
- Bei Weg B: Steinberg ASIO-Lizenz und JUCE-Lizenz einholen, THIRD-PARTY.md anpassen.
