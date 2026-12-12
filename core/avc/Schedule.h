// AVC Studio – Spielplan: Showstart zu festen Uhrzeiten an frei gewählten Tagen, in Wochen oder ganzjährig
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace avc
{
// Kalendertag als Zahl JJJJMMTT (z. B. 20261224); 0 = kein Tag
using DayKey = int;

DayKey makeDay (int year, int month, int day);
int dayYear (DayKey d);
int dayMonth (DayKey d);
int dayOfMonth (DayKey d);
bool isValidDay (DayKey d);
int daysInMonth (int year, int month);
int weekdayOf (DayKey d);             // 0 = Montag … 6 = Sonntag
DayKey addDays (DayKey d, int delta);
int isoWeek (DayKey d);               // Kalenderwoche nach ISO 8601
DayKey mondayOf (DayKey d);           // Montag derselben Woche

struct ScheduleEntry
{
    enum class Rule
    {
        Dates,  // nur die ausgewählten Tage (einzeln oder ganze Wochen)
        Weekly  // regelmäßig an Wochentagen im Zeitraum (ohne Grenzen = ganzjährig, jedes Jahr)
    };

    std::string id;              // feste Kennung
    std::string name;            // z. B. „Abendvorstellung“
    bool enabled = true;
    double time = 19.5 * 3600.0; // Sekunden ab Mitternacht (Ortszeit)
    Rule rule = Rule::Dates;
    std::set<DayKey> dates;      // Rule::Dates
    int weekdays = 0x7f;         // Rule::Weekly: Bit 0 = Montag … Bit 6 = Sonntag
    DayKey from = 0, to = 0;     // Rule::Weekly: Zeitraum (0 = offen)
    std::set<DayKey> exceptions; // Rule::Weekly: ausgenommene Tage (z. B. Feiertage)
    std::string cue;             // leer = GO in der ersten Cue-Liste; sonst diesen Cue starten
    std::string macro;           // Macro für alle Tage (leer = keins)
    std::map<DayKey, std::string> dayMacros; // abweichendes Macro an einzelnen Tagen ("" = an diesem Tag keins)

    // Macro für diesen Tag (leer = keins)
    std::string macroFor (DayKey day) const;

    // Findet an diesem Tag ein Start statt?
    bool activeOn (DayKey day) const;
    // Liegt der Start zwischen prev (ausschließlich) und now (einschließlich)? Zeiten in Sekunden ab Mitternacht.
    // prev > now bedeutet: Mitternacht wurde überschritten, prev gehört zum Vortag.
    bool due (DayKey today, double prevSeconds, double nowSeconds) const;
    // Wie due(), liefert aber den Tag, zu dem der Start gehört (nach Mitternacht kann das der Vortag sein)
    std::optional<DayKey> dueDay (DayKey today, double prevSeconds, double nowSeconds) const;
    // Sekunden bis zum nächsten Start, wenn er innerhalb von withinSeconds (höchstens 24 h) liegt; startDay = Tag des Starts
    std::optional<double> secondsUntil (DayKey today, double nowSeconds, double withinSeconds, DayKey* startDay = nullptr) const;
    // Nächster Start ab (day, seconds) einschließlich, höchstens maxDays Tage voraus
    std::optional<DayKey> nextDay (DayKey day, double seconds, int maxDays = 800) const;
    // Kurzbeschreibung, z. B. „12 Termine“ oder „Mo–Fr, ganzjährig“
    std::string summary () const;
};

std::string formatDay (DayKey d);           // „TT.MM.JJJJ“
DayKey parseDay (const std::string& text);  // „TT.MM.JJJJ“ oder „TT.MM.JJ“; 0 bei Fehler
std::string weekdayShort (int weekday);     // „Mo“ … „So“
} // namespace avc
