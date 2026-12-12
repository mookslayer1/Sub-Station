cmake_minimum_required(VERSION 3.22)

# Universal binary on macOS (Apple Silicon + Intel). Must be set before project().
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
endif()

project(SubStation VERSION 1.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE: use a local checkout if given (-DSJAM_JUCE_PATH=/path/to/JUCE),
# otherwise download it automatically.
# ---------------------------------------------------------------------------
set(SJAM_JUCE_PATH "" CACHE PATH "Optional path to a local JUCE checkout")

if(SJAM_JUCE_PATH)
    add_subdirectory(${SJAM_JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

if(APPLE)
    set(SJAM_FORMATS VST3 AU)
else()
    set(SJAM_FORMATS VST3)
endif()

option(SJAM_BUILD_PLUGIN "Build the plug-in" ON)

set(SJAM_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Parameters.cpp
    Source/Graph.cpp)

set(SJAM_DEFINES
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

# Headless Linux boxes (CI / testing) often lack the optional X11 extension headers.
if(UNIX AND NOT APPLE)
    list(APPEND SJAM_DEFINES JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XRENDER=0 JUCE_USE_XCURSOR=0)
endif()

if(SJAM_BUILD_PLUGIN)
    juce_add_plugin(SubStation
        COMPANY_NAME                "SJAM Audio"
        COMPANY_WEBSITE             "https://github.com/mookslayer1"
        BUNDLE_ID                   "com.sjamaudio.substation"
        PLUGIN_MANUFACTURER_CODE    Sjam
        PLUGIN_CODE                 SbSt
        PRODUCT_NAME                "Sub Station"
        DESCRIPTION                 "Two-band bass strip: split sub/mid with notes, overtones, opto/FET comp, drive and master EQ"
        FORMATS                     ${SJAM_FORMATS}
        IS_SYNTH                    FALSE
        NEEDS_MIDI_INPUT            FALSE
        NEEDS_MIDI_OUTPUT           FALSE
        IS_MIDI_EFFECT              FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        VST3_CATEGORIES             Fx EQ Dynamics
        AU_MAIN_TYPE                kAudioUnitType_Effect
        COPY_PLUGIN_AFTER_BUILD     TRUE)

    target_sources(SubStation PRIVATE ${SJAM_SOURCES})
    target_include_directories(SubStation PRIVATE Source)
    target_compile_definitions(SubStation PUBLIC ${SJAM_DEFINES} JUCE_VST3_CAN_REPLACE_VST2=0)

    target_link_libraries(SubStation
        PRIVATE
            juce::juce_audio_processors
            juce::juce_dsp
            juce::juce_gui_basics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

# ---------------------------------------------------------------------------
# Optional offline DSP tests: cmake -DSJAM_BUILD_TESTS=ON ...
# ---------------------------------------------------------------------------
option(SJAM_BUILD_TESTS "Build the offline DSP test runner" OFF)

if(SJAM_BUILD_TESTS)
    juce_add_console_app(SubStationTests PRODUCT_NAME "SubStationTests")
    target_sources(SubStationTests PRIVATE Tests/TestMain.cpp ${SJAM_SOURCES})
    target_include_directories(SubStationTests PRIVATE Source)
    target_compile_definitions(SubStationTests PRIVATE ${SJAM_DEFINES} JucePlugin_Name="Sub Station" JucePlugin_VersionString="${PROJECT_VERSION}")
    target_link_libraries(SubStationTests PRIVATE
        juce::juce_audio_processors
        juce::juce_dsp
        juce::juce_gui_basics
        juce::juce_recommended_config_flags)
endif()
