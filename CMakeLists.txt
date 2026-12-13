# AVC Studio – Show-Steuerung für Audio und Video (Vorbild: QLab)
# SPDX-License-Identifier: AGPL-3.0-or-later
cmake_minimum_required(VERSION 3.22)
project(AVCStudio VERSION 0.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Windows: C++-Laufzeit statisch einbinden, damit kein VC++-Redistributable nötig ist
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(AVC_BUILD_APP         "Desktop-Programm bauen (braucht JUCE und FFmpeg)" ON)
option(AVC_BUILD_TESTS       "Tests bauen" ON)
option(AVC_BUILD_MEDIA_TESTS "Audio-/Video-Tests bauen (braucht JUCE und FFmpeg)" ON)
set(AVC_JUCE_DIR   "" CACHE PATH "Lokaler JUCE-Checkout (leer = automatisch herunterladen)")
set(AVC_FFMPEG_DIR "" CACHE PATH "FFmpeg-Ordner mit include/ und lib/ (Windows: zusätzlich bin/ mit DLLs)")

if(MSVC)
    add_compile_options(/utf-8 /W4 /permissive- /Zc:__cplusplus)
endif()

# ---------------------------------------------------------------- Kern (ohne JUCE)
add_library(avc_core STATIC
    core/avc/Types.cpp core/avc/Types.h
    core/avc/Timing.cpp core/avc/Timing.h
    core/avc/Cue.cpp core/avc/Cue.h
    core/avc/CueProperties.cpp core/avc/CueProperties.h
    core/avc/CueEdit.cpp core/avc/CueEdit.h
    core/avc/CueSheet.cpp core/avc/CueSheet.h
    core/avc/Loudness.cpp core/avc/Loudness.h
    core/avc/Rehearsal.cpp core/avc/Rehearsal.h
    core/avc/Workspace.cpp core/avc/Workspace.h
    core/avc/Engine.cpp core/avc/Engine.h
    core/avc/LightCommand.cpp core/avc/LightCommand.h
    core/avc/Timecode.cpp core/avc/Timecode.h
    core/avc/ObjectAudio.cpp core/avc/ObjectAudio.h
    core/avc/CueTools.cpp core/avc/CueTools.h
    core/avc/Schedule.cpp core/avc/Schedule.h
    core/avc/Macro.cpp core/avc/Macro.h
    core/avc/SessionState.cpp core/avc/SessionState.h
    core/avc/Osc.cpp core/avc/Osc.h
    core/avc/MidiFilePlayback.h
    core/avc/StageMath.cpp core/avc/StageMath.h
    core/avc/LightLibrary.cpp core/avc/LightLibrary.h
    core/avc/UndoStack.h)
target_include_directories(avc_core PUBLIC core third_party)

if(AVC_BUILD_TESTS)
    enable_testing()
    add_executable(avc_core_tests tests/CoreTests.cpp)
    target_link_libraries(avc_core_tests PRIVATE avc_core)
    if(MSVC)
        target_link_options(avc_core_tests PRIVATE /STACK:8388608)
    endif()
    add_test(NAME core COMMAND avc_core_tests)
endif()

set(NEED_MEDIA OFF)
if(AVC_BUILD_APP OR (AVC_BUILD_TESTS AND AVC_BUILD_MEDIA_TESTS))
    set(NEED_MEDIA ON)
endif()
if(NOT NEED_MEDIA)
    return()
endif()

# ---------------------------------------------------------------- JUCE
if(AVC_JUCE_DIR)
    add_subdirectory(${AVC_JUCE_DIR} juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.5 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

# ---------------------------------------------------------------- FFmpeg
if(NOT AVC_FFMPEG_DIR)
    message(FATAL_ERROR "AVC_FFMPEG_DIR fehlt (Ordner mit include/ und lib/ von FFmpeg)")
endif()
add_library(avc_ffmpeg INTERFACE)
target_include_directories(avc_ffmpeg INTERFACE "${AVC_FFMPEG_DIR}/include")
if(WIN32)
    target_link_libraries(avc_ffmpeg INTERFACE
        "${AVC_FFMPEG_DIR}/lib/avdevice.lib" "${AVC_FFMPEG_DIR}/lib/avfilter.lib"
        "${AVC_FFMPEG_DIR}/lib/avformat.lib" "${AVC_FFMPEG_DIR}/lib/avcodec.lib"
        "${AVC_FFMPEG_DIR}/lib/swscale.lib" "${AVC_FFMPEG_DIR}/lib/swresample.lib" "${AVC_FFMPEG_DIR}/lib/avutil.lib")
    file(GLOB AVC_FFMPEG_DLLS "${AVC_FFMPEG_DIR}/bin/*.dll")
else()
    find_package(Threads REQUIRED)
    target_link_libraries(avc_ffmpeg INTERFACE
        "${AVC_FFMPEG_DIR}/lib/libavdevice.a" "${AVC_FFMPEG_DIR}/lib/libavfilter.a"
        "${AVC_FFMPEG_DIR}/lib/libavformat.a" "${AVC_FFMPEG_DIR}/lib/libavcodec.a"
        "${AVC_FFMPEG_DIR}/lib/libswscale.a" "${AVC_FFMPEG_DIR}/lib/libswresample.a" "${AVC_FFMPEG_DIR}/lib/libavutil.a"
        Threads::Threads m)
    find_package(ZLIB) # FFmpeg mit PNG-Decoder (Browser-Quelle) braucht zlib
    if(ZLIB_FOUND)
        target_link_libraries(avc_ffmpeg INTERFACE ZLIB::ZLIB)
    endif()
endif()

set(AVC_MEDIA_SOURCES
    media/audio/AudioData.cpp media/audio/AudioData.h
    media/audio/AudioEngine.cpp media/audio/AudioEngine.h
    media/audio/ExternalOutput.cpp media/audio/ExternalOutput.h
    media/audio/EngineClock.h
    media/video/MediaProbe.cpp media/video/MediaProbe.h
    media/video/FfmpegAudio.cpp media/video/FfmpegAudio.h
    media/video/VideoDecoder.cpp media/video/VideoDecoder.h
    media/video/CameraSource.cpp media/video/CameraSource.h
    media/video/Ndi.cpp media/video/Ndi.h
    media/video/Spout.cpp media/video/Spout.h
    media/video/Hap.cpp media/video/Hap.h
    media/video/BrowserSource.cpp media/video/BrowserSource.h
    media/video/VideoEngine.cpp media/video/VideoEngine.h
    media/light/DmxEngine.cpp media/light/DmxEngine.h
    media/light/FixtureImport.cpp media/light/FixtureImport.h)

# Spout (nur Windows): SpoutDX aus dem freien Spout-SDK (BSD-2) als statische Bibliothek mit unseren Compiler-Einstellungen
# (das Spout-eigene CMake stellt global auf /MT um und passt nicht zu JUCE)
if(WIN32)
    include(FetchContent)
    FetchContent_Declare(spout2 GIT_REPOSITORY https://github.com/leadedge/Spout2.git
                         GIT_TAG 2bd42d21cd1825b2fd61224d914c555e59545ab5)
    FetchContent_GetProperties(spout2)
    if(NOT spout2_POPULATED)
        FetchContent_Populate(spout2)
    endif()
    set(SPOUT_SDK ${spout2_SOURCE_DIR}/SPOUTSDK)
    add_library(avc_spout STATIC
        ${SPOUT_SDK}/SpoutDirectX/SpoutDX/SpoutDX.cpp
        ${SPOUT_SDK}/SpoutGL/SpoutCopy.cpp
        ${SPOUT_SDK}/SpoutGL/SpoutDirectX.cpp
        ${SPOUT_SDK}/SpoutGL/SpoutFrameCount.cpp
        ${SPOUT_SDK}/SpoutGL/SpoutSenderNames.cpp
        ${SPOUT_SDK}/SpoutGL/SpoutSharedMemory.cpp
        ${SPOUT_SDK}/SpoutGL/SpoutUtils.cpp)
    target_include_directories(avc_spout PUBLIC ${SPOUT_SDK}/SpoutDirectX/SpoutDX ${SPOUT_SDK}/SpoutGL)
    target_compile_definitions(avc_spout PUBLIC SPOUT_BUILD_STATIC AVC_HAVE_SPOUT=1)
    if(MSVC)
        target_compile_options(avc_spout PRIVATE /W0)
    endif()
    target_link_libraries(avc_spout PUBLIC d3d11 dxgi winmm shlwapi version comctl32 psapi advapi32 shell32)
    set(AVC_SPOUT_LIB avc_spout)
endif()

set(AVC_JUCE_DEFS
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

if(AVC_BUILD_APP)
    juce_add_gui_app(AVCStudio
        PRODUCT_NAME "AVC Studio"
        COMPANY_NAME "AVC Studio"
        BUNDLE_ID "app.avcstudio.AVCStudio"
        VERSION ${PROJECT_VERSION}
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png")
    file(GLOB AVC_FONT_FILES CONFIGURE_DEPENDS resources/fonts/*.ttf)
    juce_add_binary_data(AVCFonts NAMESPACE AvcFonts HEADER_NAME AvcFonts.h SOURCES ${AVC_FONT_FILES})
    set_target_properties(AVCFonts PROPERTIES POSITION_INDEPENDENT_CODE ON)
    file(GLOB AVC_APP_SOURCES CONFIGURE_DEPENDS app/*.cpp app/*.h)
    target_sources(AVCStudio PRIVATE ${AVC_APP_SOURCES} ${AVC_MEDIA_SOURCES} third_party/qrcodegen/qrcodegen.cpp)
    target_include_directories(AVCStudio PRIVATE media app)
    target_compile_definitions(AVCStudio PRIVATE
        ${AVC_JUCE_DEFS}
        JUCE_ASIO=1
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=1
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_AU=0
        JUCE_PLUGINHOST_LADSPA=0
        $<$<PLATFORM_ID:Linux>:JUCE_ALSA=0>
        $<$<PLATFORM_ID:Linux>:JUCE_JACK=0>
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:AVCStudio,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:AVCStudio,JUCE_VERSION>")
    target_link_libraries(AVCStudio PRIVATE
        avc_core avc_ffmpeg AVCFonts ${AVC_SPOUT_LIB}
        juce::juce_gui_extra
        juce::juce_opengl
        juce::juce_osc
        juce::juce_javascript
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)
    if(WIN32 AND AVC_FFMPEG_DLLS)
        add_custom_command(TARGET AVCStudio POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AVC_FFMPEG_DLLS} "$<TARGET_FILE_DIR:AVCStudio>")
    endif()
endif()

if(AVC_BUILD_TESTS AND AVC_BUILD_MEDIA_TESTS)
    juce_add_console_app(avc_media_tests PRODUCT_NAME "avc_media_tests")
    target_sources(avc_media_tests PRIVATE tests/MediaTests.cpp app/WorkspaceSync.cpp ${AVC_MEDIA_SOURCES})
    target_include_directories(avc_media_tests PRIVATE media)
    target_compile_definitions(avc_media_tests PRIVATE ${AVC_JUCE_DEFS} AVC_NO_GUI=1 AVC_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    target_link_libraries(avc_media_tests PRIVATE
        avc_core avc_ffmpeg ${AVC_SPOUT_LIB}
        juce::juce_audio_formats
        juce::juce_recommended_config_flags)
    if(MSVC)
        target_link_options(avc_media_tests PRIVATE /STACK:8388608)
    endif()
    if(WIN32 AND AVC_FFMPEG_DLLS)
        add_custom_command(TARGET avc_media_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${AVC_FFMPEG_DLLS} "$<TARGET_FILE_DIR:avc_media_tests>")
    endif()
    add_test(NAME media COMMAND avc_media_tests)
endif()
