// AVC Studio – Zufallstests für alles, was Fremdes einliest (OSC, Workspace-JSON, Befehlszeilen, Sitzungsdatei)
// Bauen und laufen lassen (nicht Teil der CI):
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Icore -Ithird_party core/avc/*.cpp tests/FuzzCore.cpp -o /tmp/fuzzcore
//   ulimit -s 1024; /tmp/fuzzcore <Durchläufe> <Zufallswert> [Ordner mit .avcs-Dateien]
// Ein Fehler zeigt sich als Absturz oder Sanitizer-Meldung; die auslösende Eingabe wird vorher nach /tmp/fuzz-last.bin geschrieben.
// SPDX-License-Identifier: AGPL-3.0-or-later
#include <avc/LightCommand.h>
#include <avc/Osc.h>
#include <avc/Schedule.h>
#include <avc/SessionState.h>
#include <avc/Workspace.h>

#include <nlohmann/json.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace avc;
namespace fs = std::filesystem;

static std::mt19937_64 rng;
static size_t pick (size_t n) { return n == 0 ? 0 : (size_t) (rng() % n); }

static std::string mutate (std::string s)
{
    const int rounds = 1 + (int) pick (6);
    for (int r = 0; r < rounds; ++r)
    {
        switch (pick (8))
        {
            case 0: if (! s.empty()) s[pick (s.size())] ^= (char) (1u << pick (8)); break;            // Bit kippen
            case 1: if (! s.empty()) s.resize (pick (s.size())); break;                                 // abschneiden
            case 2: if (! s.empty()) s.erase (pick (s.size()), 1 + pick (16)); break;                  // Stück löschen
            case 3: { std::string junk; for (size_t i = 0, n = 1 + pick (12); i < n; ++i) junk += (char) pick (256);
                      s.insert (pick (s.size() + 1), junk); break; }                                   // Müll einfügen
            case 4: if (s.size() > 4) { const size_t a = pick (s.size() - 2), n = 1 + pick (std::min<size_t> (64, s.size() - a));
                      s.insert (pick (s.size() + 1), s.substr (a, n)); } break;                       // Stück verdoppeln
            case 5: if (! s.empty()) s[pick (s.size())] = (char) pick (256); break;                    // Byte ersetzen
            case 6: { static const char* nasty[] = { "-1", "2147483648", "-2147483649", "1e999", "-1e999", "null", "[]", "{}", "\"\"",
                                                     "99999999999999999999", "0.0000001", "NaN", "\\u0000", "\xff\xfe" };
                      s.insert (pick (s.size() + 1), nasty[pick (sizeof (nasty) / sizeof (nasty[0]))]); break; } // Randwerte
            default: if (! s.empty()) { const size_t a = pick (s.size()), b = pick (s.size()); std::swap (s[a], s[b]); } break;
        }
    }
    return s;
}

// Strukturbewusst: gültiges JSON beibehalten, aber einzelne Werte durch Randwerte, falsche Typen oder Löschungen ersetzen
static void mutateNode (nlohmann::json& j, int depth)
{
    using nlohmann::json;
    if (depth > 40) return;
    if (j.is_object() || j.is_array())
    {
        if (j.empty()) return;
        const size_t n = j.size();
        const size_t k = pick (n);
        auto it = j.begin();
        std::advance (it, (long) k);
        switch (pick (6))
        {
            case 0: if (j.is_object()) j.erase (it.key()); else j.erase (j.begin() + (long) k); return;           // löschen
            case 1: if (j.is_array()) { j.push_back (*it); return; } break;                                          // verdoppeln
            case 2: *it = json::array(); return;                                                                    // falscher Typ
            case 3: *it = json::object(); return;
            default: break;
        }
        mutateNode (*it, depth + 1);
        return;
    }
    switch (pick (10))
    {
        case 0: j = nullptr; break;
        case 1: j = -1; break;
        case 2: j = 2147483647; break;
        case 3: j = -2147483648LL; break;
        case 4: j = 1e300; break;
        case 5: j = -1e300; break;
        case 6: j = std::string (pick (3) == 0 ? 100000 : 5, 'x'); break;
        case 7: j = std::string ("\xff\xfe\x00z", 4); break;
        case 8: j = 0.0 / 0.0; break;
        default: j = true; break;
    }
}

static std::string mutateJson (const std::string& text)
{
    try
    {
        auto j = nlohmann::json::parse (text);
        for (size_t i = 0, n = 1 + pick (4); i < n; ++i) mutateNode (j, 0);
        return j.dump();
    }
    catch (...) { return text; }
}

static std::string readFile (const fs::path& p)
{
    std::ifstream in (p, std::ios::binary);
    return { std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>() };
}

static void remember (const std::string& s)
{
    std::ofstream out ("/tmp/fuzz-last.bin", std::ios::binary | std::ios::trunc);
    out.write (s.data(), (std::streamsize) s.size());
}

int main (int argc, char** argv)
{
    const long runs = argc > 1 ? std::atol (argv[1]) : 20000;
    rng.seed (argc > 2 ? (unsigned) std::atol (argv[2]) : 1u);

    // Ausgangsmaterial
    std::vector<std::string> workspaces;
    if (argc > 3)
        for (auto& e : fs::directory_iterator (argv[3]))
            if (e.path().extension() == ".avcs") workspaces.push_back (readFile (e.path()));
    {
        Workspace w;
        w.addList();
        workspaces.push_back (w.toJson());
    }
    std::vector<std::string> osc;
    for (const char* t : { "/cue/1/start", "/go", "/cue/12/name \"Hallo Welt\"", "/cue/1/sliderLevel/0/0 -3.5",
                           "/workspace/abc/cue_id/xyz/start", "/update 1 2.5 foo", "/cue/selected/duration 5.25" })
    {
        OscMessage m;
        std::string err;
        if (parseOscText (t, m, err)) osc.push_back (std::string ((const char*) encodeOsc (m).data(), encodeOsc (m).size()));
    }
    const std::vector<std::string> light = { "1-4 @ 50", "front red @ full", "alle @ 0\n# Kommentar\n5 pan = 30", "1,3 intensity @ aus" };
    SessionState seedState;
    seedState.workspace = "C:/x.avcs";
    seedState.playheads["l"] = "c";
    seedState.skippedStarts = { { "s", 20261212 } };
    const std::string session = seedState.toJson();

    long accepted = 0;
    for (long i = 0; i < runs; ++i)
    {
        std::string in;
        switch (pick (5))
        {
            case 0:
            {
                in = pick (4) == 0 ? mutate (workspaces[pick (workspaces.size())]) : mutateJson (workspaces[pick (workspaces.size())]);
                remember (in);
                Workspace w;
                std::string err;
                if (w.fromJson (in, err))
                {
                    ++accepted;
                    (void) w.toJson(); // was geladen wurde, muss sich auch wieder schreiben lassen
                }
                break;
            }
            case 1:
            {
                in = mutate (osc[pick (osc.size())]);
                remember (in);
                std::vector<OscMessage> out;
                decodeOsc ((const std::uint8_t*) in.data(), in.size(), out);
                break;
            }
            case 2:
            {
                in = mutate (light[pick (light.size())]);
                remember (in);
                std::vector<Fixture> fixtures;
                for (int n = 1; n <= 8; ++n)
                {
                    Fixture f;
                    f.name = std::to_string (n);
                    f.universe = 1;
                    f.address = n * 4;
                    fixtures.push_back (f);
                }
                (void) parseLightCommand (in, fixtures);
                break;
            }
            case 3:
            {
                in = mutate (session);
                remember (in);
                SessionState s;
                SessionState::fromJson (in, s);
                break;
            }
            default:
            {
                in = mutate (std::string ("/cue/1/start 1 2.5 \"x y\" foo"));
                remember (in);
                OscMessage m;
                std::string err;
                parseOscText (in, m, err);
                (void) parseDay (in);
                break;
            }
        }
    }
    std::printf ("%ld Durchläufe ohne Absturz (%ld mutierte Workspaces noch gültig)\n", runs, accepted);
    return 0;
}
