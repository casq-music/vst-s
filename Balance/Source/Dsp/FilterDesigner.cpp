#include "FilterDesigner.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace balance
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    using Cx = std::complex<double>;

    // ----------------------------------------------------------------- FFT radix-2
    void fft (std::vector<Cx>& a, bool inverse)
    {
        const std::size_t n = a.size();

        for (std::size_t i = 1, j = 0; i < n; ++i)
        {
            std::size_t bit = n >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap (a[i], a[j]);
        }

        for (std::size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = 2.0 * kPi / (double) len * (inverse ? 1.0 : -1.0);
            const Cx wl (std::cos (ang), std::sin (ang));

            for (std::size_t i = 0; i < n; i += len)
            {
                Cx w (1.0, 0.0);
                for (std::size_t k = 0; k < len / 2; ++k)
                {
                    const Cx u = a[i + k], v = a[i + k + len / 2] * w;
                    a[i + k] = u + v;
                    a[i + k + len / 2] = u - v;
                    w *= wl;

                    // recalcular cada cierto numero de pasos evita deriva numerica en FFT grandes
                    if ((k & 255) == 255)
                        w = Cx (std::cos (ang * (double) (k + 1)), std::sin (ang * (double) (k + 1)));
                }
            }
        }

        if (inverse)
            for (auto& x : a)
                x /= (double) n;
    }

    // ----------------------------------------------------------------- utilidades de curvas
    inline double taper (double f, double f0, double f1)      // 1 hasta f0, 0 desde f1, coseno entre medias
    {
        if (f <= f0) return 1.0;
        if (f >= f1) return 0.0;
        return 0.5 * (1.0 + std::cos (kPi * std::log (f / f0) / std::log (f1 / f0)));
    }

    // Interpola (lineal en log f) y mantiene el valor de los extremos fuera de rango
    double interpLog (const std::vector<double>& fx, const std::vector<double>& y, double f)
    {
        if (f <= fx.front()) return y.front();
        if (f >= fx.back())  return y.back();
        const auto it = std::upper_bound (fx.begin(), fx.end(), f);
        const std::size_t i = (std::size_t) (it - fx.begin());
        const double t = std::log (f / fx[i - 1]) / std::log (fx[i] / fx[i - 1]);
        return y[i - 1] + t * (y[i] - y[i - 1]);
    }

    // Rejilla densa en log f usada para suavizar y limitar
    struct DenseGrid
    {
        static constexpr double kF0 = 5.0;
        static constexpr int    kPerOct = 96;
        std::vector<double> f;
        DenseGrid (double nyquist)
        {
            for (int i = 0;; ++i)
            {
                const double fi = kF0 * std::exp2 ((double) i / kPerOct);
                if (fi > nyquist) break;
                f.push_back (fi);
            }
        }
    };

    // Ancho TOTAL del nucleo de suavizado (octavas). Con ventana Hann el ancho efectivo
    // (a media altura) es la mitad: 1/24 de octava en graves/medios, 1/12 hacia 8 kHz, 1/8 en los agudos altos.
    double smoothingOctaves (double f)
    {
        auto lerp = [] (double a, double b, double t) { return a + (b - a) * std::clamp (t, 0.0, 1.0); };
        if (f <= 2000.0)  return 1.0 / 12.0;
        if (f <= 8000.0)  return lerp (1.0 / 12.0, 1.0 / 6.0, std::log2 (f / 2000.0) / 2.0);
        return lerp (1.0 / 6.0, 1.0 / 4.0, std::log2 (f / 8000.0) / std::log2 (14000.0 / 8000.0));
    }

    std::vector<double> smoothHann (const DenseGrid& g, const std::vector<double>& y)
    {
        const int n = (int) y.size();
        std::vector<double> out ((std::size_t) n);

        for (int i = 0; i < n; ++i)
        {
            const double half = 0.5 * smoothingOctaves (g.f[(std::size_t) i]) * DenseGrid::kPerOct;
            const int h = std::max (0, (int) std::floor (half));
            double acc = 0.0, wsum = 0.0;

            for (int k = -h; k <= h; ++k)
            {
                const int j = std::clamp (i + k, 0, n - 1);     // bordes: se repite el extremo
                const double w = 0.5 * (1.0 + std::cos (kPi * (double) k / (double) (h + 1)));
                acc += w * y[(std::size_t) j];
                wsum += w;
            }
            out[(std::size_t) i] = acc / wsum;
        }
        return out;
    }

    // Limitador suave con rodilla: identico a la entrada hasta (limite - rodilla) y despues
    // se acerca al limite sin pasarlo. Asi los cambios grandes pero legitimos no se comprimen.
    inline double softLimit (double x, double limit, double knee)
    {
        knee = std::min (knee, limit);
        const double start = limit - knee;
        if (x <= start) return x;
        return start + knee * std::tanh ((x - start) / knee);
    }

    int nextPow2 (double v)
    {
        int p = 1;
        while ((double) p < v) p <<= 1;
        return p;
    }
}

