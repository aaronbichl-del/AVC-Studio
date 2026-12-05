# AVC Studio – Hinweise für die Arbeit am Code

- Sprache: Oberfläche, Kommentare, Commit-Texte und Meldungen auf Deutsch.
- Plan und Fortschritt: `tasks/todo.md`; Lektionen aus Korrekturen: `tasks/lessons.md` (zu Beginn lesen).
- Windows-Build und Installer entstehen in GitHub Actions (`.github/workflows/build-windows.yml`), Release „neuester-build“.

## Bauen und Testen unter Linux (Cloud-Sitzung)
- Kern allein: `g++ -std=c++20 -fsanitize=address,undefined -Icore -Ithird_party core/avc/*.cpp tests/CoreTests.cpp` und mit `ulimit -s 1024` laufen lassen.
- Vollständig (App + Tests): JUCE 9.0.5 nach /tmp/juce klonen, FFmpeg 7.1 minimal nach /tmp/ffmpeg bauen,
  fehlende X11/EGL-Header (apple-oss-distributions/X11libs, KhronosGroup/EGL-Registry) nach /tmp/xinc kopieren, dann
  `CXXFLAGS=-I/tmp/xinc cmake -S . -B /tmp/app-build -DAVC_JUCE_DIR=/tmp/juce -DAVC_FFMPEG_DIR=/tmp/ffmpeg -DCMAKE_CXX_STANDARD_LIBRARIES="/usr/lib/x86_64-linux-gnu/libGL.so.1 /usr/lib/x86_64-linux-gnu/libEGL.so.1"`.
- Bildschirmfoto der Oberfläche: `Xvfb :99 &` und `DISPLAY=:99 AVC_SHOT=/tmp/x.png AVC_SHOT_GO=2 "AVC Studio" Demo.avcs`.

## Regeln
- Texte mit Umlauten nie als `juce::String ("…")`, sondern `tr ("…")` bzw. `juce::String::fromUTF8`.
- Die Oberfläche speichert Cue-Kennungen, nie Zeiger; Workspace und Engine nur unter `ShowController::modelLock()`.
- Jede Bearbeitung über `ShowController::edit` (Rückgängig, Engine-Rebind, Live-Übernahme).
- Audio-Thread: keine Allokation, keine Sperren; Befehle nur über die Warteschlange der AudioEngine.
- Große Objekte in Tests auf den Heap (Windows-Stapel 1 MB).
