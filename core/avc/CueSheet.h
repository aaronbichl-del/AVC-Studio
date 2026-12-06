// AVC Studio – Cue-Liste zum Drucken und Weitergeben: Tabelle als CSV (Excel) und als PDF (A4 quer)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Workspace.h"

#include <string>
#include <vector>

namespace avc
{
// Deutscher Name des Cue-Typs („Audio“, „Fade“, „Gruppe“ …)
std::string cueTypeLabel (CueType t);
// Zeit wie in der Cue-Liste (m:ss.cc, ab einer Stunde h:mm:ss.cc; ∞ für endlos)
std::string formatCueTime (double seconds);

struct CueSheetRow
{
    int depth = 0;           // Einrückung (Kind-Cues in Gruppen)
    bool listHeader = false; // Zeile ist der Name einer Cue-Liste
    std::vector<std::string> cells; // Nr., Name, Typ, Ziel/Datei, Pre-Wait, Dauer, Post-Wait, Fortsetzen, Notizen
};
const std::vector<std::string>& cueSheetColumns ();
std::vector<CueSheetRow> cueSheetRows (const Workspace& w);

// CSV (UTF-8 mit BOM, Semikolon) – öffnet direkt in Excel
std::string cueSheetCsv (const Workspace& w);
// PDF: Titel, Datum, Seitenzahlen, Tabelle mit Linien; Umlaute über WinAnsi
std::string cueSheetPdf (const Workspace& w, const std::string& title, const std::string& subtitle);

// Kleiner PDF-Erzeuger für Text und Linien (Standardschrift Helvetica, A4 quer) – auch für andere Berichte
class SimplePdf
{
public:
    static constexpr double kWidth = 841.89, kHeight = 595.28; // A4 quer in Punkt
    void newPage ();
    void text (double x, double y, const std::string& utf8, double size, bool bold = false, double grey = 0.0);
    void line (double x1, double y1, double x2, double y2, double width = 0.5, double grey = 0.6);
    void rect (double x, double y, double w, double h, double grey); // gefülltes Rechteck
    // Textbreite in Punkt (Helvetica-Metrik), für Kürzen und Umbrechen
    static double textWidth (const std::string& utf8, double size, bool bold = false);
    // Text auf maximale Breite kürzen („…“)
    static std::string fit (const std::string& utf8, double maxWidth, double size, bool bold = false);
    std::string finish (); // fertige PDF-Datei
    int pageCount () const { return (int) pages.size(); }

private:
    std::vector<std::string> pages; // Inhalts-Ströme
};
} // namespace avc
