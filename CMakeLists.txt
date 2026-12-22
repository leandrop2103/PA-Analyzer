cmake_minimum_required(VERSION 3.22)
project(PAAnalyzer VERSION 1.0.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Default Qt 6 path installed via aqtinstall if not supplied by caller
if(NOT DEFINED CMAKE_PREFIX_PATH AND EXISTS "C:/Qt/6.8.3/msvc2022_64")
    set(CMAKE_PREFIX_PATH "C:/Qt/6.8.3/msvc2022_64")
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Network)

# ---------------------------------------------------------------------------
# Pure DSP Library (zero Qt dependency — easy to test and reuse)
# ---------------------------------------------------------------------------
add_library(pa_dsp STATIC
    src/dsp/BuiltInFFTEngine.cpp
    src/dsp/WindowFunctions.cpp
    src/dsp/PeakHold.cpp
    src/dsp/PinkNoiseGenerator.cpp
    src/dsp/FFTAnalyzer.cpp
    src/dsp/FractionalOctave.cpp
    src/dsp/TransferFunctionAnalyzer.cpp
    src/dsp/SplMeter.cpp
    src/dsp/AgcDetector.cpp
    src/dsp/filters/WeightingCurves.cpp
)
target_include_directories(pa_dsp PUBLIC include)
if(MSVC)
    target_compile_options(pa_dsp PRIVATE /W4 /O2 /utf-8 /permissive-)
endif()

# ---------------------------------------------------------------------------
# Windows WASAPI Audio Library
# ---------------------------------------------------------------------------
add_library(pa_audio STATIC
    src/audio/AudioDeviceManager.cpp
    src/audio/AudioInput.cpp
    src/audio/AudioOutput.cpp
)
target_include_directories(pa_audio PUBLIC include)
target_link_libraries(pa_audio PUBLIC pa_dsp ole32 uuid avrt winmm)
if(MSVC)
    target_compile_options(pa_audio PRIVATE /W4 /O2 /utf-8 /permissive-)
endif()

# ---------------------------------------------------------------------------
# Main Desktop Application (Qt 6 Widgets + Network Auto-Updater)
# ---------------------------------------------------------------------------
qt_add_executable(PAAnalyzer WIN32
    src/main.cpp
    src/core/Configuration.cpp
    src/core/AudioEngine.cpp
    src/core/HotSwapUpdater.cpp
    src/core/TraceManager.cpp
    src/ui/Theme.cpp
    src/ui/LevelMeterWidget.cpp
    src/ui/SpectrumWidget.cpp
    src/ui/SpectrogramWidget.cpp
    src/ui/SplHudWidget.cpp
    src/ui/AboutUpdateDialog.cpp
    src/ui/SettingsDialog.cpp
    src/ui/MainWindow.cpp

    include/pa_analyzer/ui/LevelMeterWidget.hpp
    include/pa_analyzer/ui/SpectrumWidget.hpp
    include/pa_analyzer/ui/SpectrogramWidget.hpp
    include/pa_analyzer/ui/SplHudWidget.hpp
    include/pa_analyzer/ui/AboutUpdateDialog.hpp
    include/pa_analyzer/ui/SettingsDialog.hpp
    include/pa_analyzer/ui/MainWindow.hpp

    resources/resources.qrc
    resources/app.rc
)
target_include_directories(PAAnalyzer PRIVATE include)
target_link_libraries(PAAnalyzer PRIVATE
    pa_audio
    pa_dsp
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    winhttp
    bcrypt
)
if(MSVC)
    target_compile_options(PAAnalyzer PRIVATE /W4 /O2 /utf-8 /permissive-)
    target_link_options(PAAnalyzer PRIVATE
        "/STACK:4194304"
        "/MANIFEST:EMBED"
        "/MANIFESTUAC:NO"
        "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/resources/app.manifest"
    )
endif()

# Automatically deploy portable Release build (exe + Qt DLLs + plugins) into project root
find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "C:/Qt/6.8.3/msvc2022_64/bin")
if(WIN32 AND WINDEPLOYQT_EXECUTABLE)
    add_custom_command(TARGET PAAnalyzer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:PAAnalyzer>"
            "${CMAKE_CURRENT_SOURCE_DIR}/PAAnalyzer.exe"
        COMMAND "${WINDEPLOYQT_EXECUTABLE}"
            --release
            --no-translations
            "${CMAKE_CURRENT_SOURCE_DIR}/PAAnalyzer.exe"
        COMMENT "Copying portable PAAnalyzer.exe and Qt runtime DLLs to project root"
    )
endif()

# ---------------------------------------------------------------------------
# Automated Unit & Validation Tests (CTest)
# ---------------------------------------------------------------------------
enable_testing()
add_executable(pa_tests
    tests/pa_tests.cpp
    src/core/HotSwapUpdater.cpp
    src/core/TraceManager.cpp
)
target_include_directories(pa_tests PRIVATE include)
target_link_libraries(pa_tests PRIVATE pa_audio pa_dsp Qt6::Core Qt6::Gui winhttp bcrypt)
if(MSVC)
    target_compile_options(pa_tests PRIVATE /W4 /O2 /utf-8 /permissive-)
endif()
add_test(NAME pa_unit_tests COMMAND pa_tests)
