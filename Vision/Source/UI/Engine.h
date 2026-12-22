#pragma once

#include "../PluginProcessor.h"
#include "../Dsp/Analysis.h"

#include <vector>

namespace vision::ui
{

// Lado de la interfaz: lee las muestras del procesador una vez por cuadro y comparte un espectro
// estéreo entre los módulos que lo necesitan (se calcula solo si alguno lo pide).
class Engine
{
public:
    explicit Engine (VisionProcessor& p) : proc (p) {}

    // Una vez por cuadro. dt en segundos desde el cuadro anterior.
    void pull (double dtSeconds, int qualityIndex);

    double sampleRate() const noexcept { return fs; }
    int quality() const noexcept { return q; }               // 0 Low .. 3 Ultra
    double dt() const noexcept { return frameDt; }
    uint64_t total() const noexcept { return totalSamples; }

    // Las últimas n muestras (n <= ~200000)
    void latest (int n, float* l, float* r) const;
    // n muestras que terminan en el índice absoluto endIndex. false si ya no están en el búfer.
    bool endingAt (uint64_t endIndex, int n, float* l, float* r) const;

    // Muestras nuevas desde el cuadro anterior (máximo 1 s)
    const std::vector<float>& newLeft() const noexcept { return newL; }
    const std::vector<float>& newRight() const noexcept { return newR; }

    // Espectro compartido de este cuadro (tamaño según calidad: 2048 / 4096 / 8192 / 16384)
    const StereoSpectrum& spectrum();
    int spectrumSize() const noexcept { return 2048 << q; }

    VisionProcessor& processor() noexcept { return proc; }

private:
    VisionProcessor& proc;
    double fs = 48000.0, frameDt = 1.0 / 60.0;
    int q = 2;
    uint64_t totalSamples = 0, lastRead = 0;
    std::vector<float> newL, newR, tmpL, tmpR;
    StereoSpectrum spec;
    bool specFresh = false;
};

} // namespace vision::ui
