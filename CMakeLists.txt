cmake_minimum_required(VERSION 3.22)
project(PAAnalyzer VERSION 1.1.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Default Qt 6 path on Windows (installed via aqtinstall) if not supplied by caller
if(WIN32 AND NOT DEFINED CMAKE_PREFIX_PATH AND EXISTS "C:/Qt/6.8.3/msvc2022_64")
    set(CMAKE_PREFIX_PATH "C:/Qt/6.8.3/msvc2022_64")
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Network)

# ---------------------------------------------------------------------------
# Pure DSP Library (100% cross-platform, zero Qt dependency)
# ---------------------------------------------------------------------------
add_library(pa_dsp STATIC
    src/core/I18n.cpp
    src/dsp/BuiltInFFTEngine.cpp
    src/dsp/WindowFunctions.cpp
    src/dsp/PeakHold.cpp
    src/dsp/PinkNoiseGenerator.cpp
    src/dsp/FFTAnalyzer.cpp
    src/dsp/FractionalOctave.cpp
    src/dsp/TransferFunctionAnalyzer.cpp
    src/dsp/SplMeter.cpp
    src/dsp/AgcDetector.cpp
    src/dsp/PaAlignmentTools.cpp
    src/dsp/OsmAnalysisTools.cpp
    src/dsp/filters/WeightingCurves.cpp
)
target_include_directories(pa_dsp PUBLIC include)
if(MSVC)
    target_compile_options(pa_dsp PRIVATE /W4 /O2 /utf-8 /permissive-)
else()
    target_compile_options(pa_dsp PRIVATE -Wall -Wextra -O2)
endif()

# ---------------------------------------------------------------------------
# Platform Audio Library (Windows WASAPI / Linux ALSA)
# ---------------------------------------------------------------------------
if(WIN32)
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
else()
    find_package(ALSA REQUIRED)
    find_package(Threads REQUIRED)
    add_library(pa_audio STATIC
        src/audio/linux/AudioDeviceManager_Alsa.cpp
        src/audio/linux/AudioInput_Alsa.cpp
        src/audio/linux/AudioOutput_Alsa.cpp
    )
    target_include_directories(pa_audio PUBLIC include ${ALSA_INCLUDE_DIRS})
    target_link_libraries(pa_audio PUBLIC pa_dsp ${ALSA_LIBRARIES} Threads::Threads)
    target_compile_options(pa_audio PRIVATE -Wall -Wextra -O2)
endif()

# ---------------------------------------------------------------------------
# Main Desktop Application (Qt 6 Widgets)
# ---------------------------------------------------------------------------
set(PA_UPDATER_SRC src/core/HotSwapUpdater_Linux.cpp)
set(PA_PLATFORM_RESOURCES "")
if(WIN32)
    set(PA_UPDATER_SRC src/core/HotSwapUpdater.cpp)
    set(PA_PLATFORM_RESOURCES resources/app.rc)
endif()

qt_add_executable(PAAnalyzer WIN32
    src/main.cpp
    src/core/Configuration.cpp
    src/core/AudioEngine.cpp
    src/core/RemoteWebServer.cpp
    ${PA_UPDATER_SRC}
    src/core/TraceManager.cpp
    src/ui/Theme.cpp
    src/ui/LevelMeterWidget.cpp
    src/ui/ChartBoxZoom.cpp
    src/ui/ChartRulerGuides.cpp
    src/ui/SpectrumWidget.cpp
    src/ui/SpectrogramWidget.cpp
    src/ui/SplHudWidget.cpp
    src/ui/DecibelMeterWidget.cpp
    src/ui/AboutUpdateDialog.cpp
    src/ui/PaAlignmentAssistantDialog.cpp
    src/ui/OsmLabDialog.cpp
    src/ui/SettingsDialog.cpp
    src/ui/MainWindow.cpp

    include/pa_analyzer/core/RemoteWebServer.hpp
    include/pa_analyzer/ui/LevelMeterWidget.hpp
    include/pa_analyzer/ui/ChartBoxZoom.hpp
    include/pa_analyzer/ui/ChartRulerGuides.hpp
    include/pa_analyzer/ui/SpectrumWidget.hpp
    include/pa_analyzer/ui/SpectrogramWidget.hpp
    include/pa_analyzer/ui/SplHudWidget.hpp
    include/pa_analyzer/ui/DecibelMeterWidget.hpp
    include/pa_analyzer/ui/AboutUpdateDialog.hpp
    include/pa_analyzer/ui/PaAlignmentAssistantDialog.hpp
    include/pa_analyzer/ui/OsmLabDialog.hpp
    include/pa_analyzer/ui/SettingsDialog.hpp
    include/pa_analyzer/ui/MainWindow.hpp

    resources/resources.qrc
    ${PA_PLATFORM_RESOURCES}
)
target_include_directories(PAAnalyzer PRIVATE include)
target_link_libraries(PAAnalyzer PRIVATE
    pa_audio
    pa_dsp
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
)

