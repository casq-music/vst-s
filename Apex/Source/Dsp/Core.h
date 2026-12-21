#pragma once

// Bloques de DSP de Apex (C++ estándar, sin JUCE): filtros, crossovers, detectores de nivel,
// oversampling y utilidades. Todo se prueba en Apex/tests/dsp_test.cpp.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace apex
{

constexpr double kPi = 3.14159265358979323846;

inline float dbToGain (float db) noexcept   { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept    { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

// Coeficiente de un suavizado de un polo para una constante de tiempo (s)
inline float onePoleCoef (double seconds, double sampleRate) noexcept
{
    return seconds <= 0.0 ? 0.0f : (float) std::exp (-1.0 / (seconds * sampleRate));
}

//==============================================================================
// Filtro de estado variable TPT (Cytomic): estable aunque se muevan los parámetros.
struct Svf
{
    enum class Mode { lowpass, highpass, bandpass, bell, lowShelf, highShelf, notch, allpass };

    void set (Mode mode, double fs, double freq, double q, double gainDb = 0.0) noexcept
    {
        freq = std::clamp (freq, 5.0, 0.49 * fs);
        q = std::max (q, 0.025);
        const double A = std::pow (10.0, gainDb / 40.0);
        double g = std::tan (kPi * freq / fs);
        double k = 1.0 / q;

        switch (mode)
        {
            case Mode::lowpass:   m0 = 0; m1 = 0;  m2 = 1; break;
            case Mode::highpass:  m0 = 1; m1 = -k; m2 = -1; break;
            case Mode::bandpass:  m0 = 0; m1 = k;  m2 = 0; break;      // ganancia 1 en el centro
            case Mode::notch:     m0 = 1; m1 = -k; m2 = 0; break;
            case Mode::allpass:   m0 = 1; m1 = -2.0 * k; m2 = 0; break;
            case Mode::bell:      k = 1.0 / (q * A); m0 = 1; m1 = k * (A * A - 1.0); m2 = 0; break;
            case Mode::lowShelf:  g /= std::sqrt (A); m0 = 1; m1 = k * (A - 1.0); m2 = A * A - 1.0; break;
            case Mode::highShelf: g *= std::sqrt (A); m0 = A * A; m1 = k * (1.0 - A) * A; m2 = 1.0 - A * A; break;
        }

        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        gg = g; kk = k; rate = fs;
    }

    // Respuesta en magnitud (dB) a la frecuencia f. El filtro TPT equivale a la transformada
    // bilineal del prototipo analógico, así que basta evaluar este con s = j*tan(pi f/fs)/g.
    double magnitudeDb (double f) const noexcept
    {
        const double w = std::tan (kPi * std::min (f, 0.4999 * rate) / rate) / gg;
        // D(s) = s^2 + k s + 1  con s = j w
        const double dr = 1.0 - w * w, di = kk * w;
        const double d2 = dr * dr + di * di;
        // v1/x = s/D (pasabanda), v2/x = 1/D (pasabajos)
        const double bpr = (w * di) / d2, bpi = (w * dr) / d2;       // (j w) * conj(D) / |D|^2
        const double lpr = dr / d2,      lpi = -di / d2;
        const double hr = m0 + m1 * bpr + m2 * lpr;
        const double hi = m1 * bpi + m2 * lpi;
        return 10.0 * std::log10 (std::max (hr * hr + hi * hi, 1.0e-24));
    }

    void reset() noexcept { ic1 = ic2 = 0.0; }

    float process (float x) noexcept
    {
        const double v3 = (double) x - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return (float) (m0 * x + m1 * v1 + m2 * v2);
    }

    double a1 = 0, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0, ic1 = 0, ic2 = 0;
    double gg = 1, kk = 1, rate = 48000;
};

//==============================================================================
// Crossover Linkwitz-Riley de 4º orden: low + high suman plano (pasa-todo).
struct LR4
{
    void set (double fs, double freq) noexcept
    {
        for (auto* f : { &lp1, &lp2 }) f->set (Svf::Mode::lowpass, fs, freq, 0.70710678);
        for (auto* f : { &hp1, &hp2 }) f->set (Svf::Mode::highpass, fs, freq, 0.70710678);
    }
    void reset() noexcept { lp1.reset(); lp2.reset(); hp1.reset(); hp2.reset(); }
    void split (float x, float& lo, float& hi) noexcept { lo = lp2.process (lp1.process (x)); hi = hp2.process (hp1.process (x)); }
    float allpass (float x) noexcept { float lo, hi; split (x, lo, hi); return lo + hi; }

    Svf lp1, lp2, hp1, hp2;
};

// Divide una señal en hasta 4 bandas con compensación de fase: la suma de las bandas es plana.
struct Splitter
{
    static constexpr int kMaxBands = 4;

    void set (double fs, const std::vector<double>& crossovers) noexcept
    {
        numBands = std::clamp ((int) crossovers.size() + 1, 1, kMaxBands);
        for (int i = 0; i < numBands - 1; ++i)
            xo[(size_t) i].set (fs, crossovers[(size_t) i]);

        // banda b necesita los pasa-todo de los crossovers c > b (los que no atravesó)
        for (int b = 0; b < numBands; ++b)
            for (int c = 0; c < numBands - 1; ++c)
                if (c > b) ap[(size_t) b][(size_t) c].set (fs, crossovers[(size_t) c]);
    }

    void reset() noexcept
    {
        for (auto& x : xo) x.reset();
        for (auto& row : ap) for (auto& a : row) a.reset();
    }

    void process (float x, float* bands) noexcept
    {
        float rest = x;
        for (int c = 0; c < numBands - 1; ++c)
        {
            float lo, hi;
            xo[(size_t) c].split (rest, lo, hi);
            bands[c] = lo;
            rest = hi;
        }
        bands[numBands - 1] = rest;

        for (int b = 0; b < numBands - 1; ++b)
            for (int c = b + 1; c < numBands - 1; ++c)
                bands[b] = ap[(size_t) b][(size_t) c].allpass (bands[b]);
    }

    int numBands = 1;
    std::array<LR4, kMaxBands - 1> xo;
    std::array<std::array<LR4, kMaxBands - 1>, kMaxBands> ap;
};

// Cadena de pasa-todo con la MISMA fase que un Splitter (o un LR4): se aplica a la señal seca
// para que, al mezclarla con la procesada (Dry/Wet), ambas estén en fase y no haya filtro peine.
struct AllpassChain
{
    void set (double fs, const std::vector<double>& crossovers) noexcept
    {
        n = std::min ((int) crossovers.size(), 3);
        for (auto& ch : ap)
            for (int k = 0; k < n; ++k) ch[(size_t) k].set (fs, crossovers[(size_t) k]);
    }
    void reset() noexcept { for (auto& ch : ap) for (auto& a : ch) a.reset(); }
    void process (float* L, float* R, int num) noexcept
    {
        for (int k = 0; k < n; ++k)
            for (int i = 0; i < num; ++i)
            {
                L[i] = ap[0][(size_t) k].allpass (L[i]);
                R[i] = ap[1][(size_t) k].allpass (R[i]);
            }
    }
    std::array<std::array<LR4, 3>, 2> ap;
    int n = 0;
};

//==============================================================================
// Detector de nivel con ataque y release independientes (en dominio lineal, valor absoluto)
struct Envelope
{
    void set (double fs, double attackS, double releaseS) noexcept
    {
        att = onePoleCoef (attackS, fs);
        rel = onePoleCoef (releaseS, fs);
    }
    void reset (float v = 0.0f) noexcept { env = v; }
    float process (float x) noexcept
    {
        const float a = std::fabs (x);
        env = a > env ? att * env + (1.0f - att) * a : rel * env + (1.0f - rel) * a;
        return env;
    }
    float att = 0.0f, rel = 0.0f, env = 0.0f;
};

// Detector RMS (media cuadrática con un polo)
struct RmsDetector
{
    void set (double fs, double windowS) noexcept { c = onePoleCoef (windowS, fs); }
    void reset() noexcept { ms = 0.0f; }
    float process (float x) noexcept { ms = c * ms + (1.0f - c) * x * x; return std::sqrt (ms); }
    float c = 0.0f, ms = 0.0f;
};

// Curva de un compresor (rodilla suave), devuelve la reducción en dB (>= 0)
inline float compressorGainReduction (float levelDb, float thresholdDb, float ratio, float kneeDb) noexcept
{
    const float over = levelDb - thresholdDb;
    const float slope = 1.0f - 1.0f / std::max (ratio, 1.0f);
    if (kneeDb > 0.0f && std::fabs (over) <= kneeDb * 0.5f)
        return slope * (over + kneeDb * 0.5f) * (over + kneeDb * 0.5f) / (2.0f * kneeDb);
    return over > 0.0f ? slope * over : 0.0f;
}

// Suavizado de ganancia en dB con ataque/release (para compresores)
struct GainSmoother
{
    void set (double fs, double attackS, double releaseS) noexcept { att = onePoleCoef (attackS, fs); rel = onePoleCoef (releaseS, fs); }
    void reset() noexcept { gr = 0.0f; }
    float process (float targetGr) noexcept
    {
        const float c = targetGr > gr ? att : rel;
        gr = c * gr + (1.0f - c) * targetGr;
        return gr;
    }
    float att = 0.0f, rel = 0.0f, gr = 0.0f;
};

//==============================================================================
// Línea de retardo simple (enteros)
struct Delay
{
    void setMax (int maxSamples) { buf.assign ((size_t) std::max (1, maxSamples + 1), 0.0f); pos = 0; }
    void reset() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }
    float process (float x, int delay) noexcept
    {
        const int n = (int) buf.size();
        buf[(size_t) pos] = x;
        int r = pos - std::clamp (delay, 0, n - 1);
        if (r < 0) r += n;
        pos = (pos + 1) % n;
        return buf[(size_t) r];
    }
    std::vector<float> buf;
    int pos = 0;
};

//==============================================================================
// Oversampling 2x con filtros FIR de media banda (fase lineal, ~95 dB de rechazo).
// Latencia total (subir + bajar) = kLatency muestras a la frecuencia normal.
class Oversampler2x
{
public:
    static constexpr int kTaps = 63;
    static constexpr int kLatency = (kTaps - 1) / 2;   // 31 muestras

    Oversampler2x()
    {
        const int M = (kTaps - 1) / 2;
        const double beta = 9.0;
        auto bessel0 = [] (double x)
        {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; }
            return sum;
        };
        for (int n = 0; n < kTaps; ++n)
        {
            const double t = n - M;
            const double sinc = t == 0 ? 1.0 : std::sin (kPi * 0.5 * t) / (kPi * 0.5 * t);
            const double r = (double) (n - M) / M;
            const double w = bessel0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / bessel0 (beta);
            h[(size_t) n] = 0.5 * sinc * w;
        }
        double sum = 0.0;
        for (double v : h) sum += v;
        for (double& v : h) v /= sum;                   // ganancia DC exacta = 1
        reset();
    }

    void reset() noexcept { upHist.fill (0.0f); downHist.fill (0.0f); upPos = downPos = 0; }

    // Una muestra de entrada -> dos muestras a 2x
    void up (float x, float& y0, float& y1) noexcept
    {
        upHist[(size_t) upPos] = x;
        // salida par: usa coeficientes pares; impar: coeficientes impares (relleno con ceros + ganancia 2)
        double a = 0.0, b = 0.0;
        int idx = upPos;
        for (int k = 0; k < (kTaps + 1) / 2; ++k)
        {
            const float s = upHist[(size_t) idx];
            a += h[(size_t) (2 * k)] * s;
            if (2 * k + 1 < kTaps) b += h[(size_t) (2 * k + 1)] * s;
            idx = idx == 0 ? kHist - 1 : idx - 1;
        }
        upPos = (upPos + 1) % kHist;
        y0 = (float) (2.0 * a);
        y1 = (float) (2.0 * b);
    }

    // Dos muestras a 2x -> una muestra de salida (se filtra en la muestra par: retardo entero)
    float down (float x0, float x1) noexcept
    {
        downHist[(size_t) downPos] = x0;
        double acc = 0.0;
        int idx = downPos;
        for (int k = 0; k < kTaps; ++k)
        {
            acc += h[(size_t) k] * downHist[(size_t) idx];
            idx = idx == 0 ? kHistD - 1 : idx - 1;
        }
        downPos = (downPos + 1) % kHistD;
        downHist[(size_t) downPos] = x1;
        downPos = (downPos + 1) % kHistD;
        return (float) acc;
    }

private:
    static constexpr int kHist = (kTaps + 1) / 2 + 1;
    static constexpr int kHistD = kTaps + 1;
    std::array<double, kTaps> h {};
    std::array<float, kHist> upHist {};
    std::array<float, kHistD> downHist {};
    int upPos = 0, downPos = 0;
};

//==============================================================================
// Medidor de sonoridad (LUFS momentáneo, 400 ms) con ponderación K (ITU-R BS.1770)
class LoudnessMeter
{
public:
    void prepare (double fs)
    {
        sampleRate = fs;
        for (auto& ch : stage)
        {
            ch[0].set (Svf::Mode::highShelf, fs, 1681.97, 0.7072, 3.99984);
            ch[1].set (Svf::Mode::highpass, fs, 38.13, 0.5003);
        }
        window.assign ((size_t) std::max (1.0, 0.4 * fs), 0.0f);
        reset();
    }
    void reset() { for (auto& ch : stage) for (auto& f : ch) f.reset(); std::fill (window.begin(), window.end(), 0.0f); sum = 0.0; pos = 0; }

    void process (float l, float r) noexcept
    {
        const float kl = stage[0][1].process (stage[0][0].process (l));
        const float kr = stage[1][1].process (stage[1][0].process (r));
        const float p = kl * kl + kr * kr;
        sum += (double) p - (double) window[(size_t) pos];
        window[(size_t) pos] = p;
        pos = (pos + 1) % (int) window.size();
    }

    float lufs() const noexcept
    {
        const double ms = std::max (sum / (double) window.size(), 1.0e-12);
        return (float) (-0.691 + 10.0 * std::log10 (ms));
    }

private:
    double sampleRate = 48000.0;
    std::array<std::array<Svf, 2>, 2> stage;
    std::vector<float> window;
    double sum = 0.0;
    int pos = 0;
};

//==============================================================================
// Curvas de saturación (pendiente 1 en el origen)
inline float satSoft (float x) noexcept { return std::tanh (x); }
inline float satTape (float x) noexcept { return 0.63661977f * std::atan (1.5707963f * x); }
inline float satTube (float x) noexcept
{
    constexpr float b = 0.25f;
    const float tb = std::tanh (b);
    return (std::tanh (x + b) - tb) / (1.0f - tb * tb);
}
inline float satRetro (float x) noexcept    // asimétrica y áspera
{
    return x >= 0.0f ? 1.0f - std::exp (-x) : -(1.0f - std::exp (1.5f * x)) / 1.5f;
}

// Quita componente continua (pasa-altos de un polo a ~8 Hz)
struct DcBlocker
{
    void set (double fs) noexcept { r = (float) std::exp (-2.0 * kPi * 8.0 / fs); }
    void reset() noexcept { x1 = y1 = 0.0f; }
    float process (float x) noexcept { const float y = x - x1 + r * y1; x1 = x; y1 = y; return y; }
    float r = 0.999f, x1 = 0.0f, y1 = 0.0f;
};

} // namespace apex
