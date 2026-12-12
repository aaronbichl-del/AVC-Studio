// AVC Studio – kleine Bausteine für den sicheren Showbetrieb
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace avc
{
// Gültiges UTF-8? Texte aus dem Netz werden nur dann übernommen (sonst bricht das JSON-Schreiben ab).
inline bool isValidUtf8 (std::string_view s)
{
    for (size_t i = 0; i < s.size();)
    {
        const auto c = (std::uint8_t) s[i];
        const int n = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0 || i + (size_t) n >= s.size()) return false;
        std::uint32_t v = n == 0 ? c : (std::uint32_t) (c & (0x3F >> n));
        for (int k = 1; k <= n; ++k)
        {
            const auto d = (std::uint8_t) s[i + (size_t) k];
            if ((d & 0xC0) != 0x80) return false;
            v = (v << 6) | (d & 0x3F);
        }
        const std::uint32_t lowest[] = { 0, 0x80, 0x800, 0x10000 };
        if (v < lowest[n] || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return false;
        i += (size_t) n + 1;
    }
    return true;
}

// Wacht über das gewählte Audiogerät: fällt es aus, wird nicht still auf ein anderes gewechselt,
// sondern gewarnt und auf seine Rückkehr gewartet. Aufruf regelmäßig (etwa alle 250 ms).
class DeviceWatch
{
public:
    enum class Action { None, Lost, Reopen, Restored };

    // Gewünschtes Gerät (aus dem Workspace bzw. der Auswahl)
    void want (const std::string& type, const std::string& name) { wantedType = type; wantedName = name; closedTicks = 0; }
    // available: gewünschtes Gerät steht in der Geräteliste; open: ein Gerät läuft; type/name: welches
    // choosing: die Geräteauswahl ist offen – solange das Gerät da ist, zählt die Wahl des Nutzers
    Action update (bool available, bool open, const std::string& type, const std::string& name, bool choosing = false)
    {
        if (choosing)
        {
            closedTicks = 0;
            if (open)
            {
                const bool wasLost = isLost;
                want (type, name);
                isLost = false;
                return wasLost ? Action::Restored : Action::None;
            }
            if (isLost) return Action::None; // nicht gegen die Auswahl anarbeiten
            if (available) { wantedName.clear(); return Action::None; }
        }
        const bool isWanted = open && type == wantedType && name == wantedName;
        if (wantedName.empty())
        {
            if (open) want (type, name);
            isLost = false;
            return Action::None;
        }
        if (! isLost)
        {
            closedTicks = open ? 0 : closedTicks + 1;
            if (! available || closedTicks >= 8)
            {
                isLost = true;
                return Action::Lost;
            }
            if (open && ! isWanted) want (type, name); // bewusst umgestellt
            return Action::None;
        }
        if (open) // wieder offen: das alte Gerät oder ein in den Einstellungen neu gewähltes
        {
            want (type, name);
            isLost = false;
            return Action::Restored;
        }
        return available ? Action::Reopen : Action::None;
    }
    bool lost () const { return isLost; }
    const std::string& type () const { return wantedType; }
    const std::string& name () const { return wantedName; }

private:
    std::string wantedType, wantedName;
    bool isLost = false;
    int closedTicks = 0;
};
} // namespace avc
