#pragma once

// Cadena de módulos de Apex: una instancia de cada módulo del registro; se procesan en el orden
// que pide el usuario. El bypass de cada módulo hace un fundido de 20 ms entre la señal procesada
// y la original retrasada (misma latencia), así no hay clics ni saltos de tiempo.

#include <memory>
#include <vector>

#include "Modules.h"

namespace apex
{

class Chain
{
public:
    Chain();

    void prepare (double sampleRate, int maxBlock);
    void reset();

    int numModules() const noexcept { return (int) slots.size(); }
    Module& module (int index) { return *slots[(size_t) index].module; }

    void setParams (int index, const float* values) { slots[(size_t) index].module->setParams (values); }
    void setBypassed (int index, bool b) noexcept { slots[(size_t) index].bypassed = b; }
    void setWet (int index, float wet01) noexcept { slots[(size_t) index].wetTarget = std::clamp (wet01, 0.0f, 1.0f); }

    // Punto de escucha: copia la salida de un módulo (para el vectorscopio). -1 = ninguno.
    void setTap (int moduleIndex) noexcept { tapModule = moduleIndex; }
    int getTapCount() const noexcept { return tapCount; }
    const float* getTapLeft() const noexcept { return tapL.data(); }
    const float* getTapRight() const noexcept { return tapR.data(); }

    // Procesa en orden 'order[0..count)'. Los módulos que no están en la lista no se procesan.
    void process (float* left, float* right, int numSamples, const int* order, int count);

    // Señal seca para el Dry/Wet general: recibe el mismo retardo y la misma fase que la cadena
    // (sin el efecto), así la mezcla general tampoco produce filtro peine. Llamar con el mismo orden.
    void processDryPath (float* left, float* right, int numSamples, const int* order, int count);

    // Latencia total de una cadena (los módulos en bypass mantienen su latencia)
    int latencyOf (const int* order, int count) const;

private:
    struct Slot
    {
        std::unique_ptr<Module> module;
        bool bypassed = false;
        float mix = 1.0f;                   // 1 = procesado, 0 = bypass (fundido)
        float wet = 1.0f, wetTarget = 1.0f; // dry/wet del módulo (suavizado)
        Delay dryL, dryR;              // Dry/Wet del módulo
        Delay pathL, pathR;            // camino seco del Dry/Wet general
    };

    std::vector<Slot> slots;
    std::vector<float> scratchL, scratchR, tapL, tapR, dryBufL, dryBufR;
    int tapModule = -1, tapCount = 0;
    double fs = 48000.0;
    float fadeStep = 0.001f;
};

} // namespace apex