if(WIN32)
    target_link_libraries(PAAnalyzer PRIVATE winhttp bcrypt)
    if(MSVC)
        target_compile_options(PAAnalyzer PRIVATE /W4 /O2 /utf-8 /permissive-)
        target_link_options(PAAnalyzer PRIVATE
            "/STACK:4194304"
            "/MANIFEST:EMBED"
            "/MANIFESTUAC:NO"
            "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/resources/app.manifest"
        )
    endif()

    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "C:/Qt/6.8.3/msvc2022_64/bin")
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET PAAnalyzer POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                --release
                --no-translations
                "$<TARGET_FILE:PAAnalyzer>"
            COMMENT "Deploying Qt 6 runtime DLLs beside build/PAAnalyzer.exe"
        )
    endif()
else()
    set_target_properties(PAAnalyzer PROPERTIES OUTPUT_NAME "pa-analyzer")
    target_compile_options(PAAnalyzer PRIVATE -Wall -Wextra -O2)

    # Linux install rules & Debian (.deb) packaging via CPack
    install(TARGETS PAAnalyzer RUNTIME DESTINATION bin)
    install(FILES resources/pa-analyzer.desktop DESTINATION share/applications)
    install(FILES resources/pa_analyzer.png DESTINATION share/icons/hicolor/256x256/apps RENAME pa-analyzer.png)
    install(FILES LICENSE README.md docs/TECHNICAL_LIMITATIONS.md DESTINATION share/doc/pa-analyzer)

    set(CPACK_GENERATOR "DEB")
    set(CPACK_PACKAGE_NAME "pa-analyzer")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGE_CONTACT "Leandro Pinheiro <leandrop2103@users.noreply.github.com>")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Analisador de Espectro FFT, RTA, Transfer Function H1(f) e Monitor SPL/Leq para PA")
    set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
    set(CPACK_DEBIAN_PACKAGE_SECTION "sound")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_FILE_NAME "pa-analyzer_${PROJECT_VERSION}_amd64.deb")
    include(CPack)
endif()

# ---------------------------------------------------------------------------
# Automated Unit & Validation Tests (CTest)
# ---------------------------------------------------------------------------
enable_testing()
add_executable(pa_tests
    tests/pa_tests.cpp
    ${PA_UPDATER_SRC}
    src/ui/ChartBoxZoom.cpp
    src/ui/ChartRulerGuides.cpp
    src/core/TraceManager.cpp
)
target_include_directories(pa_tests PRIVATE include)
target_link_libraries(pa_tests PRIVATE pa_audio pa_dsp Qt6::Core Qt6::Gui)
if(WIN32)
    target_link_libraries(pa_tests PRIVATE winhttp bcrypt)
    if(MSVC)
        target_compile_options(pa_tests PRIVATE /W4 /O2 /utf-8 /permissive-)
    endif()
else()
    target_compile_options(pa_tests PRIVATE -Wall -Wextra -O2)
endif()
add_test(NAME pa_unit_tests COMMAND pa_tests)
