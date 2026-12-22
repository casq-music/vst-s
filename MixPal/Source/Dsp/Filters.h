#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace mixpal
{

constexpr double kPi = 3.14159265358979323846;

//==============================================================================
// Bandas de tercio de octava (centros ISO 20 Hz .. 20 kHz): base del análisis, los perfiles y las choques
constexpr int kNumBands = 31;

inline const std::array<float, kNumBands>& bandCentres()
{
    static const std::array<float, kNumBands> c { 20.0f, 25.0f, 31.5f, 40.0f, 50.0f, 63.0f, 80.0f, 100.0f, 125.0f, 160.0f,
                                                  200.0f, 250.0f, 315.0f, 400.0f, 500.0f, 630.0f, 800.0f, 1000.0f, 1250.0f,
                                                  1600.0f, 2000.0f, 2500.0f, 3150.0f, 4000.0f, 5000.0f, 6300.0f, 8000.0f,
                                                  10000.0f, 12500.0f, 16000.0f, 20000.0f };
    return c;
}

inline float bandLow (int b)  { return bandCentres()[(size_t) b] / std::pow (2.0f, 1.0f / 6.0f); }
inline float bandHigh (int b) { return bandCentres()[(size_t) b] * std::pow (2.0f, 1.0f / 6.0f); }

inline int bandForFrequency (float hz)
{
    int best = 0;
    float bestDist = 1e9f;
    for (int b = 0; b < kNumBands; ++b)
    {
        const float d = std::abs (std::log2 (hz / bandCentres()[(size_t) b]));
        if (d < bestDist)
        {
            bestDist = d;
            best = b;
        }
    }
    return best;
}

inline float toDb (float power) noexcept { return 10.0f * std::log10 (std::max (power, 1e-20f)); }
inline float fromDb (float db) noexcept { return std::pow (10.0f, db / 10.0f); }

//==============================================================================
// Biquad (forma directa transpuesta II) con recetas RBJ
struct Biquad
{
    enum class Type { Peak, LowShelf, HighShelf, HighPass, LowPass, BandPass };

    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;

    void reset() noexcept { z1 = z2 = 0.0; }

    void setIdentity() noexcept
    {
        b0 = 1.0;
        b1 = b2 = a1 = a2 = 0.0;
    }

    void set (Type type, double sampleRate, double freq, double q, double gainDb = 0.0) noexcept
    {
        freq = std::clamp (freq, 5.0, 0.49 * sampleRate);
        q = std::max (q, 0.05);
        const double w = 2.0 * kPi * freq / sampleRate;
        const double cw = std::cos (w), sw = std::sin (w);
        const double alpha = sw / (2.0 * q);
        const double A = std::pow (10.0, gainDb / 40.0);

        double B0 = 1, B1 = 0, B2 = 0, A0 = 1, A1 = 0, A2 = 0;
        switch (type)
        {
            case Type::Peak:
                B0 = 1 + alpha * A;  B1 = -2 * cw;  B2 = 1 - alpha * A;
                A0 = 1 + alpha / A;  A1 = -2 * cw;  A2 = 1 - alpha / A;
                break;
            case Type::LowShelf:
            {
                const double s = 2.0 * std::sqrt (A) * alpha;
                B0 = A * ((A + 1) - (A - 1) * cw + s);
                B1 = 2 * A * ((A - 1) - (A + 1) * cw);
                B2 = A * ((A + 1) - (A - 1) * cw - s);
                A0 = (A + 1) + (A - 1) * cw + s;
                A1 = -2 * ((A - 1) + (A + 1) * cw);
                A2 = (A + 1) + (A - 1) * cw - s;
                break;
            }
            case Type::HighShelf:
            {
                const double s = 2.0 * std::sqrt (A) * alpha;
                B0 = A * ((A + 1) + (A - 1) * cw + s);
                B1 = -2 * A * ((A - 1) + (A + 1) * cw);
                B2 = A * ((A + 1) + (A - 1) * cw - s);
                A0 = (A + 1) - (A - 1) * cw + s;
                A1 = 2 * ((A - 1) - (A + 1) * cw);
                A2 = (A + 1) - (A - 1) * cw - s;
                break;
            }
            case Type::HighPass:
                B0 = (1 + cw) / 2;  B1 = -(1 + cw);  B2 = (1 + cw) / 2;
                A0 = 1 + alpha;     A1 = -2 * cw;    A2 = 1 - alpha;
                break;
            case Type::LowPass:
                B0 = (1 - cw) / 2;  B1 = 1 - cw;     B2 = (1 - cw) / 2;
                A0 = 1 + alpha;     A1 = -2 * cw;    A2 = 1 - alpha;
                break;
            case Type::BandPass:     // ganancia 1 en el centro
                B0 = alpha;         B1 = 0;          B2 = -alpha;
                A0 = 1 + alpha;     A1 = -2 * cw;    A2 = 1 - alpha;
                break;
        }

        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0;
        a1 = A1 / A0; a2 = A2 / A0;
    }

    float process (float x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }

    // Respuesta en dB a la frecuencia f
    double magnitudeDb (double f, double sampleRate) const noexcept
    {
        const double w = 2.0 * kPi * f / sampleRate;
        const std::complex<double> z1c = std::polar (1.0, -w), z2c = std::polar (1.0, -2.0 * w);
        const auto num = b0 + b1 * z1c + b2 * z2c;
        const auto den = 1.0 + a1 * z1c + a2 * z2c;
        return 20.0 * std::log10 (std::max (std::abs (num / den), 1e-12));
    }
};

// Q para un ancho de banda en octavas
inline double qForBandwidth (double octaves)
{
    octaves = std::clamp (octaves, 0.05, 6.0);
    const double p = std::pow (2.0, octaves);
    return std::sqrt (p) / (p - 1.0);
}

} // namespace mixpal
