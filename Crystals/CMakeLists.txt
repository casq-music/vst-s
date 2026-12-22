cmake_minimum_required(VERSION 3.22)

project(Crystals VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Opción para probar SOLO el motor de audio (sin JUCE, rápido):
#   cmake -B build-test -DCRYSTALS_BUILD_TESTS=ON
#   cmake --build build-test --config Release
if(CRYSTALS_BUILD_TESTS)
    add_executable(crystals_dsp_test tests/dsp_test.cpp Source/Dsp/ResonatorBank.cpp)
    target_include_directories(crystals_dsp_test PRIVATE Source)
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

juce_add_plugin(Crystals
    COMPANY_NAME "CASQ"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq
    PLUGIN_CODE Crys
    FORMATS VST3 Standalone
    PRODUCT_NAME "Crystals"
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Crystals
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/Scales.h
        Source/Dsp/ResonatorBank.cpp
        Source/Dsp/ResonatorBank.h
        Source/UI/Theme.h
        Source/UI/CrystalsLookAndFeel.cpp
        Source/UI/CrystalsLookAndFeel.h
        Source/UI/Widgets.cpp
        Source/UI/Widgets.h
        Source/UI/SpectrumView.cpp
        Source/UI/SpectrumView.h
        ../Common/PresetManager.cpp
        ../Common/PresetManager.h
        ../Common/PresetBar.cpp
        ../Common/PresetBar.h
        ../Common/CrystalsLink.h)

target_include_directories(Crystals PRIVATE Source ../Common)

target_compile_definitions(Crystals
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Crystals
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
