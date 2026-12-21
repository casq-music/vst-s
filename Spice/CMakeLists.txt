cmake_minimum_required(VERSION 3.22)

project(Spice VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Descarga JUCE automáticamente desde GitHub la primera vez que configuras el proyecto.
# Para actualizar JUCE más adelante, cambia el número de GIT_TAG.
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW ON
)
FetchContent_MakeAvailable(JUCE)

# Define el plugin: nombre, tipo y formatos que se generan.
juce_add_plugin(Spice
    COMPANY_NAME "CASQ"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq      # 4 letras, al menos una mayúscula
    PLUGIN_CODE Spic                   # 4 letras, exactamente una mayúscula
    FORMATS VST3 Standalone            # VST3 para Live + una app independiente para probar
    PRODUCT_NAME "Spice"
    COPY_PLUGIN_AFTER_BUILD FALSE)     # la copia a la carpeta VST3 la haces tú (ver README)

target_sources(Spice
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/UI/Theme.h
        Source/UI/SpiceLookAndFeel.cpp
        Source/UI/SpiceLookAndFeel.h
        Source/UI/Knob.cpp
        Source/UI/Knob.h
        Source/UI/CurveView.cpp
        Source/UI/CurveView.h
        Source/Dsp/Shapers.h
        ../Common/PresetManager.cpp
        ../Common/PresetManager.h
        ../Common/PresetBar.cpp
        ../Common/PresetBar.h)

target_include_directories(Spice PRIVATE Source ../Common)

target_compile_definitions(Spice
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Spice
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
