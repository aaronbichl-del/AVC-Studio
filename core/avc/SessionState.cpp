// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SessionState.h"

#include <nlohmann/json.hpp>

namespace avc
{
using nlohmann::json;

std::string SessionState::toJson () const
{
    json j = json::object();
    j["workspace"] = workspace;
    j["name"] = workspaceName;
    j["savedAt"] = savedAt;
    json ph = json::object();
    for (auto& [list, cue] : playheads) ph[list] = cue;
    j["playheads"] = ph;
    json run = json::array();
    for (auto& r : running) run.push_back (r);
    j["running"] = run;
    json sk = json::array();
    for (auto& [id, day] : skippedStarts)
    {
        json one = json::array();
        one.push_back (id);
        one.push_back (day);
        sk.push_back (one);
    }
    j["skipped"] = sk;
    return j.dump();
}

bool SessionState::fromJson (const std::string& text, SessionState& out)
{
    try
    {
        const json j = json::parse (text);
        if (! j.is_object()) return false;
        SessionState s;
        auto str = [&] (const char* key, std::string& dst)
        {
            if (auto it = j.find (key); it != j.end() && it->is_string()) dst = it->get<std::string>();
        };
        str ("workspace", s.workspace);
        str ("name", s.workspaceName);
        if (auto it = j.find ("savedAt"); it != j.end() && it->is_number_integer()) s.savedAt = it->get<long long>();
        if (auto it = j.find ("playheads"); it != j.end() && it->is_object())
            for (auto p = it->begin(); p != it->end(); ++p)
                if (p.value().is_string()) s.playheads[p.key()] = p.value().get<std::string>();
        if (auto it = j.find ("running"); it != j.end() && it->is_array())
            for (auto& r : *it)
                if (r.is_string()) s.running.push_back (r.get<std::string>());
        if (auto it = j.find ("skipped"); it != j.end() && it->is_array())
            for (auto& one : *it)
                if (one.is_array() && one.size() == 2 && one[0].is_string() && one[1].is_number_integer())
                    s.skippedStarts.emplace_back (one[0].get<std::string>(), one[1].get<int>());
        out = std::move (s);
        return true;
    }
    catch (...)
    {
        return false;
    }
}

bool SessionState::operator== (const SessionState& o) const
{
    return workspace == o.workspace && workspaceName == o.workspaceName && playheads == o.playheads
           && running == o.running && skippedStarts == o.skippedStarts; // savedAt zählt nicht (ändert sich ständig)
}
} // namespace avc
