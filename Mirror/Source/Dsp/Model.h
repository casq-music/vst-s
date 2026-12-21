#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mirror
{

// Qué tipo de sonido es el sample (lo indica el usuario al cargarlo, o "Auto").
enum class SourceType : int { Auto = 0, Tonal, Bell, Voice, Drums, Texture, count };

// Calidad de la recreación: más calidad = más detalle y más CPU.
enum class Quality : int { Eco = 0, Normal, High, Ultra, count };

// Motor con que se recrea el sonido
enum class Engine : int { Additive = 0, Spectral };

inline const char* sourceTypeName (int t)
{
    static const char* const names[] = { "Auto", "Tonal", "Bell", "Voice", "Drums", "Texture" };
    return (t >= 0 && t < (int) SourceType::count) ? names[t] : "?";
}

inline const char* qualityName (int q)
{
    static const char* const names[] = { "Eco", "Normal", "High", "Ultra" };
    return (q >= 0 && q < (int) Quality::count) ? names[q] : "?";
}

inline Engine engineFor (SourceType t)
{
    return (t == SourceType::Drums || t == SourceType::Texture) ? Engine::Spectral : Engine::Additive;
}

// Resultado del análisis: todo lo necesario para volver a sintetizar el sonido.
//
//  - Aditivo (Tonal, Bell, Voice): P parciales (frecuencia y amplitud en cada cuadro)
//    + ruido residual en B bandas.
//  - Espectral (Drums, Texture): magnitud, fase y frecuencia instantánea de cada bin del STFT.
struct Model
{
    Engine engine = Engine::Additive;
    SourceType type = SourceType::Tonal;     // tipo ya resuelto (nunca Auto)
    Quality quality = Quality::Normal;

    double sourceRate = 44100.0;
    int numSamples = 0;
    double duration = 0.0;                   // segundos

    double hopSeconds = 0.005;               // separación entre cuadros
    int numFrames = 0;
    int frameOffset = 0;                     // cuadros antes del inicio (espectral: 2)

    double rootHz = 261.6256;                // altura detectada (C3 si no tiene)
    bool pitched = false;

    // ---- Aditivo
    int numPartials = 0;
    std::vector<float> partFreq;             // [frame * P + k] Hz
    std::vector<float> partAmp;              // [frame * P + k] amplitud lineal (pico)
    std::vector<float> f0;                   // [frame] Hz (siempre > 0, se rellena en partes sin tono)

    int numBands = 0;
    std::vector<float> bandLo, bandHi;       // bordes de cada banda de ruido (Hz)
    std::vector<float> noisePower;           // [frame * B + b] potencia media (x^2) de la banda

    // ---- Espectral
    int fftSize = 0, fftHop = 0, numBins = 0;
    std::vector<float> mag;                  // [frame * bins + j] |X|
    std::vector<float> phase;                // [frame * bins + j] fase original
    std::vector<float> instFreq;             // [frame * bins + j] Hz
    std::vector<std::uint8_t> peak;          // [frame * bins + j] 1 = componente tonal
    std::vector<std::uint8_t> transient;     // [frame] 1 = ataque
    bool diffuse = false;                    // Texture: fases aleatorias en el ruido

    // ---- Para la interfaz
    std::vector<float> waveMin, waveMax;     // contorno de la forma de onda (kWaveColumns puntos)
    std::vector<float> frameLevel;           // [frame] nivel en dB (para dibujar)
    static constexpr int kWaveColumns = 600;

    // Cuadro (fraccional) que corresponde a un tiempo en segundos
    double frameAt (double seconds) const noexcept { return seconds / hopSeconds + frameOffset; }
};

} // namespace mirror
