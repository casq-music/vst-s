#include "Analysis.h"
#include "Loudness.h"

#include <algorithm>
#include <cmath>

namespace vision
{

//==============================================================================
void StereoSpectrum::setSize (int fftSize)
{
    if (fftSize == n)
        return;
    n = fftSize;
    fft.setSize (n);
    window.resize ((size_t) n);
    re.assign ((size_t) n, 0.0f);
    im.assign ((size_t) n, 0.0f);

    // Blackman-Harris de 4 términos: lóbulos laterales muy bajos (bueno para ver graves junto a agudos fuertes)
    double sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double x = 2.0 * kPi * i / (n - 1);
        const double w = 0.35875 - 0.48829 * std::cos (x) + 0.14128 * std::cos (2 * x) - 0.01168 * std::cos (3 * x);
        window[(size_t) i] = (float) w;
        sum += w;
    }
    norm = (float) (2.0 / sum);              // amplitud de un seno = |X| * 2 / suma(w)

    const size_t bins = (size_t) (n / 2 + 1);
    powL.assign (bins, 0.0f);
    powR.assign (bins, 0.0f);
    powM.assign (bins, 0.0f);
    powS.assign (bins, 0.0f);
    cross.assign (bins, 0.0f);
}

void StereoSpectrum::compute (const float* left, const float* right)
{
    for (int i = 0; i < n; ++i)
    {
        re[(size_t) i] = left[i] * window[(size_t) i];
        im[(size_t) i] = right[i] * window[(size_t) i];
    }
    fft.forward (re.data(), im.data());

    const float g2 = norm * norm;
    for (int k = 0; k <= n / 2; ++k)
    {
        const int nk = (n - k) % n;
        const float zr = re[(size_t) k], zi = im[(size_t) k];
        const float cr = re[(size_t) nk], ci = -im[(size_t) nk];         // conj Z[N-k]
        // L = (Z + conj Z[N-k]) / 2 ; R = (Z - conj Z[N-k]) / 2i
        const float lr = 0.5f * (zr + cr), li = 0.5f * (zi + ci);
        const float dr = 0.5f * (zr - cr), di = 0.5f * (zi - ci);
        const float rr = di, ri = -dr;

        const float mr = 0.5f * (lr + rr), mi = 0.5f * (li + ri);
        const float sr = 0.5f * (lr - rr), si = 0.5f * (li - ri);

        // DC y Nyquist no se duplican en el espectro de un solo lado
        const float edge = (k == 0 || k == n / 2) ? 0.25f : 1.0f;
        const size_t b = (size_t) k;
        powL[b] = (lr * lr + li * li) * g2 * edge;
        powR[b] = (rr * rr + ri * ri) * g2 * edge;
        powM[b] = (mr * mr + mi * mi) * g2 * edge;
        powS[b] = (sr * sr + si * si) * g2 * edge;
        cross[b] = (lr * rr + li * ri) * g2 * edge;
    }
}

//==============================================================================
std::vector<StereoBand> computeStereoBands (const StereoSpectrum& s, double sampleRate, int numBands,
                                            float lowHz, float highHz)
{
    std::vector<StereoBand> out ((size_t) numBands);
    const int n = s.size();
    if (n == 0)
        return out;

    const double binHz = sampleRate / n;
    highHz = (float) std::min ((double) highHz, sampleRate * 0.5);
    const double ratio = std::pow (highHz / lowHz, 1.0 / numBands);

    for (int b = 0; b < numBands; ++b)
    {
        auto& band = out[(size_t) b];
        band.lowHz = (float) (lowHz * std::pow (ratio, b));
        band.highHz = (float) (band.lowHz * ratio);

        int k0 = (int) std::floor (band.lowHz / binHz), k1 = (int) std::ceil (band.highHz / binHz);
        k0 = std::clamp (k0, 1, n / 2);
        k1 = std::clamp (k1, k0 + 1, n / 2 + 1);

        double pl = 0, pr = 0, pm = 0, ps = 0, c = 0;
        for (int k = k0; k < k1; ++k)
        {
            pl += s.powL[(size_t) k];
            pr += s.powR[(size_t) k];
            pm += s.powM[(size_t) k];
            ps += s.powS[(size_t) k];
            c += s.cross[(size_t) k];
        }
        band.level = (float) pm;
        band.width = (pm + ps) > 1e-14 ? (float) (ps / (pm + ps)) : 0.0f;
        band.correlation = (pl * pr) > 1e-24 ? (float) std::clamp (c / std::sqrt (pl * pr), -1.0, 1.0) : 1.0f;
    }
    return out;
}

