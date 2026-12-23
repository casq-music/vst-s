#pragma once

#include "Fft.h"

#include <array>
#include <cstdint>
#include <vector>

// Análisis para los módulos de Vision (sin JUCE, para poder probarlo).
namespace vision
{

//==============================================================================
// FFT estéreo: L y R en una sola FFT compleja. Entrega potencias por bin de L, R, Mid ((L+R)/2),
// Side ((L-R)/2) y la correlación cruzada (Re L·R*). Escala: un seno de amplitud A da A² en su bin.
class StereoSpectrum
{
public:
    void setSize (int fftSize);
    int size() const noexcept { return n; }

    // left/right: las últimas fftSize muestras, en orden
    void compute (const float* left, const float* right);

    std::vector<float> powL, powR, powM, powS, cross;      // n/2 + 1 bins

private:
    int n = 0;
    Fft fft;
    std::vector<float> window, re, im;
    float norm = 1.0f;
};

//==============================================================================
// Ancho estéreo y correlación por bandas logarítmicas
struct StereoBand
{
    float lowHz = 0.0f, highHz = 0.0f;
    float width = 0.0f;              // 0 = mono, 0,5 = sin correlación, 1 = todo Side
    float correlation = 1.0f;        // -1..1
    float level = 0.0f;              // potencia (L+R)/2
};

std::vector<StereoBand> computeStereoBands (const StereoSpectrum& s, double sampleRate, int numBands,
                                            float lowHz = 20.0f, float highHz = 20000.0f);

//==============================================================================
// Detector de afinación (YIN) sobre una señal mono. Pensado para bajos y voces: 25 Hz - 2 kHz.
struct PitchResult
{
    float frequency = 0.0f;          // 0 = sin nota clara
    float clarity = 0.0f;            // 0..1
    int midiNote = -1;
    float cents = 0.0f;              // desviación respecto a la nota más cercana
};

class PitchDetector
{
public:
    PitchResult detect (const float* mono, int numSamples, double sampleRate);

private:
    std::vector<float> dec, diff;
};

// Cromagrama: energía de cada nota (C..B) a partir de la potencia del espectro. Normalizado a 0..1.
std::array<float, 12> computeChroma (const std::vector<float>& power, double sampleRate, int fftSize,
                                     float lowHz = 30.0f, float highHz = 5000.0f);

const char* noteName (int midiNote);

// Tonalidad estimada (Krumhansl-Schmuckler) a partir de un cromagrama acumulado
struct KeyEstimate
{
    int tonic = -1;                  // 0 = C .. 11 = B, -1 = sin datos
    bool minor = false;
    float confidence = 0.0f;         // correlación 0..1
};
KeyEstimate estimateKey (const std::array<float, 12>& chroma);

//==============================================================================
// Paleta CASQ: verde #61FFBD, morado #BD61FF, rosa #FF61BD, amarillo #FFE861, celeste #61D4FF, blanco
namespace palette
{
    constexpr uint32_t green  = 0xff61ffbd;
    constexpr uint32_t violet = 0xffbd61ff;
    constexpr uint32_t pink   = 0xffff61bd;
    constexpr uint32_t yellow = 0xffffe861;
    constexpr uint32_t sky    = 0xff61d4ff;
    constexpr uint32_t white  = 0xfff4f6ff;

    // Color por frecuencia (t = 0 graves .. 1 agudos): celeste - verde - amarillo - rosa - morado
    uint32_t frequency (float t) noexcept;
    // Mapa de calor del espectrograma (t = 0 silencio .. 1 máximo)
    // style 0 "CASQ Heat": negro azulado - morado - rosa - amarillo - blanco
    // style 1 "CASQ Spectrum": negro - celeste - verde - amarillo - rosa - blanco
    // style 2 "Mono": negro - verde - blanco
    uint32_t heat (float t, int style) noexcept;
    uint32_t mix (uint32_t a, uint32_t b, float t) noexcept;
}

} // namespace vision
