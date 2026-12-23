#include "Engine.h"

namespace vision::ui
{

void Engine::pull (double dtSeconds, int qualityIndex)
{
    frameDt = juce::jlimit (0.001, 0.25, dtSeconds);
    q = juce::jlimit (0, 3, qualityIndex);
    fs = proc.getCurrentSampleRate();
    totalSamples = proc.samplesWritten();

    const uint64_t maxNew = (uint64_t) juce::jmax (1.0, fs);
    if (totalSamples < lastRead || totalSamples - lastRead > maxNew)
        lastRead = totalSamples > maxNew ? totalSamples - maxNew : 0;

    const int n = (int) (totalSamples - lastRead);
    newL.resize ((size_t) n);
    newR.resize ((size_t) n);
    if (n > 0)
        endingAt (totalSamples, n, newL.data(), newR.data());
    lastRead = totalSamples;
    specFresh = false;
}

void Engine::latest (int n, float* l, float* r) const
{
    if (! endingAt (totalSamples, n, l, r))
    {
        std::fill (l, l + n, 0.0f);
        std::fill (r, r + n, 0.0f);
    }
}

bool Engine::endingAt (uint64_t endIndex, int n, float* l, float* r) const
{
    constexpr uint64_t size = (uint64_t) VisionProcessor::kRingSize;
    // Margen para que el hilo de audio no esté escribiendo justo ahí
    if (n <= 0 || endIndex > totalSamples)
        return false;
    const uint64_t oldest = endIndex >= (uint64_t) n ? endIndex - (uint64_t) n : 0;
    if (totalSamples - oldest > size - 8192)
        return false;

    const float* rl = proc.ringLeft();
    const float* rr = proc.ringRight();
    const int64_t start = (int64_t) endIndex - n;
    for (int i = 0; i < n; ++i)
    {
        const int64_t idx = start + i;
        if (idx < 0)
        {
            l[i] = r[i] = 0.0f;
            continue;
        }
        const size_t k = (size_t) ((uint64_t) idx & (size - 1));
        l[i] = rl[k];
        r[i] = rr[k];
    }
    return true;
}

const StereoSpectrum& Engine::spectrum()
{
    if (! specFresh)
    {
        const int n = spectrumSize();
        spec.setSize (n);
        tmpL.resize ((size_t) n);
        tmpR.resize ((size_t) n);
        latest (n, tmpL.data(), tmpR.data());
        spec.compute (tmpL.data(), tmpR.data());
        specFresh = true;
    }
    return spec;
}

} // namespace vision::ui
