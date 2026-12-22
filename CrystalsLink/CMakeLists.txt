cmake_minimum_required(VERSION 3.22)

project(CrystalsLink VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Descarga JUCE automáticamente desde GitHub la primera vez que configuras el proyecto.
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON
)
FetchContent_MakeAvailable(JUCE)

# Instrumento "mudo" para una pista MIDI de Live: pasa las notas a Crystals
juce_add_plugin(CrystalsLink
    COMPANY_NAME "CASQ"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq
    PLUGIN_CODE Crlk
    VST3_CATEGORIES Instrument
    FORMATS VST3 Standalone
    PRODUCT_NAME "Crystals Link"
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(CrystalsLink
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/UI/Theme.h
        Source/UI/CrystalsLookAndFeel.cpp
        Source/UI/CrystalsLookAndFeel.h
        Source/UI/Widgets.cpp
        Source/UI/Widgets.h
        ../Common/CrystalsLink.h)

target_include_directories(CrystalsLink PRIVATE Source ../Common)

target_compile_definitions(CrystalsLink
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(CrystalsLink
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
