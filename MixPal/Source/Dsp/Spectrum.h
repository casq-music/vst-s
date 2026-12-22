#pragma once

#include "Fft.h"
#include "Filters.h"

#include <array>
#include <vector>

namespace mixpal
{

// Analizador FFT (8192, Hann, salto 2048) sobre la suma mono.
// Cada cuadro da: potencia por banda de tercio de octava y una curva fina para dibujar.
// Las potencias son la media cuadrática de la señal en esa banda (un seno a 0 dBFS da -3 dB).
class SpectrumAnalyzer
{
public:
    static constexpr int kFftSize = 8192;
    static constexpr int kHop = 2048;
    static constexpr int kBins = kFftSize / 2 + 1;
    static constexpr int kDisplayPoints = 160;
    static constexpr float kDisplayMinHz = 20.0f, kDisplayMaxHz = 20000.0f;

    void prepare (double sampleRate);
    void reset();

    // Devuelve true si se completó al menos un cuadro nuevo
    bool push (const float* left, const float* right, int numSamples) noexcept;

    const std::array<float, kNumBands>& bandPower() const noexcept { return bands; }   // lineal
    const std::vector<float>& binPower() const noexcept { return power; }              // lineal por bin
    const std::array<float, kDisplayPoints>& display() const noexcept { return disp; } // dB (escala 1/3 oct)
    double getSampleRate() const noexcept { return sr; }
    double binHz() const noexcept { return sr / kFftSize; }

    static float displayFrequency (int i) noexcept
    {
        return kDisplayMinHz * std::pow (kDisplayMaxHz / kDisplayMinHz, (float) i / (float) (kDisplayPoints - 1));
    }

private:
    void computeFrame() noexcept;

    double sr = 48000.0;
    Fft fft { kFftSize };
    std::vector<float> ring, window, re, im, power;
    int writePos = 0, sinceLast = 0;
    double windowPower = 1.0;
    std::array<float, kNumBands> bands {};
    std::array<float, kDisplayPoints> disp {};
    std::array<int, kNumBands> bandLo {}, bandHi {};
    std::array<int, kDisplayPoints> dispLo {}, dispHi {};
};

//==============================================================================
// Envolventes rápidas de 9 bandas de octava (para el "sidechain por frecuencia" entre pistas)
class KeyBands
{
public:
    static constexpr int kCount = 9;
    static const std::array<float, kCount>& centres()
    {
        static const std::array<float, kCount> c { 40.0f, 80.0f, 160.0f, 315.0f, 630.0f, 1250.0f, 2500.0f, 5000.0f, 10000.0f };
        return c;
    }
    static int bandFor (float hz)
    {
        int best = 0;
        for (int k = 1; k < kCount; ++k)
            if (std::abs (std::log2 (hz / centres()[(size_t) k])) < std::abs (std::log2 (hz / centres()[(size_t) best])))
                best = k;
        return best;
    }

    void prepare (double sampleRate);
    void process (const float* left, const float* right, int numSamples) noexcept;

    float levelDb (int k) const noexcept { return level[(size_t) k]; }
    float referenceDb (int k) const noexcept { return reference[(size_t) k]; }

private:
    double sr = 48000.0;
    std::array<Biquad, kCount> filters;
    std::array<float, kCount> env {}, level {}, reference {};
    float attack = 0.0f, release = 0.0f, refDecayPerSample = 0.0f;
};

} // namespace mixpal
