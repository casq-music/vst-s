cmake_minimum_required(VERSION 3.22)

project(MixPal VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Opción para probar SOLO el motor (sin JUCE, rápido):
#   cmake -B build-test -DMIXPAL_BUILD_TESTS=ON
#   cmake --build build-test --config Release
if(MIXPAL_BUILD_TESTS)
    add_executable(mixpal_dsp_test tests/dsp_test.cpp
        Source/Dsp/Assistant.cpp Source/Dsp/Chain.cpp Source/Dsp/Hub.cpp Source/Dsp/Profiles.cpp
        Source/Dsp/Registry.cpp Source/Dsp/Spectrum.cpp)
    target_include_directories(mixpal_dsp_test PRIVATE Source)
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

juce_add_plugin(MixPal
    COMPANY_NAME "CASQ"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq
    PLUGIN_CODE Mxpl
    VST3_CATEGORIES Fx Analyzer EQ
    FORMATS VST3 Standalone
    PRODUCT_NAME "MixPal"
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(MixPal
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/Dsp/Assistant.cpp
        Source/Dsp/Assistant.h
        Source/Dsp/Chain.cpp
        Source/Dsp/Chain.h
        Source/Dsp/Fft.h
        Source/Dsp/Filters.h
        Source/Dsp/Hub.cpp
        Source/Dsp/Hub.h
        Source/Dsp/Loudness.h
        Source/Dsp/Profiles.cpp
        Source/Dsp/Profiles.h
        Source/Dsp/Registry.cpp
        Source/Dsp/Registry.h
        Source/Dsp/Spectrum.cpp
        Source/Dsp/Spectrum.h
        Source/UI/Theme.h
        Source/UI/MixPalLookAndFeel.cpp
        Source/UI/MixPalLookAndFeel.h
        Source/UI/Widgets.cpp
        Source/UI/Widgets.h
        Source/UI/Views.cpp
        Source/UI/Views.h)

target_include_directories(MixPal PRIVATE Source ../Common)

target_compile_definitions(MixPal
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(MixPal
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
