// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CrashGuard.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstring>
#include <exception>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX // sonst überdeckt windows.h std::min/std::max
 #endif
 #include <windows.h>
 #include <dbghelp.h>
#endif

namespace avc::app::crash
{
namespace
{
// feste Puffer: im Absturz darf nichts mehr angefordert werden, was vom Absturz selbst beschädigt sein könnte
constexpr size_t kContextSize = 16384;
char gState[kContextSize] = {};
char gLog[kContextSize] = {};
std::atomic<bool> gInCrash { false };

void copyInto (char* dst, const juce::String& text)
{
    const auto utf8 = text.toRawUTF8();
    const size_t n = std::min (std::strlen (utf8), kContextSize - 1);
    std::memcpy (dst, utf8, n);
    dst[n] = 0;
}

juce::String stamp ()
{
    return juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S");
}

// Schreibt den Bericht (Text) und liefert den Dateinamen ohne Endung für weitere Dateien (Minidump)
juce::File writeReport (const juce::String& cause)
{
    auto dir = reportFolder();
    dir.createDirectory();
    const auto base = dir.getChildFile ("Absturz-" + stamp());
    juce::String t;
    t << "AVC Studio – Absturzbericht\n";
    t << "Zeit:      " << juce::Time::getCurrentTime().formatted ("%d.%m.%Y %H:%M:%S") << "\n";
    t << "Version:   " << juce::String (JUCE_APPLICATION_NAME_STRING) << " " << juce::String (JUCE_APPLICATION_VERSION_STRING) << "\n";
    t << "System:    " << juce::SystemStats::getOperatingSystemName() << " (" << juce::SystemStats::getCpuModel() << ")\n";
    t << "Ursache:   " << cause << "\n\n";
    t << "Zustand zuletzt (Workspace, Playheads, laufende Cues):\n" << juce::String::fromUTF8 (gState) << "\n\n";
    t << "Letzte Meldungen:\n" << juce::String::fromUTF8 (gLog) << "\n\n";
    t << "Aufrufliste:\n" << juce::SystemStats::getStackBacktrace() << "\n";
    const auto file = base.withFileExtension ("txt");
    file.replaceWithText (t, false, true, "\r\n");
    return file;
}

#if JUCE_WINDOWS
void writeMiniDump (const juce::File& reportFile, EXCEPTION_POINTERS* ep)
{
    // dbghelp erst im Absturz laden: keine Bindung zur Übersetzungszeit nötig
    HMODULE lib = ::LoadLibraryW (L"dbghelp.dll");
    if (lib == nullptr) return;
    using Dump = BOOL (WINAPI*) (HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                 PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
    if (auto fn = (Dump) ::GetProcAddress (lib, "MiniDumpWriteDump"))
    {
        const auto path = reportFile.withFileExtension ("dmp").getFullPathName();
        HANDLE h = ::CreateFileW (path.toWideCharPointer(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE)
        {
            MINIDUMP_EXCEPTION_INFORMATION info {};
            info.ThreadId = ::GetCurrentThreadId();
            info.ExceptionPointers = ep;
            info.ClientPointers = FALSE;
            fn (::GetCurrentProcess(), ::GetCurrentProcessId(), h, MiniDumpNormal, ep != nullptr ? &info : nullptr, nullptr, nullptr);
            ::CloseHandle (h);
        }
    }
}
#endif

void crashHandler (void* platformInfo)
{
    if (gInCrash.exchange (true)) return;
    try
    {
        juce::String cause;
       #if JUCE_WINDOWS
        auto* ep = static_cast<EXCEPTION_POINTERS*> (platformInfo);
        if (ep != nullptr && ep->ExceptionRecord != nullptr)
            cause << "Ausnahme 0x" << juce::String::toHexString ((juce::int64) ep->ExceptionRecord->ExceptionCode)
                  << " an Adresse 0x" << juce::String::toHexString ((juce::int64) (juce::pointer_sized_int) ep->ExceptionRecord->ExceptionAddress);
        else
            cause << "unbekannte Ausnahme";
        const auto file = writeReport (cause);
        writeMiniDump (file, ep);
       #else
        const int sig = (int) (juce::pointer_sized_int) platformInfo;
        const char* name = ::strsignal (sig);
        cause << "Signal " << sig << " (" << juce::String::fromUTF8 (name != nullptr ? name : "?") << ")";
        writeReport (cause);
       #endif
    }
    catch (...) {}
}

void terminateHandler ()
{
    if (! gInCrash.exchange (true))
    {
        try
        {
            juce::String cause = "Unbehandelte C++-Ausnahme";
            try { if (auto e = std::current_exception()) std::rethrow_exception (e); }
            catch (const std::exception& e) { cause << ": " << juce::String::fromUTF8 (e.what()); }
            catch (...) {}
            writeReport (cause);
        }
        catch (...) {}
    }
    std::abort();
}
} // namespace

juce::File reportFolder ()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio").getChildFile ("Absturzberichte");
}

juce::File sessionFile ()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AVC Studio").getChildFile ("Sitzung.json");
}

void install ()
{
    juce::SystemStats::setApplicationCrashHandler (crashHandler);
    std::set_terminate (terminateHandler);
}

void setContext (const juce::String& stateJson, const juce::String& recentLog)
{
    copyInto (gState, stateJson);
    copyInto (gLog, recentLog);
}

void writeSession (const SessionState& state)
{
    const auto f = sessionFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (juce::String::fromUTF8 (state.toJson().c_str()), false, false, "\n");
}

void markCleanExit ()
{
    sessionFile().deleteFile();
}

Previous readPrevious ()
{
    Previous p;
    // alte Berichte aufräumen: die neuesten 20 Berichte (je Text und Minidump) bleiben
    auto files = reportFolder().findChildFiles (juce::File::findFiles, false, "Absturz-*");
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    for (int i = 40; i < files.size(); ++i) files.getReference (i).deleteFile();

    const auto f = sessionFile();
    if (! f.existsAsFile()) return p;
    p.crashed = true;
    SessionState::fromJson (f.loadFileAsString().toStdString(), p.state);
    const auto since = juce::Time (p.state.savedAt * 1000) - juce::RelativeTime::seconds (10.0);
    for (auto& r : files)
        if (r.hasFileExtension ("txt") && r.getLastModificationTime() >= since)
        {
            p.report = r;
            break;
        }
    return p;
}
} // namespace avc::app::crash