//==============================================================================
PitchResult PitchDetector::detect (const float* mono, int numSamples, double sampleRate)
{
    PitchResult res;

    // Diezmado a ~12 kHz (promedio de D muestras: suficiente para fundamentales de hasta 2 kHz)
    const int D = std::max (1, (int) std::floor (sampleRate / 12000.0));
    const double fs = sampleRate / D;
    const int m = numSamples / D;
    dec.resize ((size_t) m);
    for (int i = 0; i < m; ++i)
    {
        float acc = 0.0f;
        for (int j = 0; j < D; ++j)
            acc += mono[i * D + j];
        dec[(size_t) i] = acc / D;
    }

    const int maxTau = std::min ((int) (fs / 25.0), m / 2);
    const int minTau = std::max (2, (int) (fs / 2000.0));
    const int W = m - maxTau;
    if (W < 64 || maxTau <= minTau)
        return res;

    double energy = 0.0;
    for (int i = 0; i < W; ++i)
        energy += (double) dec[(size_t) i] * dec[(size_t) i];
    if (energy / W < 1e-7)                                  // por debajo de ~ -70 dB: silencio
        return res;

    // Función de diferencia normalizada (YIN)
    diff.assign ((size_t) (maxTau + 1), 1.0f);
    double running = 0.0;
    for (int tau = 1; tau <= maxTau; ++tau)
    {
        double d = 0.0;
        const float* a = dec.data();
        const float* b = dec.data() + tau;
        for (int i = 0; i < W; ++i)
        {
            const float x = a[i] - b[i];
            d += (double) x * x;
        }
        running += d;
        diff[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
    }

    int best = -1;
    for (int tau = minTau; tau < maxTau; ++tau)
    {
        if (diff[(size_t) tau] < 0.15f)
        {
            while (tau + 1 < maxTau && diff[(size_t) tau + 1] < diff[(size_t) tau])
                ++tau;
            best = tau;
            break;
        }
    }
    if (best < 0)
    {
        // Sin cruce bajo el umbral: el mínimo global, si es razonablemente claro
        best = (int) (std::min_element (diff.begin() + minTau, diff.begin() + maxTau) - diff.begin());
        if (diff[(size_t) best] > 0.35f)
            return res;
    }

    // Interpolación parabólica
    double tauF = best;
    if (best > 1 && best < maxTau)
    {
        const double a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
        const double den = a - 2 * b + c;
        if (std::abs (den) > 1e-12)
            tauF = best + 0.5 * (a - c) / den;
    }

    res.frequency = (float) (fs / tauF);
    res.clarity = std::clamp (1.0f - diff[(size_t) best], 0.0f, 1.0f);
    const double midi = 69.0 + 12.0 * std::log2 (res.frequency / 440.0);
    res.midiNote = (int) std::lround (midi);
    res.cents = (float) ((midi - res.midiNote) * 100.0);
    return res;
}

std::array<float, 12> computeChroma (const std::vector<float>& power, double sampleRate, int fftSize,
                                     float lowHz, float highHz)
{
    std::array<float, 12> c {};
    const double binHz = sampleRate / fftSize;
    const int k0 = std::max (1, (int) (lowHz / binHz));
    const int k1 = std::min ((int) power.size() - 1, (int) (highHz / binHz));
    // Solo picos del espectro (máximos locales): la fuga de la ventana no cae en notas vecinas.
    // La energía del lóbulo se asigna a la nota de la frecuencia interpolada del pico.
    for (int k = std::max (k0, 2); k <= std::min (k1, (int) power.size() - 3); ++k)
    {
        const float p = power[(size_t) k];
        if (p <= power[(size_t) k - 1] || p < power[(size_t) k + 1] || p < 1e-12f)
            continue;
        const double a = std::log (power[(size_t) k - 1] + 1e-20), b = std::log (p + 1e-20), cc = std::log (power[(size_t) k + 1] + 1e-20);
        const double den = a - 2 * b + cc;
        const double off = std::abs (den) > 1e-12 ? std::clamp (0.5 * (a - cc) / den, -0.5, 0.5) : 0.0;
        const double f = (k + off) * binHz;
        const double midi = 69.0 + 12.0 * std::log2 (f / 440.0);
        const int pc = (((int) std::lround (midi)) % 12 + 12) % 12;
        double lobe = 0.0;
        for (int j = -2; j <= 2; ++j)
            lobe += power[(size_t) (k + j)];
        c[(size_t) pc] += (float) lobe;
    }
    // Raíz al final (amplitud): que una nota fuerte no aplaste a las demás
    for (auto& v : c)
        v = std::sqrt (v);
    const float mx = *std::max_element (c.begin(), c.end());
    if (mx > 1e-9f)
        for (auto& v : c)
            v /= mx;
    return c;
}

const char* noteName (int midiNote)
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names[((midiNote % 12) + 12) % 12];
}

