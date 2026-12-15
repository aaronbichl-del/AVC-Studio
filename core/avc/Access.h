#pragma once
// Zugangscodes mit Rollen für die Fernbedienung: Ansehen, Steuern, Bearbeiten
#include <algorithm>
#include <string>
#include <vector>

namespace avc
{
enum class AccessRole { None = -1, View = 0, Control = 1, Edit = 2 };
struct AccessCode { std::string code; AccessRole role = AccessRole::View; };

inline const char* accessRoleName (AccessRole r)
{
    return r == AccessRole::Edit ? "bearbeiten" : r == AccessRole::Control ? "steuern" : "ansehen";
}
inline bool accessRoleAllows (AccessRole have, AccessRole need) { return (int) have >= (int) need && have != AccessRole::None; }

// Rolle zu einem übergebenen Code. Das Hauptkennwort (wie bisher) darf alles. Ohne Hauptkennwort und ohne weitere Codes ist die Schnittstelle offen.
inline AccessRole accessRoleFor (const std::string& given, const std::string& mainPin, const std::vector<AccessCode>& codes)
{
    if (mainPin.empty() && codes.empty()) return AccessRole::Edit;
    if (! mainPin.empty() && given == mainPin) return AccessRole::Edit;
    if (! given.empty())
        for (auto& c : codes) if (c.code == given) return c.role;
    return AccessRole::None;
}

// Schreibweise: „1234=ansehen, 5678=steuern, 9999=bearbeiten“
inline std::vector<AccessCode> parseAccessCodes (const std::string& text, std::string* error = nullptr)
{
    std::vector<AccessCode> out;
    size_t pos = 0;
    while (pos <= text.size())
    {
        auto end = text.find_first_of(",;\n", pos);
        if (end == std::string::npos) end = text.size();
        auto item = text.substr (pos, end - pos);
        pos = end + 1;
        auto trim = [] (std::string s) { const auto a = s.find_first_not_of (" \t\r"); if (a == std::string::npos) return std::string(); return s.substr (a, s.find_last_not_of (" \t\r") - a + 1); };
        item = trim (item);
        if (item.empty()) continue;
        const auto eq = item.find ('=');
        const auto code = trim (eq == std::string::npos ? item : item.substr (0, eq));
        auto role = trim (eq == std::string::npos ? std::string ("ansehen") : item.substr (eq + 1));
        std::transform (role.begin(), role.end(), role.begin(), [] (unsigned char c) { return (char) std::tolower (c); });
        AccessCode a;
        a.code = code;
        if (role == "ansehen" || role == "view") a.role = AccessRole::View;
        else if (role == "steuern" || role == "control") a.role = AccessRole::Control;
        else if (role == "bearbeiten" || role == "edit") a.role = AccessRole::Edit;
        else { if (error) *error = "Unbekannte Rolle „" + role + "“ (ansehen, steuern oder bearbeiten)"; return {}; }
        if (code.empty()) { if (error) *error = "Ein Code ist leer"; return {}; }
        out.push_back (a);
    }
    return out;
}
inline std::string accessCodesText (const std::vector<AccessCode>& codes)
{
    std::string s;
    for (auto& c : codes) s += (s.empty() ? "" : ", ") + c.code + "=" + accessRoleName (c.role);
    return s;
}
} // namespace avc
