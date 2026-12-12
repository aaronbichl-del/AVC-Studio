// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PowerGuard.h"

#if defined(_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace avc::app
{
void keepSystemAwake (bool on)
{
#if defined(_WIN32)
    // Rechner und Anzeige bleiben an (gilt für den aufrufenden Nachrichten-Thread)
    SetThreadExecutionState (on ? (ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED) : ES_CONTINUOUS);
    // etwas höhere Priorität als gewöhnliche Programme
    SetPriorityClass (GetCurrentProcess(), on ? ABOVE_NORMAL_PRIORITY_CLASS : NORMAL_PRIORITY_CLASS);
 #if defined(PROCESS_POWER_THROTTLING_CURRENT_VERSION)
    // Windows soll das Programm im Hintergrund nicht drosseln (Takt und Zeitgeber)
    PROCESS_POWER_THROTTLING_STATE state {};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = on ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0;
  #if defined(PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION)
    if (on) state.ControlMask |= PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
  #endif
    state.StateMask = 0;
    if (! SetProcessInformation (GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof (state)) && on)
    {
        // Windows 10 kennt das Zeitgeber-Bit nicht: wenigstens den Takt nicht drosseln
        state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        SetProcessInformation (GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof (state));
    }
 #endif
#else
    (void) on;
#endif
}
} // namespace avc::app
