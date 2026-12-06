// AVC Studio – Tests für Licht: Befehlszeile, Fades, LTP, Art-Net/sACN-Pakete
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "light/DmxEngine.h"

#include <avc/LightCommand.h>

namespace lighttest
{
using namespace avc;

inline std::vector<Fixture> rig ()
{
    std::vector<Fixture> f;
    for (int i = 1; i <= 6; ++i)
    {
        Fixture x;
        x.id = "fx" + std::to_string (i);
        x.name = std::to_string (i);
        x.address = 1 + (i - 1) * 4;
        x.channels = { "intensity", "red", "green", "blue" };
        f.push_back (x);
    }
    Fixture front;
    front.id = "fxFront";
    front.name = "Front";
    front.universe = 1;
    front.address = 101;
    front.channels = { "intensity" };
    f.push_back (front);
    return f;
}

inline double valueOf (const LightCommandResult& r, const std::string& fx, const std::string& param = "intensity")
{
    for (auto& l : r.levels)
        if (l.fixture == fx && l.param == param) return l.value;
    return -1.0;
}

inline Cue lightCue (const std::string& command, double fade)
{
    Cue c;
    c.type = CueType::Light;
    c.light.command = command;
    c.light.fadeTime = fade;
    return c;
}
} // namespace lighttest

TEST_CASE ("Licht: Befehlszeile mit Bereichen, Namen, Parametern und Schlüsselwörtern")
{
    using namespace lighttest;
    const auto f = rig();
    auto r = parseLightCommand ("1-4 @ 50\n2 @ full\nfront @ 30 # Kommentar\n5 red = 100\n6 @ out", f);
    REQUIRE (r.ok());
    CHECK (valueOf (r, "fx1") == doctest::Approx (50));
    CHECK (valueOf (r, "fx2") == doctest::Approx (100)); // spätere Zeile gewinnt
    CHECK (valueOf (r, "fx4") == doctest::Approx (50));
    CHECK (valueOf (r, "fxFront") == doctest::Approx (30));
    CHECK (valueOf (r, "fx5", "red") == doctest::Approx (100));
    CHECK (valueOf (r, "fx6") == doctest::Approx (0));
    CHECK (valueOf (r, "fx5") < 0.0);

    auto all = parseLightCommand ("alle @ 0\nall red = 25,5", f);
    REQUIRE (all.ok());
    CHECK (all.levels.size() == 7 + 6); // Front hat kein red und wird bei „all“ übersprungen
    CHECK (valueOf (all, "fx3", "red") == doctest::Approx (25.5));

    auto list = parseLightCommand ("1, 3 5 @ 70%", f);
    REQUIRE (list.ok());
    CHECK (list.levels.size() == 3);

    auto bad = parseLightCommand ("1 @ 50\n9 @ 10", f);
    CHECK_FALSE (bad.ok());
    CHECK (bad.error.find ("Zeile 2") == 0);
    CHECK_FALSE (parseLightCommand ("1 @ hell", f).ok());
    CHECK_FALSE (parseLightCommand ("front red = 10", f).ok());
    CHECK_FALSE (parseLightCommand ("1 50", f).ok());
}

TEST_CASE ("Licht: Werte zurück in Befehlstext und erneut gelesen")
{
    using namespace lighttest;
    const auto f = rig();
    auto r = parseLightCommand ("1-3 @ 40\n5 @ 40\nfront @ full\n2 blue = 10", f);
    REQUIRE (r.ok());
    const auto text = lightLevelsToCommand (r.levels, f);
    CHECK (text.find ("1-3 5 @ 40") != std::string::npos);
    CHECK (text.find ("Front @ full") != std::string::npos);
    CHECK (text.find ("2 blue = 10") != std::string::npos);
    auto again = parseLightCommand (text, f);
    REQUIRE (again.ok());
    CHECK (again.levels.size() == r.levels.size());
    CHECK (valueOf (again, "fx5") == doctest::Approx (40));
}