KeyEstimate estimateKey (const std::array<float, 12>& chroma)
{
    static const double major[12] { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minor[12] { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

    KeyEstimate best;
    double sum = 0.0;
    for (float v : chroma) sum += v;
    if (sum < 1e-6)
        return best;

    auto corr = [&] (const double* profile, int tonic)
    {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += chroma[(size_t) i]; my += profile[i]; }
        mx /= 12; my /= 12;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = chroma[(size_t) ((i + tonic) % 12)] - mx, y = profile[i] - my;
            sxy += x * y; sxx += x * x; syy += y * y;
        }
        return (sxx > 0 && syy > 0) ? sxy / std::sqrt (sxx * syy) : 0.0;
    };

    double bestR = -2.0;
    for (int t = 0; t < 12; ++t)
        for (int m = 0; m < 2; ++m)
        {
            const double r = corr (m ? minor : major, t);
            if (r > bestR) { bestR = r; best.tonic = t; best.minor = m == 1; }
        }
    best.confidence = (float) std::clamp (bestR, 0.0, 1.0);
    return best;
}

//==============================================================================
namespace palette
{
    uint32_t mix (uint32_t a, uint32_t b, float t) noexcept
    {
        t = std::clamp (t, 0.0f, 1.0f);
        uint32_t out = 0;
        for (int sh = 0; sh <= 24; sh += 8)
        {
            const float ca = (float) ((a >> sh) & 0xff), cb = (float) ((b >> sh) & 0xff);
            out |= (uint32_t) std::lround (ca + (cb - ca) * t) << sh;
        }
        return out;
    }

    namespace
    {
        template <size_t N>
        uint32_t ramp (const std::array<uint32_t, N>& stops, float t) noexcept
        {
            t = std::clamp (t, 0.0f, 1.0f) * (float) (N - 1);
            const int i = std::min ((int) t, (int) N - 2);
            return mix (stops[(size_t) i], stops[(size_t) i + 1], t - (float) i);
        }
    }

    uint32_t frequency (float t) noexcept
    {
        static const std::array<uint32_t, 5> stops { sky, green, yellow, pink, violet };
        return ramp (stops, t);
    }

    uint32_t heat (float t, int style) noexcept
    {
        static const std::array<uint32_t, 6> casqHeat { 0xff07080c, 0xff1a0f3a, violet, pink, yellow, white };
        static const std::array<uint32_t, 6> casqSpec { 0xff07080c, 0xff0e2a48, sky, green, yellow, white };
        static const std::array<uint32_t, 3> mono { 0xff07080c, green, white };
        if (style == 1) return ramp (casqSpec, t);
        if (style == 2) return ramp (mono, t);
        return ramp (casqHeat, t);
    }
}

} // namespace vision
