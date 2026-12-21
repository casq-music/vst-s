#pragma once

#include "Model.h"

#include <atomic>
#include <memory>
#include <vector>

namespace mirror
{

// Seguimiento de altura (YIN) usado por el análisis y por la detección automática.
struct PitchTrack
{
    double hopSeconds = 0.01;
    std::vector<float> f0;      // Hz (0 = sin dato)
    std::vector<float> aper;    // aperiodicidad (0 = tono puro, 1 = ruido)
    std::vector<float> rms;
};

PitchTrack trackPitch (const std::vector<float>& x, double sampleRate, double hopSeconds = 0.01,
                       double minHz = 30.0, double maxHz = 2000.0);

// Rasgos del sample para la detección automática del tipo de sonido
struct SourceFeatures
{
    double voicedFraction = 0.0;    // parte del sonido con altura clara
    double peakiness = 0.0;         // energía concentrada en picos estables (campanas)
    double attackDecay = 0.0;       // 1 = ataque rápido y caída fuerte (percusión)
    double duration = 0.0;
    double medianF0 = 0.0;
    double harmonicity = 1.0;       // 1 = picos en múltiplos enteros de f0; bajo = inarmónico
    double pitchSweep = 0.0;        // semitonos que cae la altura al inicio (bombos)
};

SourceFeatures measureFeatures (const std::vector<float>& x, double sampleRate, const PitchTrack& pitch);
SourceType detectType (const SourceFeatures& f);

// Analiza el audio (mono) y crea el modelo para el sintetizador.
// "cancel" permite abortar el análisis si el usuario carga otra cosa mientras tanto.
// Devuelve nullptr si se canceló o si el audio está vacío.
std::shared_ptr<Model> analyze (std::vector<float> mono, double sampleRate, SourceType requested,
                                Quality quality, const std::atomic<bool>* cancel = nullptr);

// Duración máxima que se analiza (el resto se descarta)
constexpr double kMaxSeconds = 30.0;

} // namespace mirror
