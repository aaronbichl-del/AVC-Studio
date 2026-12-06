// AVC Studio – Tests für Audio- und Video-Wiedergabe (JUCE + FFmpeg, ohne Oberfläche)
// SPDX-License-Identifier: AGPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include "AudioTests.h"
#include "VideoTests.h"
#include "LightTests.h"
#include "SyncTests.h"
#include "LoadTests.h"
#include "LightImportTests.h"
#include "HapTests.h"

int main (int argc, char** argv)
{
    doctest::Context ctx;
    ctx.applyCommandLine (argc, argv);
    return ctx.run();
}
