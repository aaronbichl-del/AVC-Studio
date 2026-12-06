// AVC Studio – Cue-Liste als CSV und PDF
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CueSheet.h"

#include <cmath>
#include <cstdio>
#include <sstream>

namespace avc
{
// ===================================================================== Texte

std::string cueTypeLabel (CueType t)
{
    switch (t)
    {
        case CueType::Audio: return "Audio";
        case CueType::Video: return "Video";
        case CueType::Text: return "Text";
        case CueType::Fade: return "Fade";
        case CueType::Group: return "Gruppe";
        case CueType::CueList: return "Cue-Liste";
        case CueType::CueCart: return "Cart";
        case CueType::Start: return "Start";
        case CueType::Stop: return "Stopp";
        case CueType::Pause: return "Pause";
        case CueType::Load: return "Laden";
        case CueType::Reset: return "Zurücksetzen";
        case CueType::GoTo: return "Gehe zu";
        case CueType::Target: return "Ziel";
        case CueType::Arm: return "Aktivieren";
        case CueType::Disarm: return "Deaktivieren";
        case CueType::Devamp: return "Devamp";
        case CueType::Wait: return "Warten";
        case CueType::Memo: return "Memo";
        case CueType::Mic: return "Mikrofon";
        case CueType::Light: return "Licht";
        case CueType::Network: return "Netzwerk";
        case CueType::Midi: return "MIDI";
        case CueType::Timecode: return "Timecode";
        case CueType::Script: return "Script";
        case CueType::Camera: return "Kamera";
        case CueType::MidiFile: return "MIDI-Datei";
    }
    return "Cue";
}

std::string formatCueTime (double seconds)
{
    if (! std::isfinite (seconds)) return "endlos";
    const bool neg = seconds < 0.0;
    seconds = std::abs (seconds);
    const int total = (int) std::floor (seconds);
    const int cs = std::min (99, (int) std::floor ((seconds - total) * 100.0 + 1e-6));
    const int h = total / 3600, m = (total / 60) % 60, s = total % 60;
    char buf[32];
    if (h > 0) std::snprintf (buf, sizeof buf, "%s%d:%02d:%02d,%02d", neg ? "-" : "", h, m, s, cs);
    else std::snprintf (buf, sizeof buf, "%s%d:%02d,%02d", neg ? "-" : "", m, s, cs);
    return buf;
}

const std::vector<std::string>& cueSheetColumns ()
{
    static const std::vector<std::string> cols { "Nr.", "Name", "Typ", "Ziel / Datei", "Pre-Wait", "Dauer", "Post-Wait", "Fortsetzen", "Notizen" };
    return cols;
}

namespace
{
std::string baseName (const std::string& path)
{
    const auto p = path.find_last_of ("/\\");
    return p == std::string::npos ? path : path.substr (p + 1);
}

std::string targetText (const Workspace& w, const Cue& c)
{
    switch (c.type)
    {
        case CueType::Audio: return baseName (c.audio.file);
        case CueType::Video: return baseName (c.video.file);
        case CueType::MidiFile: return baseName (c.midiFile.file);
        case CueType::Camera: return c.camera.device;
        default: break;
    }
    if (needsCueTarget (c.type) && ! c.target.empty())
    {
        if (const Cue* t = w.find (c.target)) return (t->number.empty() ? "" : t->number + "  ") + t->displayName();
        return "(fehlt)";
    }
    return {};
}

void walk (const Workspace& w, const Cue& c, int depth, std::vector<CueSheetRow>& out)
{
    CueSheetRow r;
    r.depth = depth;
    const double dur = c.actionDuration();
    const bool showDur = dur > 0.0 || ! std::isfinite (dur);
    r.cells = { c.number, c.displayName() + (c.armed ? "" : " (deaktiviert)"), cueTypeLabel (c.type), targetText (w, c),
                c.preWait > 0.0 ? formatCueTime (c.preWait) : "", showDur ? formatCueTime (dur) : "",
                c.continueMode == ContinueMode::AutoContinue && c.postWait > 0.0 ? formatCueTime (c.postWait) : "",
                c.continueMode == ContinueMode::AutoContinue ? "Auto-Continue" : c.continueMode == ContinueMode::AutoFollow ? "Auto-Follow" : "",
                c.notes };
    out.push_back (std::move (r));
    if (c.type == CueType::Group)
        for (auto& ch : c.children) walk (w, *ch, depth + 1, out);
}

std::string csvCell (const std::string& s)
{
    if (s.find_first_of (";\"\n\r") == std::string::npos) return s;
    std::string o = "\"";
    for (char ch : s) { if (ch == '"') o += '"'; o += ch == '\n' || ch == '\r' ? ' ' : ch; }
    return o + "\"";
}
} // namespace

std::vector<CueSheetRow> cueSheetRows (const Workspace& w)
{
    std::vector<CueSheetRow> out;
    for (auto& l : w.lists)
    {
        CueSheetRow h;
        h.listHeader = true;
        h.cells = { "", l->displayName() + (l->type == CueType::CueCart ? " (Cart)" : ""), "", "", "", "", "", "", "" };
        out.push_back (std::move (h));
        for (auto& c : l->children) walk (w, *c, 0, out);
    }
    return out;
}

std::string cueSheetCsv (const Workspace& w)
{
    std::string out = "\xef\xbb\xbf";
    const auto& cols = cueSheetColumns();
    out += "Liste";
    for (auto& c : cols) out += ";" + csvCell (c);
    out += "\r\n";
    std::string list;
    for (auto& r : cueSheetRows (w))
    {
        if (r.listHeader) { list = r.cells[1]; continue; }
        out += csvCell (list);
        for (size_t i = 0; i < r.cells.size(); ++i)
            out += ";" + csvCell (i == 1 ? std::string ((size_t) r.depth * 2, ' ') + r.cells[i] : r.cells[i]);
        out += "\r\n";
    }
    return out;
}

// ===================================================================== PDF

namespace
{
// Helvetica / Helvetica-Bold, Breiten in 1/1000 em für ASCII 32–126 (Adobe-Standardmetrik)
const short kHelv[95] = { 278,278,355,556,556,889,667,191,333,333,389,584,278,333,278,278,556,556,556,556,556,556,556,556,556,556,
    278,278,584,584,584,556,1015,667,667,722,722,667,611,778,722,278,500,667,556,833,722,778,667,778,722,667,611,722,667,944,667,
    667,611,278,278,278,469,556,333,556,556,500,556,556,278,556,556,222,222,500,222,833,556,556,556,556,333,500,278,556,500,722,
    500,500,500,334,260,334,584 };
const short kHelvBold[95] = { 278,333,474,556,556,889,722,238,333,333,389,584,278,333,278,278,556,556,556,556,556,556,556,556,556,556,
    333,333,584,584,584,611,975,722,722,722,722,667,611,778,722,278,556,722,611,833,722,778,667,778,722,667,611,722,667,944,667,
    667,611,333,278,333,584,556,333,556,611,556,611,556,333,611,611,278,278,556,278,889,611,611,611,611,389,556,333,611,556,778,
    556,556,500,389,280,389,584 };

// UTF-8 → WinAnsi (Windows-1252); nicht darstellbare Zeichen werden „?“
std::string toWinAnsi (const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size();)
    {
        unsigned char c = (unsigned char) s[i];
        unsigned cp = 0;
        int n = 1;
        if (c < 0x80) cp = c;
        else if ((c >> 5) == 6 && i + 1 < s.size()) { cp = ((c & 0x1fu) << 6) | (s[i + 1] & 0x3fu); n = 2; }
        else if ((c >> 4) == 14 && i + 2 < s.size()) { cp = ((c & 0x0fu) << 12) | ((s[i + 1] & 0x3fu) << 6) | (s[i + 2] & 0x3fu); n = 3; }
        else if ((c >> 3) == 30 && i + 3 < s.size()) { cp = 0xFFFD; n = 4; }
        else cp = '?';
        i += (size_t) n;
        if (cp == '\t' || cp == '\n' || cp == '\r') cp = ' ';
        if (cp >= 0x20 && cp < 0x7f) out += (char) cp;
        else if (cp >= 0xa0 && cp <= 0xff) out += (char) cp;
        else
        {
            switch (cp)
            {
                case 0x20ac: out += '\x80'; break; case 0x201e: out += '\x84'; break; case 0x2026: out += '\x85'; break;
                case 0x2018: out += '\x91'; break; case 0x2019: out += '\x92'; break; case 0x201c: out += '\x93'; break;
                case 0x201d: out += '\x94'; break; case 0x2022: out += '\x95'; break; case 0x2013: out += '\x96'; break;
                case 0x2014: out += '\x97'; break; case 0x2212: out += '-'; break; case 0x221e: out += "unendl."; break;
                case 0x2192: out += "->"; break;
                default: out += '?';
            }
        }
    }
    return out;
}

int charWidth (unsigned char c, bool bold)
{
    const short* t = bold ? kHelvBold : kHelv;
    auto ascii = [&] (char a) { return (int) t[a - 32]; };
    if (c >= 32 && c < 127) return t[c - 32];
    switch (c)
    {
        case 0x80: return 556; case 0x84: case 0x93: case 0x94: return bold ? 500 : 333; case 0x85: return 1000;
        case 0x91: case 0x92: return bold ? 278 : 222; case 0x95: return 350; case 0x96: return 556; case 0x97: return 1000;
        case 0xb0: return 400; case 0xd7: case 0xf7: return 584; case 0xdf: return 611; case 0xc6: return 1000; case 0xe6: return 889;
        default: break;
    }
    // Buchstaben mit Akzent wie ihr Grundbuchstabe
    static const char* upper = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs"; // 0xC0 … 0xDF
    static const char* lower = "aaaaaaaceeeeiiiidnooooo/ouuuuypy"; // 0xE0 … 0xFF
    if (c >= 0xc0 && c <= 0xdf) return ascii (upper[c - 0xc0]);
    if (c >= 0xe0) return ascii (lower[c - 0xe0]);
    return 556;
}

std::string pdfString (const std::string& winAnsi)
{
    std::string o = "(";
    for (unsigned char c : winAnsi)
    {
        if (c == '(' || c == ')' || c == '\\') { o += '\\'; o += (char) c; }
        else if (c < 32 || c > 126) { char b[8]; std::snprintf (b, sizeof b, "\\%03o", c); o += b; }
        else o += (char) c;
    }
    return o + ")";
}

std::string num (double v)
{
    char b[32];
    std::snprintf (b, sizeof b, "%.2f", v);
    return b;
}
} // namespace