TEST_CASE ("Licht: Fade, LTP-Übernahme, Stopp friert ein, Pause, Blackout, DMX-Werte")
{
    using namespace lighttest;
    using namespace avc::media;
    DmxEngine dmx (nullptr, false);
    LightSettings s;
    s.fixtures = rig();
    dmx.configure (s);

    auto a = lightCue ("1 @ 100\n2 @ 50", 2.0);
    CHECK (dmx.brokenReason (a).empty());
    CHECK_FALSE (dmx.brokenReason (lightCue ("9 @ 1", 1.0)).empty());
    CHECK_FALSE (dmx.brokenReason (lightCue ("", 1.0)).empty());

    dmx.start (1, a, 10.0);
    CHECK (dmx.levelAt ("fx1", "intensity", 10.0) == doctest::Approx (0));
    CHECK (dmx.levelAt ("fx1", "intensity", 11.0) == doctest::Approx (50));
    CHECK (dmx.levelAt ("fx1", "intensity", 12.0) == doctest::Approx (100));
    auto u = dmx.universeAt (0, 12.0);
    CHECK (u[0] == 255);   // fx1 Intensität, Adresse 1
    CHECK (u[4] == 128);   // fx2 Intensität, Adresse 5 (50 % → 127,5 → 128)
    CHECK (u[1] == 0);

    // LTP: Cue 2 übernimmt fx1 ab 11 s vom aktuellen Wert 50 aus
    dmx.start (2, lightCue ("1 @ 0", 1.0), 11.0);
    CHECK (dmx.levelAt ("fx1", "intensity", 11.5) == doctest::Approx (25));
    CHECK (dmx.levelAt ("fx2", "intensity", 11.5) == doctest::Approx (37.5)); // fx2 läuft im Cue 1 weiter

    // Stopp von Cue 1 bei 11,5 s friert fx2 ein, fx1 gehört Cue 2 und läuft weiter
    dmx.stop (1, 11.5);
    CHECK (dmx.finishedAt (1).value() == doctest::Approx (11.5));
    CHECK (dmx.levelAt ("fx2", "intensity", 13.0) == doctest::Approx (37.5));
    CHECK (dmx.levelAt ("fx1", "intensity", 13.0) == doctest::Approx (0));

    // Pause und Fortsetzen verschieben das Ende
    dmx.start (3, lightCue ("3 @ 100", 4.0), 20.0);
    dmx.pause (3, 21.0);
    CHECK (dmx.levelAt ("fx3", "intensity", 22.0) == doctest::Approx (25));
    dmx.resume (3, 30.0);
    CHECK (dmx.levelAt ("fx3", "intensity", 31.5) == doctest::Approx (62.5));
    CHECK (dmx.levelAt ("fx3", "intensity", 33.0) == doctest::Approx (100));

    // Dashboard und Blackout
    dmx.setLevel ("fxFront", "intensity", 80);
    CHECK (dmx.universeAt (1, 40.0)[100] == 204);
    dmx.blackout (40.0, 2.0);
    CHECK (dmx.levelAt ("fxFront", "intensity", 41.0) == doctest::Approx (40));
    CHECK (dmx.levelAt ("fx3", "intensity", 42.0) == doctest::Approx (0));
    CHECK (dmx.activeCount() == 0);
    CHECK (dmx.universesInUse() == std::vector<int> { 0, 1 });

    // Laden auf Zeit / Proben ab hier: Versatz ≥ Fadezeit = sofort am Ziel, halber Versatz = halber Weg
    dmx.start (4, lightCue ("1 @ 60", 4.0), 50.0, 5.0);
    CHECK (dmx.levelAt ("fx1", "intensity", 50.0) == doctest::Approx (60));
    dmx.start (5, lightCue ("2 @ 100", 4.0), 60.0, 2.0);
    CHECK (dmx.levelAt ("fx2", "intensity", 60.0) == doctest::Approx (50).epsilon (0.02));
}

TEST_CASE ("Licht: Art-Net- und sACN-Pakete haben den richtigen Aufbau")
{
    using namespace avc::media;
    std::array<std::uint8_t, 512> data {};
    data[0] = 255;
    data[511] = 7;
    auto art = buildArtDmxPacket (0x123, 9, data.data());
    REQUIRE (art.size() == 18 + 512);
    CHECK (std::memcmp (art.data(), "Art-Net\0", 8) == 0);
    CHECK (art[8] == 0x00);
    CHECK (art[9] == 0x50);
    CHECK (art[11] == 14);
    CHECK (art[12] == 9);
    CHECK (art[14] == 0x23);
    CHECK (art[15] == 0x01);
    CHECK (art[16] == 0x02);
    CHECK (art[17] == 0x00);
    CHECK (art[18] == 255);
    CHECK (art[18 + 511] == 7);

    std::array<std::uint8_t, 16> cid {};
    for (int i = 0; i < 16; ++i) cid[(size_t) i] = (std::uint8_t) (i + 1);
    auto p = buildSacnPacket (258, 42, cid, "AVC Studio", data.data(), 100);
    REQUIRE (p.size() == 638);
    CHECK (p[0] == 0x00); CHECK (p[1] == 0x10);
    CHECK (std::memcmp (p.data() + 4, "ASC-E1.17", 9) == 0);
    CHECK (((p[16] & 0x0f) << 8 | p[17]) == 622);
    CHECK ((p[16] & 0xf0) == 0x70);
    CHECK (p[21] == 0x04);
    CHECK (p[22] == 1); CHECK (p[37] == 16);
    CHECK (((p[38] & 0x0f) << 8 | p[39]) == 600);
    CHECK (p[43] == 0x02);
    CHECK (std::memcmp (p.data() + 44, "AVC Studio", 10) == 0);
    CHECK (p[108] == 100);
    CHECK (p[111] == 42);
    CHECK (p[113] == 1); CHECK (p[114] == 2); // Universum 258
    CHECK (((p[115] & 0x0f) << 8 | p[116]) == 523);
    CHECK (p[117] == 0x02);
    CHECK (p[118] == 0xa1);
    CHECK (p[122] == 1);
    CHECK ((p[123] << 8 | p[124]) == 513);
    CHECK (p[125] == 0);
    CHECK (p[126] == 255);
    CHECK (p[637] == 7);
    CHECK (sacnMulticastAddress (258) == "239.255.1.2");
}
