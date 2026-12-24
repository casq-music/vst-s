cmake_minimum_required(VERSION 3.22)

project(Balance VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Para probar SOLO el motor de correccion (sin JUCE, rapido):
#   cmake -B build-test -DBALANCE_BUILD_TESTS=ON
#   cmake --build build-test --config Release
if(BALANCE_BUILD_TESTS)
    add_executable(balance_dsp_test tests/dsp_test.cpp Source/Dsp/FilterDesigner.cpp)
    target_include_directories(balance_dsp_test PRIVATE Source)
    target_compile_definitions(balance_dsp_test PRIVATE BALANCE_PRESET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/Presets")
    return()
endif()

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON
    PATCH_COMMAND ${CMAKE_COMMAND} -DJUCE_SRC=<SOURCE_DIR> -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/PatchJuceWasapi.cmake
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Balance
    COMPANY_NAME "CASQ"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq
    PLUGIN_CODE Blnc
    FORMATS VST3 Standalone
    PRODUCT_NAME "Balance"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/BalanceIcon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Resources/BalanceIcon.png"
    COPY_PLUGIN_AFTER_BUILD FALSE)

# Los presets de la carpeta Presets/ se compilan DENTRO del plugin
file(GLOB BALANCE_PRESET_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/Presets/*.json)
juce_add_binary_data(BalancePresets SOURCES ${BALANCE_PRESET_FILES})

target_sources(Balance
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/PresetLibrary.cpp
        Source/PresetLibrary.h
        Source/Dsp/FilterDesigner.cpp
        Source/Dsp/FilterDesigner.h
        Source/UI/Theme.h
        Source/UI/BalanceLookAndFeel.cpp
        Source/UI/BalanceLookAndFeel.h
        Source/UI/Knob.cpp
        Source/UI/Knob.h
        Source/UI/ResponseGraph.cpp
        Source/UI/ResponseGraph.h)

target_include_directories(Balance PRIVATE Source ../Common)

target_compile_definitions(Balance
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Balance
    PRIVATE
        BalancePresets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# La versión Standalone es "Balance.exe": una app que corrige lo que llega por una entrada
# (un cable de audio virtual con la salida de Ableton) para que nunca quede en una exportación.
target_sources(Balance_Standalone PRIVATE Source/StandaloneApp.cpp)
target_include_directories(Balance_Standalone PRIVATE Source ../Common)
target_compile_definitions(Balance_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
