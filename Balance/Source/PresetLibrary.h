#pragma once

#include <juce_core/juce_core.h>
#include <vector>

#include "Dsp/FilterDesigner.h"

// Un preset = la desviación de un audífono respecto a su objetivo (medida - objetivo, en dB),
// para el canal izquierdo y el derecho, sobre una misma lista de frecuencias.
struct HeadphonePreset
{
    juce::String name, category, source, note;
    bool builtIn = true;
    balance::Curve left, right;
};

// Carga los presets integrados (compilados dentro del plugin) y los de la carpeta del usuario.
// Se usa SOLO desde el hilo de mensajes (o bajo el bloqueo del procesador).
class PresetLibrary
{
public:
    void reload();

    const std::vector<HeadphonePreset>& all() const noexcept { return presets; }
    const HeadphonePreset* find (const juce::String& name) const;     // los del usuario ganan a los integrados
    const juce::String& getReport() const noexcept { return report; }  // avisos de archivos que no se pudieron leer

    // %APPDATA%\CASQ\Balance\Presets en Windows
    static juce::File getUserFolder();

    static bool parse (const juce::String& jsonText, const juce::String& fallbackName,
                       HeadphonePreset& out, juce::String& error);

private:
    std::vector<HeadphonePreset> presets;
    juce::String report;
};
