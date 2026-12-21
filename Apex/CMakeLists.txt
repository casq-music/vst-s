cmake_minimum_required(VERSION 3.22)

project(Apex VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Para probar SOLO el motor de audio (sin JUCE, rapido):
#   cmake -B build-test -DAPEX_BUILD_TESTS=ON
#   cmake --build build-test --config Release
set(APEX_DSP_SOURCES
    Source/Dsp/Core.h
    Source/Dsp/Modules.h
    Source/Dsp/ModulesCore.cpp
    Source/Dsp/ModulesModern.cpp
    Source/Dsp/ModulesVintage.cpp
    Source/Dsp/Chain.h
    Source/Dsp/Chain.cpp)

if(APEX_BUILD_TESTS)
    add_executable(apex_dsp_test tests/dsp_test.cpp ${APEX_DSP_SOURCES})
    target_include_directories(apex_dsp_test PRIVATE Source)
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

juce_add_plugin(Apex
    COMPANY_NAME "CASQ"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq
    PLUGIN_CODE Apxm
    FORMATS VST3 Standalone
    PRODUCT_NAME "Apex"
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Apex
    PRIVATE
        ${APEX_DSP_SOURCES}
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/UI/Theme.h
        Source/UI/ApexLookAndFeel.cpp
        Source/UI/ApexLookAndFeel.h
        Source/UI/Knob.cpp
        Source/UI/Knob.h
        Source/UI/Analyzer.cpp
        Source/UI/Analyzer.h
        Source/UI/ChainStrip.cpp
        Source/UI/ChainStrip.h
        Source/UI/ModulePanel.cpp
        Source/UI/ModulePanel.h
        Source/UI/ModuleVisual.cpp
        Source/UI/ModuleVisual.h
        ../Common/PresetManager.cpp
        ../Common/PresetManager.h
        ../Common/PresetBar.cpp
        ../Common/PresetBar.h)

target_include_directories(Apex PRIVATE Source ../Common)

target_compile_definitions(Apex
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Apex
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