void SimplePdf::newPage () { pages.emplace_back(); }

void SimplePdf::text (double x, double y, const std::string& utf8, double size, bool bold, double grey)
{
    if (pages.empty()) newPage();
    pages.back() += num (grey) + " g BT /" + std::string (bold ? "F2 " : "F1 ") + num (size) + " Tf " + num (x) + " " + num (kHeight - y)
                    + " Td " + pdfString (toWinAnsi (utf8)) + " Tj ET\n";
}

void SimplePdf::line (double x1, double y1, double x2, double y2, double width, double grey)
{
    if (pages.empty()) newPage();
    pages.back() += num (grey) + " G " + num (width) + " w " + num (x1) + " " + num (kHeight - y1) + " m " + num (x2) + " "
                    + num (kHeight - y2) + " l S\n";
}

void SimplePdf::rect (double x, double y, double w, double h, double grey)
{
    if (pages.empty()) newPage();
    pages.back() += num (grey) + " g " + num (x) + " " + num (kHeight - y - h) + " " + num (w) + " " + num (h) + " re f\n";
}

double SimplePdf::textWidth (const std::string& utf8, double size, bool bold)
{
    double w = 0.0;
    for (unsigned char c : toWinAnsi (utf8)) w += charWidth (c, bold);
    return w * size / 1000.0;
}

