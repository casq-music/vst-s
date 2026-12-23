cmake_minimum_required(VERSION 3.22)

project(Pulse VERSION 1.0.0)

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
juce_add_plugin(Pulse
    COMPANY_NAME "CASQ"
    IS_SYNTH TRUE                      # instrumento: se carga en una pista MIDI
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    PLUGIN_MANUFACTURER_CODE Casq      # 4 letras, al menos una mayúscula
    PLUGIN_CODE Puls                   # 4 letras, exactamente una mayúscula
    VST3_CATEGORIES Instrument Drum
    FORMATS VST3 Standalone            # VST3 para Live + una app independiente para probar
    PRODUCT_NAME "Pulse"
    COPY_PLUGIN_AFTER_BUILD FALSE)     # la copia a la carpeta VST3 la haces tú (ver README)

target_sources(Pulse
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/Dsp/DrumEngine.h
        Source/UI/Theme.h
        Source/UI/PulseLookAndFeel.cpp
        Source/UI/PulseLookAndFeel.h
        Source/UI/Knob.cpp
        Source/UI/Knob.h
        Source/UI/Pads.cpp
        Source/UI/Pads.h
        Source/UI/Physical.h
        ../Common/CasqStyle.h
        ../Common/PresetManager.cpp
        ../Common/PresetManager.h
        ../Common/PresetBar.cpp
        ../Common/PresetBar.h)

target_include_directories(Pulse PRIVATE Source ../Common)

target_compile_definitions(Pulse
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Pulse
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
