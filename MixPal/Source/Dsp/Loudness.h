#pragma once

#include "Filters.h"

#include <vector>

namespace mixpal
{

// Filtro K de ITU-R BS.1770 (mismas fórmulas que libebur128, válidas a cualquier frecuencia de muestreo)
struct KWeighting
{
    double s[5] {}, h[5] {};             // coeficientes: shelf y pasa altos
    double zs[2] {}, zh[2] {};

    void prepare (double fs)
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

// Medidor de loudness: momentáneo (400 ms) y de corto plazo (3 s), en LUFS.
// También entrega bloques de 100 ms para calcular el integrado con compuertas.
class LoudnessMeter
{
public:
    void prepare (double fs)
    {
        sampleRate = fs;
        kl.prepare (fs);
        kr.prepare (fs);
        blockLen = std::max (1, (int) std::lround (0.1 * fs));
        reset();
    }

    void reset()
    {
        kl.reset();
        kr.reset();
        blockSum = 0.0;
        blockPos = 0;
        blocks.fill (0.0);
        blockIndex = 0;
        blocksSeen = 0;
        lastBlock = 0.0;
    }

    // Devuelve true cuando se completó un bloque de 100 ms (su energía en lastBlockEnergy())
    bool process (float l, float r) noexcept
    {
        const double a = kl.process (l), b = kr.process (r);
        blockSum += a * a + b * b;
        if (++blockPos < blockLen)
            return false;

        lastBlock = blockSum / blockLen;
        blocks[(size_t) blockIndex] = lastBlock;
        blockIndex = (blockIndex + 1) % kHistory;
        ++blocksSeen;
        blockSum = 0.0;
        blockPos = 0;
        return true;
    }

    double lastBlockEnergy() const noexcept { return lastBlock; }

    float momentary() const noexcept { return lufsOverBlocks (4); }
    float shortTerm() const noexcept { return lufsOverBlocks (30); }

    static float toLufs (double meanSquare) noexcept
    {
        return (float) (-0.691 + 10.0 * std::log10 (std::max (meanSquare, 1e-12)));
    }

    // Integrado BS.1770 a partir de bloques de 100 ms (compuerta absoluta -70, relativa -10)
    static float integrated (const std::vector<double>& blocks100ms)
    {
        if (blocks100ms.size() < 4)
            return -120.0f;

        std::vector<double> gated;
        for (size_t i = 0; i + 3 < blocks100ms.size(); ++i)          // ventanas de 400 ms, salto 100 ms
        {
            const double e = (blocks100ms[i] + blocks100ms[i + 1] + blocks100ms[i + 2] + blocks100ms[i + 3]) * 0.25;
            if (toLufs (e) > -70.0f)
                gated.push_back (e);
        }
        if (gated.empty())
            return -120.0f;

        double mean = 0.0;
        for (double e : gated) mean += e;
        mean /= (double) gated.size();
        const float relGate = toLufs (mean) - 10.0f;

        double sum = 0.0;
        int count = 0;
        for (double e : gated)
            if (toLufs (e) > relGate)
            {
                sum += e;
                ++count;
            }
        return count > 0 ? toLufs (sum / count) : -120.0f;
    }

private:
    float lufsOverBlocks (int n) const noexcept
    {
        n = std::min (n, (int) std::min<long> (blocksSeen, kHistory));
        if (n <= 0)
            return -120.0f;
        double sum = 0.0;
        for (int i = 1; i <= n; ++i)
            sum += blocks[(size_t) ((blockIndex - i + kHistory) % kHistory)];
        return toLufs (sum / n);
    }

    static constexpr int kHistory = 30;
    double sampleRate = 48000.0;
    KWeighting kl, kr;
    int blockLen = 4800, blockPos = 0;
    double blockSum = 0.0, lastBlock = 0.0;
    std::array<double, kHistory> blocks {};
    int blockIndex = 0;
    long blocksSeen = 0;
};

} // namespace mixpal
