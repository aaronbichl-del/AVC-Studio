// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Schedule.h"

#include <algorithm>
#include <cstdio>

namespace avc
{
namespace
{
// Tage seit 1970-01-01 (proleptischer gregorianischer Kalender, nach H. Hinnant)
long daysFromCivil (int y, int m, int d)
{
    y -= m <= 2;
    const long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned) (y - era * 400);
    const unsigned doy = (unsigned) ((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long) doe - 719468;
}

DayKey civilFromDays (long z)
{
    z += 719468;
    const long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned) (z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long y = (long) yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    return makeDay ((int) (y + (m <= 2)), (int) m, (int) d);
}

long serial (DayKey d) { return daysFromCivil (dayYear (d), dayMonth (d), dayOfMonth (d)); }
} // namespace

DayKey makeDay (int year, int month, int day) { return year * 10000 + month * 100 + day; }
int dayYear (DayKey d) { return d / 10000; }
int dayMonth (DayKey d) { return d / 100 % 100; }
int dayOfMonth (DayKey d) { return d % 100; }

int daysInMonth (int year, int month)
{
    static const int len[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month < 1 || month > 12) return 0;
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return month == 2 && leap ? 29 : len[month - 1];
}

bool isValidDay (DayKey d)
{
    const int y = dayYear (d), m = dayMonth (d), t = dayOfMonth (d);
    return y >= 1900 && y <= 9999 && m >= 1 && m <= 12 && t >= 1 && t <= daysInMonth (y, m);
}

int weekdayOf (DayKey d)
{
    const long s = serial (d); // 1970-01-01 war ein Donnerstag (3)
    return (int) (((s % 7) + 7 + 3) % 7);
}

DayKey addDays (DayKey d, int delta) { return civilFromDays (serial (d) + delta); }

DayKey mondayOf (DayKey d) { return addDays (d, -weekdayOf (d)); }

int isoWeek (DayKey d)
{
    // Donnerstag derselben Woche bestimmt das Jahr der Kalenderwoche
    const DayKey thursday = addDays (d, 3 - weekdayOf (d));
    const DayKey jan1 = makeDay (dayYear (thursday), 1, 1);
    return (int) ((serial (thursday) - serial (jan1)) / 7) + 1;
}

bool ScheduleEntry::activeOn (DayKey day) const
{
    if (! enabled || ! isValidDay (day)) return false;
    if (rule == Rule::Dates)
        return dates.count (day) > 0;
    if (from != 0 && day < from) return false;
    if (to != 0 && day > to) return false;
    if (exceptions.count (day) > 0) return false;
    return ((weekdays >> weekdayOf (day)) & 1) != 0;
}

std::string ScheduleEntry::macroFor (DayKey day) const
{
    auto it = dayMacros.find (day);
    return it != dayMacros.end() ? it->second : macro;
}

std::optional<DayKey> ScheduleEntry::dueDay (DayKey today, double prev, double now) const
{
    if (! enabled) return std::nullopt;
    if (now < prev) // Mitternacht überschritten: Rest des Vortags und Beginn von heute prüfen
    {
        if (time > prev && activeOn (addDays (today, -1))) return addDays (today, -1);
        if (time <= now && activeOn (today)) return today;
        return std::nullopt;
    }
    if (time > prev && time <= now && activeOn (today)) return today;
    return std::nullopt;
}

bool ScheduleEntry::due (DayKey today, double prev, double now) const
{
    return dueDay (today, prev, now).has_value();
}

std::optional<double> ScheduleEntry::secondsUntil (DayKey today, double nowSeconds, double within, DayKey* startDay) const
{
    if (! enabled || ! isValidDay (today)) return std::nullopt;
    for (int offset = 0; offset <= 1; ++offset)
    {
        const DayKey day = addDays (today, offset);
        const double delta = offset * 86400.0 + time - nowSeconds;
        if (delta > 0.0 && delta <= within && activeOn (day))
        {
            if (startDay != nullptr) *startDay = day;
            return delta;
        }
    }
    return std::nullopt;
}

std::optional<DayKey> ScheduleEntry::nextDay (DayKey day, double seconds, int maxDays) const
{
    if (! enabled || ! isValidDay (day)) return std::nullopt;
    if (rule == Rule::Dates)
    {
        for (auto it = dates.lower_bound (day); it != dates.end(); ++it)
            if (*it > day || time >= seconds) return *it;
        return std::nullopt;
    }
    DayKey d = day;
    if (time < seconds) d = addDays (d, 1); // heute schon vorbei
    for (int i = 0; i < maxDays; ++i, d = addDays (d, 1))
    {
        if (to != 0 && d > to) return std::nullopt;
        if (activeOn (d)) return d;
    }
    return std::nullopt;
}

std::string weekdayShort (int weekday)
{
    static const char* names[] = { "Mo", "Di", "Mi", "Do", "Fr", "Sa", "So" };
    return names[std::clamp (weekday, 0, 6)];
}

std::string formatDay (DayKey d)
{
    char buf[16];
    std::snprintf (buf, sizeof buf, "%02d.%02d.%04d", dayOfMonth (d), dayMonth (d), dayYear (d));
    return buf;
}

DayKey parseDay (const std::string& text)
{
    int t = 0, m = 0, y = 0;
    if (std::sscanf (text.c_str(), "%d.%d.%d", &t, &m, &y) != 3) return 0;
    if (y < 100) y += 2000;
    const DayKey d = makeDay (y, m, t);
    return isValidDay (d) ? d : 0;
}

std::string ScheduleEntry::summary () const
{
    if (rule == Rule::Dates)
    {
        if (dates.empty()) return "keine Tage gewählt";
        if (dates.size() == 1) return "1 Tag: " + formatDay (*dates.begin());
        return std::to_string (dates.size()) + " Tage, " + formatDay (*dates.begin()) + " – " + formatDay (*dates.rbegin());
    }
    std::string days;
    if ((weekdays & 0x7f) == 0x7f) days = "täglich";
    else if ((weekdays & 0x7f) == 0x1f) days = "Mo–Fr";
    else if ((weekdays & 0x7f) == 0x60) days = "Sa + So";
    else
        for (int i = 0; i < 7; ++i)
            if ((weekdays >> i) & 1) days += (days.empty() ? "" : ", ") + weekdayShort (i);
    if (days.empty()) days = "kein Wochentag";
    std::string range;
    if (from == 0 && to == 0) range = "ganzjährig";
    else if (from != 0 && to != 0) range = formatDay (from) + " – " + formatDay (to);
    else if (from != 0) range = "ab " + formatDay (from);
    else range = "bis " + formatDay (to);
    std::string s = days + ", " + range;
    if (! exceptions.empty()) s += ", " + std::to_string (exceptions.size()) + (exceptions.size() == 1 ? " Ausnahme" : " Ausnahmen");
    return s;
}
} // namespace avc
