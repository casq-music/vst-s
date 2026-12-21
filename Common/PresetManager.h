#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <utility>
#include <vector>

// Sistema de presets compartido por los plugins CASQ.
//
//   - "Init": todos los parámetros a su valor por defecto
//   - Presets de fábrica: definidos en el código de cada plugin
//   - Presets del usuario: archivos .xml en %APPDATA%\CASQ\<Plugin>\Presets
//
// El nombre del preset actual se guarda dentro del estado del plugin (se recuerda con el set de Live).
namespace casq
{

struct FactoryPreset
{
    juce::String name;
    std::vector<std::pair<juce::String, float>> values;    // id del parámetro -> valor real (no normalizado)
    std::vector<std::pair<juce::String, juce::String>> extras {};   // propiedades extra del estado (ej. la cadena de Apex)
};

class PresetManager
{
public:
    enum class Kind { init, factory, user };

    struct Entry
    {
        juce::String name;
        Kind kind = Kind::init;
        int index = 0;          // posición dentro de los de fábrica
    };

    // extraDefaults: propiedades del estado (no son parámetros) que también se guardan en los presets,
    // con su valor para "Init". Ej.: la cadena de módulos de Apex.
    PresetManager (juce::AudioProcessorValueTreeState& state, const juce::String& pluginName,
                   std::vector<FactoryPreset> factoryPresets,
                   std::vector<std::pair<juce::String, juce::String>> extraDefaults = {});

    juce::File getFolder() const;

    // Lista completa: Init, fábrica, usuario (relee la carpeta)
    std::vector<Entry> getEntries() const;

    void load (const Entry& entry);
    bool saveUser (const juce::String& name);              // crea o sobrescribe
    bool deleteUser (const juce::String& name);
    bool userPresetExists (const juce::String& name) const;
    static bool isValidName (const juce::String& name);

    juce::String getCurrentName() const;
    Kind getCurrentKind() const;

private:
    void setCurrent (const juce::String& name, Kind kind);
    void setParameter (juce::RangedAudioParameter& p, float normalisedValue);
    juce::File fileFor (const juce::String& name) const;

    juce::AudioProcessorValueTreeState& apvts;
    juce::String plugin;
    std::vector<FactoryPreset> factory;
    std::vector<std::pair<juce::String, juce::String>> extras;
};

} // namespace casq
