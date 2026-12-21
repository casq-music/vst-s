cmake_minimum_required(VERSION 3.22)

project(Mirror VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Opción para probar SOLO el motor de audio (sin JUCE, rápido):
#   cmake -B build-test -DMIRROR_BUILD_TESTS=ON
#   cmake --build build-test --config Release
if(MIRROR_BUILD_TESTS)
    add_executable(mirror_dsp_test tests/dsp_test.cpp
        Source/Dsp/Analyzer.cpp Source/Dsp/Synth.cpp Source/Dsp/FactorySources.cpp)
    target_include_directories(mirror_dsp_test PRIVATE Source)
    return()
endif()

# Descarga JUCE automáticamente desde GitHub la primera vez que configuras el proyecto.
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Mirror
    COMPANY_NAME "CASQ"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq
    PLUGIN_CODE Mirr
    VST3_CATEGORIES Instrument Synth
    FORMATS VST3 Standalone
    PRODUCT_NAME "Mirror"
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Mirror
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/Dsp/Analyzer.cpp
        Source/Dsp/Analyzer.h
        Source/Dsp/FactorySources.cpp
        Source/Dsp/FactorySources.h
        Source/Dsp/Fft.h
        Source/Dsp/Model.h
        Source/Dsp/Synth.cpp
        Source/Dsp/Synth.h
        Source/UI/Theme.h
        Source/UI/MirrorLookAndFeel.cpp
        Source/UI/MirrorLookAndFeel.h
        Source/UI/Widgets.cpp
        Source/UI/Widgets.h
        Source/UI/SourceView.cpp
        Source/UI/SourceView.h
        ../Common/PresetManager.cpp
        ../Common/PresetManager.h
        ../Common/PresetBar.cpp
        ../Common/PresetBar.h)

target_include_directories(Mirror PRIVATE Source ../Common)

target_compile_definitions(Mirror
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_FLAC=1
        JUCE_USE_OGGVORBIS=1)

target_link_libraries(Mirror
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