//==============================================================================
int linearPhaseTaps (double sampleRate)    { return std::max (4096, nextPow2 (sampleRate / 3.0)); }
int minimumPhaseTaps (double sampleRate)   { return std::max (2048, nextPow2 (sampleRate / 6.0)); }

//==============================================================================
namespace
{
    struct Prepared
    {
        std::vector<double> gridF, devSmooth, corr;     // corr: dB, antes del headroom
        double maxCorr = 0.0;
    };

    Prepared prepareCorrection (const Curve& deviation, const DesignParams& p)
    {
        Prepared out;
        const double nyq = 0.5 * p.sampleRate;

        // ---- 1. Desviación en la rejilla densa, suavizada
        const DenseGrid grid (nyq);
        const std::size_t gn = grid.f.size();

        std::vector<double> dev (gn, 0.0);
        if (deviation.valid())
            for (std::size_t i = 0; i < gn; ++i)
                dev[i] = interpLog (deviation.freqHz, deviation.db, grid.f[i]);

        out.gridF = grid.f;
        out.devSmooth = smoothHann (grid, dev);

        // ---- 2. Curva de corrección en dB (en la rejilla densa)
        const double strength = std::clamp (p.strength, 0.0, 1.0);
        const double maxBoost = std::max (0.0, p.maxBoostDb);
        const double maxCut   = std::max (0.5, p.maxCutDb);

        out.corr.resize (gn);
        for (std::size_t i = 0; i < gn; ++i)
        {
            const double f = grid.f[i];

            // ajustes del objetivo (graves por debajo de ~120 Hz, agudos por encima de ~6 kHz)
            const double lowW  = 1.0 / (1.0 + std::pow (f / 120.0, 2.0));
            const double highW = 1.0 - 1.0 / (1.0 + std::pow (f / 6000.0, 2.0));
            double c = -strength * out.devSmooth[i] + p.bassTrimDb * lowW + p.trebleTrimDb * highW;

            // limites suaves
            if (c > 0.0)
            {
                c = maxBoost > 1.0e-6 ? softLimit (c, maxBoost, 3.0) : 0.0;
                if (p.safeHighs)
                    c *= taper (f, 7000.0, 15000.0);
            }
            else
            {
                c = -softLimit (-c, maxCut, 6.0);
            }

            out.corr[i] = c * taper (f, 16000.0, 21000.0);   // por encima de ~16 kHz la correccion se va apagando
        }

        // ---- 3. Mayor realce resultante (para el headroom)
        double maxC = -1.0e9;
        for (std::size_t i = 0; i < gn; ++i)
            if (grid.f[i] >= 20.0 && grid.f[i] <= 21000.0)
                maxC = std::max (maxC, out.corr[i]);

        out.maxCorr = std::max (0.0, maxC);
        return out;
    }
}

double requiredHeadroomDb (const Curve& deviation, const DesignParams& p)
{
    return p.autoHeadroom ? prepareCorrection (deviation, p).maxCorr : 0.0;
}