std::string SimplePdf::fit (const std::string& utf8, double maxWidth, double size, bool bold)
{
    if (textWidth (utf8, size, bold) <= maxWidth) return utf8;
    // nach ganzen UTF-8-Zeichen kürzen
    std::string s = utf8;
    while (! s.empty())
    {
        do s.pop_back(); while (! s.empty() && ((unsigned char) s.back() & 0xc0) == 0x80);
        if (! s.empty() && ((unsigned char) s.back() & 0xc0) == 0xc0) s.pop_back();
        if (textWidth (s + "\xe2\x80\xa6", size, bold) <= maxWidth) return s + "\xe2\x80\xa6";
    }
    return {};
}

std::string SimplePdf::finish ()
{
    if (pages.empty()) newPage();
    const int n = (int) pages.size();
    // Objekte: 1 Katalog, 2 Seitenbaum, 3/4 Schriften, dann je Seite: Seite + Inhalt
    std::vector<std::string> objs;
    std::string kids;
    for (int i = 0; i < n; ++i) kids += std::to_string (5 + i * 2) + " 0 R ";
    objs.push_back ("<< /Type /Catalog /Pages 2 0 R >>");
    objs.push_back ("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string (n) + " >>");
    objs.push_back ("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
    objs.push_back ("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
    for (int i = 0; i < n; ++i)
    {
        std::string content = pages[(size_t) i];
        // Platzhalter für die Seitenzahl
        for (size_t p; (p = content.find ("{{SEITEN}}")) != std::string::npos;) content.replace (p, 10, std::to_string (n));
        objs.push_back ("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + num (kWidth) + " " + num (kHeight) + "] /Resources << /Font << /F1 3 0 R /F2 4 0 R >> >> /Contents "
                        + std::to_string (6 + i * 2) + " 0 R >>");
        objs.push_back ("<< /Length " + std::to_string (content.size()) + " >>\nstream\n" + content + "endstream");
    }
    std::string out = "%PDF-1.4\n%\xe2\xe3\xcf\xd3\n";
    std::vector<size_t> offsets;
    for (size_t i = 0; i < objs.size(); ++i)
    {
        offsets.push_back (out.size());
        out += std::to_string (i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n";
    }
    const auto xref = out.size();
    out += "xref\n0 " + std::to_string (objs.size() + 1) + "\n0000000000 65535 f \n";
    for (auto o : offsets) { char b[24]; std::snprintf (b, sizeof b, "%010zu 00000 n \n", o); out += b; }
    out += "trailer\n<< /Size " + std::to_string (objs.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + std::to_string (xref) + "\n%%EOF\n";
    return out;
}

std::string cueSheetPdf (const Workspace& w, const std::string& title, const std::string& subtitle)
{
    SimplePdf pdf;
    const double left = 36.0, right = SimplePdf::kWidth - 36.0, top = 36.0, bottom = SimplePdf::kHeight - 36.0;
    const double size = 8.5, lineH = 10.5;
    const double widths[] = { 40, 160, 58, 128, 48, 54, 48, 66, 0 };
    double xs[10];
    xs[0] = left;
    for (int i = 0; i < 9; ++i) xs[i + 1] = xs[i] + (widths[i] > 0 ? widths[i] : right - xs[i]);
    const auto& cols = cueSheetColumns();
    double y = 0.0;
    int page = 0;

    // Zellen umbrechen (höchstens 4 Zeilen, danach gekürzt)
    auto wrap = [] (const std::string& text, double maxW, double sz, bool bold)
    {
        std::vector<std::string> lines;
        std::string cur;
        std::istringstream in (text);
        std::string word;
        while (in >> word)
        {
            const auto cand = cur.empty() ? word : cur + " " + word;
            if (SimplePdf::textWidth (cand, sz, bold) <= maxW || cur.empty()) cur = cand;
            else { lines.push_back (cur); cur = word; }
        }
        if (! cur.empty()) lines.push_back (cur);
        if (lines.size() > 4) { lines.resize (4); lines[3] += " …"; }
        for (auto& l : lines) l = SimplePdf::fit (l, maxW, sz, bold);
        return lines;
    };
    auto header = [&]
    {
        pdf.newPage();
        ++page;
        pdf.text (left, top + 14, title, 15, true);
        pdf.text (left, top + 30, subtitle, 9, false, 0.35);
        const std::string pageText = "Seite " + std::to_string (page) + " von {{SEITEN}}"; // Gesamtzahl setzt finish() ein
        pdf.text (right - SimplePdf::textWidth ("Seite 99 von 99", 8.5), bottom + 14, pageText, 8.5, false, 0.35);
        y = top + 44;
        pdf.rect (left, y, right - left, 16, 0.88);
        for (int i = 0; i < 9; ++i)
        {
            const bool time = i >= 4 && i <= 6;
            pdf.text (time ? xs[i + 1] - 4 - SimplePdf::textWidth (cols[(size_t) i], size, true) : xs[i] + 3, y + 11.5, cols[(size_t) i], size, true);
        }
        y += 16;
    };
    header();
    for (auto& r : cueSheetRows (w))
    {
        if (r.listHeader)
        {
            if (y + 40 > bottom) header();
            y += 6;
            pdf.text (left, y + 12, r.cells[1], 11, true);
            y += 18;
            pdf.line (left, y, right, y, 0.8, 0.2);
            continue;
        }
        std::vector<std::vector<std::string>> cells;
        size_t lines = 1;
        for (int i = 0; i < 9; ++i)
        {
            const double indent = i == 1 ? r.depth * 10.0 : 0.0;
            cells.push_back (wrap (r.cells[(size_t) i], xs[i + 1] - xs[i] - 6 - indent, size, i == 0));
            lines = std::max (lines, cells.back().size());
        }
        const double h = (double) lines * lineH + 5.0;
        if (y + h > bottom) header();
        for (int i = 0; i < 9; ++i)
        {
            const double indent = i == 1 ? r.depth * 10.0 : 0.0;
            const bool time = i >= 4 && i <= 6; // Zeiten rechtsbündig
            for (size_t k = 0; k < cells[(size_t) i].size(); ++k)
            {
                const auto& t = cells[(size_t) i][k];
                const double x = time ? xs[i + 1] - 4 - SimplePdf::textWidth (t, size) : xs[i] + 3 + indent;
                pdf.text (x, y + 10 + (double) k * lineH, t, size, i == 0, i == 8 ? 0.3 : 0.0);
            }
        }
        y += h;
        pdf.line (left, y, right, y, 0.4, 0.75);
    }
    return pdf.finish();
}
} // namespace avc
