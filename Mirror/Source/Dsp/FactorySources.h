#pragma once

#include <string>
#include <vector>

namespace mirror
{

// Sonidos de origen generados por el propio plugin (para los presets de fábrica):
// así Mirror suena apenas se abre, sin depender de samples externos.
struct FactorySource
{
    const char* name;
    const char* description;
};

const std::vector<FactorySource>& factorySources();

// Genera el sonido (mono) a la frecuencia de muestreo dada. Vacío si el nombre no existe.
std::vector<float> generateFactorySource (const std::string& name, double sampleRate);

constexpr double kFactoryRate = 44100.0;

} // namespace mirror