DesignResult design (const Curve& deviation, const DesignParams& p)
{
    DesignResult res;
    const double fs = p.sampleRate;

    const Prepared prep = prepareCorrection (deviation, p);
    const DenseGrid grid (0.5 * fs);
    std::vector<double> corr = prep.corr;
    const std::vector<double>& devSmooth = prep.devSmooth;

    // ---- Headroom: que la correccion nunca suba de 0 dB
    if (! p.autoHeadroom)            res.headroomDb = 0.0;
    else if (p.fixedHeadroomDb >= 0) res.headroomDb = p.fixedHeadroomDb;
    else                             res.headroomDb = prep.maxCorr;

    for (auto& c : corr)
        c -= res.headroomDb;

    // ---- 4. Datos para dibujar (20 Hz .. 20 kHz, 240 puntos)
    for (int i = 0; i < 240; ++i)
    {
        const double f = 20.0 * std::pow (1000.0, (double) i / 239.0);
        res.displayFreq.push_back (f);
        res.displayCorrectionDb.push_back (interpLog (grid.f, corr, f));
        res.displayDeviationDb.push_back (interpLog (grid.f, devSmooth, f));
    }

    // ---- 5. Respuesta en magnitud deseada sobre la rejilla de la FFT -> FIR
    if (p.linearPhase)
    {
        const int taps = linearPhaseTaps (fs);
        const int M = taps * 2;                              // diseño con el doble de resolucion en frecuencia
        std::vector<Cx> spec ((std::size_t) M);

        for (int k = 0; k <= M / 2; ++k)
        {
            const double f = (double) k * fs / (double) M;
            const double mag = std::pow (10.0, interpLog (grid.f, corr, std::max (f, grid.f.front())) / 20.0);
            spec[(std::size_t) k] = Cx (mag, 0.0);
            if (k > 0 && k < M / 2)
                spec[(std::size_t) (M - k)] = Cx (mag, 0.0);
        }

        fft (spec, true);                                    // IR de fase cero (simetrica, centrada en 0)

        res.ir.assign ((std::size_t) taps, 0.0f);
        for (int n = 0; n < taps; ++n)
        {
            const int off = n - taps / 2;                    // desplazamiento respecto al centro
            const double w = 0.5 * (1.0 + std::cos (2.0 * kPi * (double) off / (double) taps));   // Hann
            res.ir[(std::size_t) n] = (float) (spec[(std::size_t) ((off + M) % M)].real() * w);
        }
        res.latencySamples = taps / 2;
    }
    else
    {
        const int taps = minimumPhaseTaps (fs);
        const int M = 131072;
        std::vector<Cx> spec ((std::size_t) M);

        for (int k = 0; k <= M / 2; ++k)
        {
            const double f = (double) k * fs / (double) M;
            const double logMag = interpLog (grid.f, corr, std::max (f, grid.f.front())) / 20.0 * std::log (10.0);
            spec[(std::size_t) k] = Cx (logMag, 0.0);
            if (k > 0 && k < M / 2)
                spec[(std::size_t) (M - k)] = Cx (logMag, 0.0);
        }

        fft (spec, true);                                    // cepstro real

        // plegado causal: ceps minimo
        std::vector<Cx> folded ((std::size_t) M, Cx (0.0, 0.0));
        folded[0] = spec[0];
        for (int n = 1; n < M / 2; ++n)
            folded[(std::size_t) n] = 2.0 * spec[(std::size_t) n];
        folded[(std::size_t) (M / 2)] = spec[(std::size_t) (M / 2)];

        fft (folded, false);
        for (auto& v : folded)
            v = std::exp (v);

        fft (folded, true);                                  // IR de fase minima

        res.ir.assign ((std::size_t) taps, 0.0f);
        const int fadeStart = taps * 3 / 4;
        for (int n = 0; n < taps; ++n)
        {
            double w = 1.0;
            if (n > fadeStart)
                w = 0.5 * (1.0 + std::cos (kPi * (double) (n - fadeStart) / (double) (taps - fadeStart)));
            res.ir[(std::size_t) n] = (float) (folded[(std::size_t) n].real() * w);
        }
        res.latencySamples = 0;
    }

    return res;
}

//==============================================================================
std::vector<double> measureResponseDb (const std::vector<float>& ir, double sampleRate,
                                       const std::vector<double>& freqs)
{
    // Evalua la DTFT directamente en cada frecuencia (exacto, sin rejilla)
    std::vector<double> out;
    out.reserve (freqs.size());

    for (const double f : freqs)
    {
        const double w = 2.0 * kPi * f / sampleRate;
        double re = 0.0, im = 0.0;
        for (std::size_t n = 0; n < ir.size(); ++n)
        {
            re += (double) ir[n] * std::cos (w * (double) n);
            im -= (double) ir[n] * std::sin (w * (double) n);
        }
        out.push_back (20.0 * std::log10 (std::max (std::sqrt (re * re + im * im), 1.0e-12)));
    }
    return out;
}

} // namespace balance
