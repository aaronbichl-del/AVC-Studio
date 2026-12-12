// AVC Studio – Spielplan: Showstarts an frei gewählten Tagen, ganzen Wochen oder ganzjährig zu einer Uhrzeit
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Workspace.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>

namespace avc::app { class ShowController; }

namespace avc::ui
{
// Nächster geplanter Start über alle Einträge: Tag, Uhrzeit, Name (für Statuszeile und Fenster)
struct NextShow
{
    DayKey day = 0;
    double time = 0.0;
    std::string name;
};
std::optional<NextShow> nextScheduledShow (const std::vector<ScheduleEntry>& schedule, DayKey today, double nowSeconds);
DayKey todayKey ();
double secondsOfDay ();
juce::String nextShowText (const NextShow& n, DayKey today); // „Heute 19:30“, „Sa 12.12. 19:30“

class ScheduleWindow : public juce::DocumentWindow
{
public:
    explicit ScheduleWindow (app::ShowController& controller);
    void closeButtonPressed () override { setVisible (false); }

private:
    class Content;
};
} // namespace avc::ui
