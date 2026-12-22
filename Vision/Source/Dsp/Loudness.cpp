#include "Loudness.h"

#include <algorithm>

namespace vision
{

void KWeighting::prepare (double fs)
{
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (kPi * f0 / fs);
        const double Vh = std::pow (10.0, G / 20.0);
        const double Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        s[0] = (Vh + Vb * K / Q + K * K) / a0;
        s[1] = 2.0 * (K * K - Vh) / a0;
        s[2] = (Vh - Vb * K / Q + K * K) / a0;
        s[3] = 2.0 * (K * K - 1.0) / a0;
        s[4] = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (kPi * f0 / fs);
        const double a0 = 1.0 + K / Q + K * K;
        h[0] = 1.0;
        h[1] = -2.0;
        h[2] = 1.0;
        h[3] = 2.0 * (K * K - 1.0) / a0;
        h[4] = (1.0 - K / Q + K * K) / a0;
    }
    reset();
}

//==============================================================================
TruePeak::TruePeak()
{
    // Sinc con ventana de Kaiser-Bessel aproximada (Blackman), corte en la Nyquist original
    constexpr int N = kPhases * kTaps;
    for (int ph = 0; ph < kPhases; ++ph)
    {
        double sum = 0.0;
        for (int t = 0; t < kTaps; ++t)
        {
            const int n = t * kPhases + ph;                       // índice en el filtro largo
            const double m = (double) n - (N - 1) * 0.5 + 0.0;
            const double x = m / kPhases;
            const double sinc = std::abs (x) < 1e-9 ? 1.0 : std::sin (kPi * x) / (kPi * x);
            const double w = 0.42 - 0.5 * std::cos (2.0 * kPi * (n + 0.5) / N) + 0.08 * std::cos (4.0 * kPi * (n + 0.5) / N);
            coeffs[(size_t) ph][(size_t) t] = (float) (sinc * w);
            sum += sinc * w;
        }
        for (auto& c : coeffs[(size_t) ph])                      // cada fase con ganancia 1 en DC
            c = (float) (c / sum);
    }
}

void TruePeak::reset() noexcept
{
    history.fill (0.0f);
    pos = 0;
}

float TruePeak::process (float x) noexcept
{
    // Búfer duplicado: lectura contigua sin módulo
    history[(size_t) pos] = x;
    history[(size_t) (pos + kTaps)] = x;
    pos = (pos + 1) % kTaps;

    const float* h = history.data() + pos;                   // de la más antigua a la más nueva
    float peak = std::abs (x);
    for (int ph = 0; ph < kPhases; ++ph)
    {
        const auto& c = coeffs[(size_t) ph];
        float acc = 0.0f;
        for (int t = 0; t < kTaps; ++t)
            acc += c[(size_t) t] * h[kTaps - 1 - t];
        peak = std::max (peak, std::abs (acc));
    }
    return peak;
}

//==============================================================================
void LoudnessHistogram::reset()
{
    counts.fill (0);
    energies.fill (0.0);
    total = 0;
}

int LoudnessHistogram::binFor (double lufs) noexcept
{
    return std::clamp ((int) std::floor ((lufs + 70.0) * 10.0), 0, kBins - 1);
}

void LoudnessHistogram::add (double energy)
{
    const float l = energyToLufs (energy);
    if (l <= -70.0f)
        return;
    const int b = binFor (l);
    ++counts[(size_t) b];
    energies[(size_t) b] += energy;
    ++total;
}

float LoudnessHistogram::integrated() const
{
    if (total == 0)
        return -120.0f;

    double sum = 0.0;
    for (double e : energies) sum += e;
    const float relGate = energyToLufs (sum / (double) total) - 10.0f;

    double gatedSum = 0.0;
    long gatedCount = 0;
    for (int b = 0; b < kBins; ++b)
    {
        const double binLufs = -70.0 + (b + 0.5) * 0.1;
        if (binLufs > relGate)
        {
            gatedSum += energies[(size_t) b];
            gatedCount += counts[(size_t) b];
        }
    }
    return gatedCount > 0 ? energyToLufs (gatedSum / (double) gatedCount) : -120.0f;
}

float LoudnessHistogram::range() const
{
    if (total < 2)
        return 0.0f;

    double sum = 0.0;
    for (double e : energies) sum += e;
    const float relGate = energyToLufs (sum / (double) total) - 20.0f;
    const int firstBin = binFor (relGate) + 1;

    long n = 0;
    for (int b = firstBin; b < kBins; ++b)
        n += counts[(size_t) b];
    if (n < 2)
        return 0.0f;

    auto percentile = [&] (double p)
    {
        const long target = (long) std::ceil (p * (double) n);
        long acc = 0;
        for (int b = firstBin; b < kBins; ++b)
        {
            acc += counts[(size_t) b];
            if (acc >= target)
                return -70.0 + (b + 0.5) * 0.1;
        }
        return -70.0 + (kBins - 0.5) * 0.1;
    };
    return (float) (percentile (0.95) - percentile (0.10));
}

//==============================================================================
void LoudnessMeter::prepare (double fs)
{
    kl.prepare (fs);
    kr.prepare (fs);
    blockLen = std::max (1, (int) std::lround (0.1 * fs));
    reset();
}

void LoudnessMeter::reset()
{
    kl.reset();
    kr.reset();
    tpl.reset();
    tpr.reset();
    blockSum = 0.0;
    blockPos = 0;
    blocks.fill (0.0);
    blockIndex = 0;
    blocksSeen = 0;
    lastMomentary = lastShortTerm = -120.0f;
    tpMax = 0.0f;
    tpRecent[0] = tpRecent[1] = 0.0f;
    gatedBlocks.reset();
    shortTermHist.reset();
}

double LoudnessMeter::windowEnergy (int n) const noexcept
{
    double sum = 0.0;
    for (int i = 1; i <= n; ++i)
        sum += blocks[(size_t) ((blockIndex - i + kHistory) % kHistory)];
    return sum / n;
}

void LoudnessMeter::process (const float* left, const float* right, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left[i], r = right != nullptr ? right[i] : left[i];

        const float pl = tpl.process (l), pr = tpr.process (r);
        tpRecent[0] = std::max (tpRecent[0], pl);
        tpRecent[1] = std::max (tpRecent[1], pr);
        tpMax = std::max (tpMax, std::max (pl, pr));

        const double a = kl.process (l), b = right != nullptr ? kr.process (r) : a;
        blockSum += a * a + (right != nullptr ? b * b : 0.0);
        if (++blockPos < blockLen)
            continue;

        blocks[(size_t) blockIndex] = blockSum / blockLen;
        blockIndex = (blockIndex + 1) % kHistory;
        ++blocksSeen;
        blockSum = 0.0;
        blockPos = 0;

        if (blocksSeen >= 4)
        {
            const double m = windowEnergy (4);
            lastMomentary = energyToLufs (m);
            gatedBlocks.add (m);                   // ventanas de 400 ms con salto de 100 ms
        }
        if (blocksSeen >= 30)
        {
            const double s = windowEnergy (30);
            lastShortTerm = energyToLufs (s);
            shortTermHist.add (s);                 // LRA: corto plazo a 10 Hz
        }
        else if (blocksSeen >= 4)
            lastShortTerm = energyToLufs (windowEnergy ((int) blocksSeen));
    }
}

} // namespace vision
