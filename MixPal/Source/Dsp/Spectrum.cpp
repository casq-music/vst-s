#include "Spectrum.h"

#include <algorithm>

namespace mixpal
{

void SpectrumAnalyzer::prepare (double sampleRate)
{
    sr = sampleRate;
    ring.assign ((size_t) kFftSize, 0.0f);
    window.resize ((size_t) kFftSize);
    re.assign ((size_t) kFftSize, 0.0f);
    im.assign ((size_t) kFftSize, 0.0f);
    power.assign ((size_t) kBins, 0.0f);

    windowPower = 0.0;
    for (int i = 0; i < kFftSize; ++i)
    {
        window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / kFftSize));
        windowPower += (double) window[(size_t) i] * window[(size_t) i];
    }

    const double hz = sr / kFftSize;
    for (int b = 0; b < kNumBands; ++b)
    {
        bandLo[(size_t) b] = std::max (1, (int) std::ceil (bandLow (b) / hz));
        bandHi[(size_t) b] = std::min (kBins - 1, std::max (bandLo[(size_t) b], (int) std::floor (bandHigh (b) / hz)));
    }

    // Puntos de dibujo: ventana de 1/6 de octava alrededor de cada uno
    for (int i = 0; i < kDisplayPoints; ++i)
    {
        const float f = displayFrequency (i);
        const float lo = f / std::pow (2.0f, 1.0f / 12.0f), hi = f * std::pow (2.0f, 1.0f / 12.0f);
        dispLo[(size_t) i] = std::clamp ((int) std::floor (lo / hz), 1, kBins - 1);
        dispHi[(size_t) i] = std::clamp ((int) std::ceil (hi / hz), dispLo[(size_t) i], kBins - 1);
    }

    reset();
}

void SpectrumAnalyzer::reset()
{
    std::fill (ring.begin(), ring.end(), 0.0f);
    writePos = 0;
    sinceLast = 0;
    bands.fill (0.0f);
    disp.fill (-120.0f);
}

bool SpectrumAnalyzer::push (const float* left, const float* right, int numSamples) noexcept
{
    bool any = false;
    for (int i = 0; i < numSamples; ++i)
    {
        ring[(size_t) writePos] = 0.5f * (left[i] + (right != nullptr ? right[i] : left[i]));
        writePos = (writePos + 1) % kFftSize;
        if (++sinceLast >= kHop)
        {
            sinceLast = 0;
            computeFrame();
            any = true;
        }
    }
    return any;
}

void SpectrumAnalyzer::computeFrame() noexcept
{
    for (int i = 0; i < kFftSize; ++i)
    {
        re[(size_t) i] = ring[(size_t) ((writePos + i) % kFftSize)] * window[(size_t) i];
        im[(size_t) i] = 0.0f;
    }
    fft.forward (re.data(), im.data());

    // Media cuadrática por bin (Parseval con ventana, un solo lado)
    const float scale = (float) (2.0 / ((double) kFftSize * windowPower));
    for (int j = 0; j < kBins; ++j)
        power[(size_t) j] = (re[(size_t) j] * re[(size_t) j] + im[(size_t) j] * im[(size_t) j]) * scale;

    for (int b = 0; b < kNumBands; ++b)
    {
        float s = 0.0f;
        for (int j = bandLo[(size_t) b]; j <= bandHi[(size_t) b]; ++j)
            s += power[(size_t) j];
        bands[(size_t) b] = s;
    }

    // Curva de dibujo: densidad en 1/6 de octava llevada a la escala de una banda de 1/3 de octava
    const double hz = sr / kFftSize;
    for (int i = 0; i < kDisplayPoints; ++i)
    {
        float s = 0.0f;
        const int lo = dispLo[(size_t) i], hi = dispHi[(size_t) i];
        for (int j = lo; j <= hi; ++j)
            s += power[(size_t) j];
        const float density = s / (float) ((hi - lo + 1) * hz);
        const float f = displayFrequency (i);
        const float thirdBandwidth = f * (std::pow (2.0f, 1.0f / 6.0f) - std::pow (2.0f, -1.0f / 6.0f));
        disp[(size_t) i] = toDb (density * thirdBandwidth);
    }
}

//==============================================================================
void KeyBands::prepare (double sampleRate)
{
    sr = sampleRate;
    for (int k = 0; k < kCount; ++k)
    {
        filters[(size_t) k].set (Biquad::Type::BandPass, sr, centres()[(size_t) k], 1.41);
        filters[(size_t) k].reset();
    }
    env.fill (0.0f);
    level.fill (-120.0f);
    reference.fill (-120.0f);
    attack = (float) std::exp (-1.0 / (0.002 * sr));
    release = (float) std::exp (-1.0 / (0.08 * sr));
    refDecayPerSample = (float) (6.0 / sr);            // la referencia baja 6 dB por segundo
}

void KeyBands::process (const float* left, const float* right, int numSamples) noexcept
{
    for (int k = 0; k < kCount; ++k)
    {
        auto& f = filters[(size_t) k];
        float e = env[(size_t) k];
        for (int i = 0; i < numSamples; ++i)
        {
            const float x = std::abs (f.process (0.5f * (left[i] + right[i])));
            e = x > e ? x + (e - x) * attack : x + (e - x) * release;
        }
        env[(size_t) k] = e;
        const float db = 20.0f * std::log10 (std::max (e, 1e-7f));
        level[(size_t) k] = db;
        reference[(size_t) k] = std::max (db, reference[(size_t) k] - refDecayPerSample * (float) numSamples);
    }
}

} // namespace mixpal
