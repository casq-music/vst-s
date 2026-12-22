cmake_minimum_required(VERSION 3.22)

project(Vision VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Opción para probar SOLO el motor de análisis (sin JUCE, rápido):
#   cmake -B build-test -DVISION_BUILD_TESTS=ON
if(VISION_BUILD_TESTS)
    add_executable(vision_dsp_test tests/dsp_test.cpp Source/Dsp/Analysis.cpp Source/Dsp/Loudness.cpp)
    target_include_directories(vision_dsp_test PRIVATE Source)
    return()
endif()

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Vision
    COMPANY_NAME "CASQ"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq
    PLUGIN_CODE Visn
    VST3_CATEGORIES Fx Analyzer
    FORMATS VST3 Standalone
    PRODUCT_NAME "Vision"
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Vision
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/Dsp/Analysis.cpp
        Source/Dsp/Analysis.h
        Source/Dsp/Fft.h
        Source/Dsp/Loudness.cpp
        Source/Dsp/Loudness.h
        Source/UI/Theme.h
        Source/UI/VisionLookAndFeel.cpp
        Source/UI/VisionLookAndFeel.h
        Source/UI/Engine.cpp
        Source/UI/Engine.h
        Source/UI/Modules.h
        Source/UI/ModulesA.cpp
        Source/UI/ModulesB.cpp
        Source/UI/Visualizer.cpp
        ../Common/PresetManager.cpp
        ../Common/PresetManager.h
        ../Common/PresetBar.cpp
        ../Common/PresetBar.h)

target_include_directories(Vision PRIVATE Source ../Common)

target_compile_definitions(Vision
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Vision
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
