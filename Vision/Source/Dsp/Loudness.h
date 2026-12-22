#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// Medición de loudness según ITU-R BS.1770-4 / EBU R128 (sin JUCE, para poder probarla):
//   momentáneo (400 ms), corto plazo (3 s), integrado con compuertas, LRA (EBU Tech 3342)
//   y true peak con sobremuestreo 4x.
namespace vision
{

constexpr double kPi = 3.14159265358979323846;

// Filtro K (mismas fórmulas que libebur128, válidas a cualquier frecuencia de muestreo)
struct KWeighting
{
    double s[5] {}, h[5] {};
    double zs[2] {}, zh[2] {};

    void prepare (double fs);
    void reset() noexcept { zs[0] = zs[1] = zh[0] = zh[1] = 0.0; }

    double process (double x) noexcept
    {
        double y = s[0] * x + zs[0];
        zs[0] = s[1] * x - s[3] * y + zs[1];
        zs[1] = s[2] * x - s[4] * y;
        const double y2 = h[0] * y + zh[0];
        zh[0] = h[1] * y - h[3] * y2 + zh[1];
        zh[1] = h[2] * y - h[4] * y2;
        return y2;
    }
};

// Detector de true peak: sobremuestreo 4x con un FIR polifásico (12 coeficientes por fase)
class TruePeak
{
public:
    TruePeak();
    void reset() noexcept;
    // Devuelve el pico (lineal) entre las muestras interpoladas de este valor
    float process (float x) noexcept;

private:
    static constexpr int kPhases = 4, kTaps = 12;
    std::array<std::array<float, kTaps>, kPhases> coeffs {};
    std::array<float, kTaps * 2> history {};
    int pos = 0;
};

// Histograma de loudness (bins de 0,1 LU entre -70 y +10 LUFS) que guarda conteo y energía
// para poder calcular integrado y LRA sin guardar toda la canción.
class LoudnessHistogram
{
public:
    void reset();
    void add (double energy);                       // energía media cuadrática (ya con el filtro K)
    // Integrado BS.1770: compuerta absoluta -70, relativa -10 LU
    float integrated() const;
    // LRA (EBU 3342): compuerta absoluta -70, relativa -20 LU, percentiles 10 y 95
    float range() const;
    long count() const noexcept { return total; }

private:
    static constexpr int kBins = 800;
    static int binFor (double lufs) noexcept;
    std::array<long, kBins> counts {};
    std::array<double, kBins> energies {};
    long total = 0;
};

inline float energyToLufs (double meanSquare) noexcept
{
    return (float) (-0.691 + 10.0 * std::log10 (meanSquare > 1e-14 ? meanSquare : 1e-14));
}

class LoudnessMeter
{
public:
    void prepare (double fs);
    void reset();

    void process (const float* left, const float* right, int numSamples) noexcept;

    float momentary() const noexcept { return lastMomentary; }
    float shortTerm() const noexcept { return lastShortTerm; }
    float integrated() const { return gatedBlocks.integrated(); }
    float range() const { return shortTermHist.range(); }
    float truePeakMaxDb() const noexcept { return 20.0f * std::log10 (std::max (tpMax, 1e-9f)); }
    // Pico verdadero reciente (desde la última llamada) por canal, lineal
    float takeRecentTruePeak (int channel) noexcept
    {
        const float v = tpRecent[channel];
        tpRecent[channel] = 0.0f;
        return v;
    }
    long blocksMeasured() const noexcept { return blocksSeen; }

private:
    double windowEnergy (int blocks) const noexcept;

    static constexpr int kHistory = 30;
    KWeighting kl, kr;
    TruePeak tpl, tpr;
    int blockLen = 4800, blockPos = 0;
    double blockSum = 0.0;
    std::array<double, kHistory> blocks {};
    int blockIndex = 0;
    long blocksSeen = 0;
    float lastMomentary = -120.0f, lastShortTerm = -120.0f;
    float tpMax = 0.0f;
    float tpRecent[2] { 0.0f, 0.0f };
    LoudnessHistogram gatedBlocks, shortTermHist;
};

} // namespace vision
