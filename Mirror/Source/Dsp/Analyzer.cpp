#include "Analyzer.h"
#include "Fft.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace mirror
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kDefaultRootHz = 261.6255653;     // C3 en Ableton (MIDI 60)

    int nextPow2 (int v)
    {
        int p = 1;
        while (p < v)
            p <<= 1;
        return p;
    }

    bool cancelled (const std::atomic<bool>* c) { return c != nullptr && c->load (std::memory_order_relaxed); }

    float median (std::vector<float> v)
    {
        if (v.empty())
            return 0.0f;
        const auto mid = v.begin() + (long) (v.size() / 2);
        std::nth_element (v.begin(), mid, v.end());
        return *mid;
    }

    float percentile (std::vector<float> v, double p)
    {
        if (v.empty())
            return 0.0f;
        const auto idx = (size_t) std::clamp ((double) (v.size() - 1) * p, 0.0, (double) (v.size() - 1));
        std::nth_element (v.begin(), v.begin() + (long) idx, v.end());
        return v[idx];
    }

    // Ventana Hann periódica (suma de cuadrados constante al solapar 4 veces)
    std::vector<float> hann (int n)
    {
        std::vector<float> w ((size_t) n);
        for (int i = 0; i < n; ++i)
            w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / n));
        return w;
    }

    // Calcula el espectro de un cuadro centrado en "centre" (con ceros fuera del audio)
    void frameSpectrum (const std::vector<float>& x, double centre, const std::vector<float>& win,
                        const Fft& fft, std::vector<float>& re, std::vector<float>& im)
    {
        const int n = (int) win.size();
        const int m = fft.size();
        std::fill (re.begin(), re.end(), 0.0f);
        std::fill (im.begin(), im.end(), 0.0f);

        const long start = (long) std::lround (centre) - n / 2;
        for (int i = 0; i < n; ++i)
        {
            const long idx = start + i;
            if (idx >= 0 && idx < (long) x.size())
                re[(size_t) i] = x[(size_t) idx] * win[(size_t) i];
        }

        // Fase referida al centro de la ventana: rotar para que el centro quede en 0
        std::rotate (re.begin(), re.begin() + n / 2, re.begin() + m);
        fft.forward (re.data(), im.data());
    }

    float wrapPhase (float p)
    {
        while (p > (float) kPi)  p -= (float) (2.0 * kPi);
        while (p < (float) -kPi) p += (float) (2.0 * kPi);
        return p;
    }

    struct QualitySpec
    {
        double hopSeconds;
        int partials;
        int bands;
        int bellWindow;         // a 44.1 kHz
        int spectralWindow;     // a 44.1 kHz (Drums usa la mitad, Texture el doble)
    };

    QualitySpec specFor (Quality q)
    {
        switch (q)
        {
            case Quality::Eco:    return { 0.010,  24, 16, 2048, 1024 };
            case Quality::High:   return { 0.0025, 96, 32, 8192, 2048 };
            case Quality::Ultra:  return { 0.002, 160, 40, 8192, 4096 };
            case Quality::Normal:
            case Quality::count:
            default:              return { 0.005,  48, 24, 4096, 2048 };
        }
    }

    int scaledWindow (int at44k, double sr)
    {
        return nextPow2 ((int) std::lround (at44k * sr / 44100.0));
    }

    void makeOverview (Model& m, const std::vector<float>& x)
    {
        m.waveMin.assign (Model::kWaveColumns, 0.0f);
        m.waveMax.assign (Model::kWaveColumns, 0.0f);
        const size_t n = x.size();
        if (n == 0)
            return;

        for (int c = 0; c < Model::kWaveColumns; ++c)
        {
            const size_t a = n * (size_t) c / Model::kWaveColumns;
            const size_t b = std::max (a + 1, n * (size_t) (c + 1) / Model::kWaveColumns);
            float lo = 0.0f, hi = 0.0f;
            for (size_t i = a; i < b && i < n; ++i)
            {
                lo = std::min (lo, x[i]);
                hi = std::max (hi, x[i]);
            }
            m.waveMin[(size_t) c] = lo;
            m.waveMax[(size_t) c] = hi;
        }
    }

    double meanSquare (const std::vector<float>& x, double centre, int len)
    {
        const long a = (long) std::lround (centre) - len / 2;
        double s = 0.0;
        for (int i = 0; i < len; ++i)
        {
            const long idx = a + i;
            if (idx >= 0 && idx < (long) x.size())
                s += (double) x[(size_t) idx] * x[(size_t) idx];
        }
        return s / std::max (1, len);
    }

    //==========================================================================
    // Bandas de ruido logarítmicas
    void setupBands (Model& m, int count, double sr)
    {
        const double lo = 30.0, hi = std::min (20000.0, 0.49 * sr);
        m.numBands = count;
        m.bandLo.resize ((size_t) count);
        m.bandHi.resize ((size_t) count);
        for (int b = 0; b < count; ++b)
        {
            m.bandLo[(size_t) b] = (float) (lo * std::pow (hi / lo, (double) b / count));
            m.bandHi[(size_t) b] = (float) (lo * std::pow (hi / lo, (double) (b + 1) / count));
        }
    }

    //==========================================================================
    // Motor aditivo: Tonal, Voice (armónicos que siguen a f0) y Bell (parciales fijos inarmónicos)
    bool analyseAdditive (Model& m, const std::vector<float>& x, double sr, const PitchTrack& pitch,
                          const std::atomic<bool>* cancel)
    {
        const auto spec = specFor (m.quality);
        const bool bell = (m.type == SourceType::Bell);
        const double hopS = spec.hopSeconds * sr;

        m.hopSeconds = spec.hopSeconds;
        m.numFrames = (int) std::ceil ((double) x.size() / hopS) + 1;
        setupBands (m, spec.bands, sr);

        // ---- f0 por cuadro (relleno donde no hay tono)
        std::vector<float> voicedF0;
        for (size_t i = 0; i < pitch.f0.size(); ++i)
            if (pitch.f0[i] > 0.0f && pitch.aper[i] < 0.3f)
                voicedF0.push_back (pitch.f0[i]);

        const double voicedFrac = pitch.f0.empty() ? 0.0 : (double) voicedF0.size() / (double) pitch.f0.size();

        auto pitchAt = [&] (double seconds, float& aperOut) -> float
        {
            if (pitch.f0.empty())
            {
                aperOut = 1.0f;
                return 0.0f;
            }
            const auto i = (size_t) std::clamp ((long) std::lround (seconds / pitch.hopSeconds), 0L, (long) pitch.f0.size() - 1);
            aperOut = pitch.aper[i];
            return pitch.f0[i];
        };

        m.f0.assign ((size_t) m.numFrames, 0.0f);
        std::vector<float> voicing ((size_t) m.numFrames, 1.0f);
        {
            for (int t = 0; t < m.numFrames; ++t)
            {
                float ap = 1.0f;
                const float f = pitchAt (t * spec.hopSeconds, ap);
                const bool voiced = f > 0.0f && ap < 0.3f;
                m.f0[(size_t) t] = voiced ? f : 0.0f;
                voicing[(size_t) t] = bell ? 1.0f : (float) std::clamp ((0.45 - ap) / 0.25, 0.0, 1.0);
            }

            // Relleno: copiar el f0 sonoro más cercano
            float last = 0.0f;
            for (int t = 0; t < m.numFrames; ++t)
                if (m.f0[(size_t) t] > 0.0f) last = m.f0[(size_t) t]; else if (last > 0.0f) m.f0[(size_t) t] = last;
            last = 0.0f;
            for (int t = m.numFrames - 1; t >= 0; --t)
                if (m.f0[(size_t) t] > 0.0f) last = m.f0[(size_t) t]; else if (last > 0.0f) m.f0[(size_t) t] = last;
        }

        // ---- Altura base
        m.pitched = voicedFrac > 0.3 && ! voicedF0.empty();
        m.rootHz = m.pitched ? (double) median (voicedF0) : kDefaultRootHz;

        for (auto& f : m.f0)
            if (f <= 0.0f)
                f = (float) m.rootHz;

        // ---- Ventana de análisis
        int n = 0;
        if (bell)
        {
            n = scaledWindow (spec.bellWindow, sr);
        }
        else
        {
            const double fLow = std::max (30.0, 0.8 * (voicedF0.empty() ? m.rootHz : (double) percentile (voicedF0, 0.1)));
            n = std::clamp (nextPow2 ((int) std::ceil (3.0 * sr / fLow)), 512, 16384);
        }

        const int mSize = 2 * n;                    // relleno con ceros para interpolar mejor
        const double binHz = sr / mSize;
        const auto win = hann (n);
        const double sumW = std::accumulate (win.begin(), win.end(), 0.0);
        double sumW2 = 0.0;
        for (float w : win) sumW2 += (double) w * w;

        Fft fft (mSize);
        std::vector<float> re ((size_t) mSize), im ((size_t) mSize), mag ((size_t) (mSize / 2 + 1));

        auto computeMag = [&] (double centre)
        {
            frameSpectrum (x, centre, win, fft, re, im);
            for (int j = 0; j <= mSize / 2; ++j)
                mag[(size_t) j] = std::sqrt (re[(size_t) j] * re[(size_t) j] + im[(size_t) j] * im[(size_t) j]);
        };

        // Pico interpolado (parabólico sobre log) cerca de "targetBin" dentro de +-radius bins
        auto findPeak = [&] (double targetBin, double radius, float& freqOut, float& ampOut)
        {
            const int lo = std::max (1, (int) std::floor (targetBin - radius));
            const int hi = std::min (mSize / 2 - 1, (int) std::ceil (targetBin + radius));

            int best = -1;
            float bestMag = 0.0f;
            for (int j = lo; j <= hi; ++j)
                if (mag[(size_t) j] > bestMag && mag[(size_t) j] >= mag[(size_t) (j - 1)] && mag[(size_t) j] >= mag[(size_t) (j + 1)])
                {
                    bestMag = mag[(size_t) j];
                    best = j;
                }

            if (best < 0)
            {
                const int j = std::clamp ((int) std::lround (targetBin), 0, mSize / 2);
                freqOut = (float) (targetBin * binHz);
                ampOut = (float) (2.0 * mag[(size_t) j] / sumW);
                return;
            }

            const double a = std::log (mag[(size_t) (best - 1)] + 1e-12);
            const double b = std::log (mag[(size_t) best] + 1e-12);
            const double c = std::log (mag[(size_t) (best + 1)] + 1e-12);
            const double den = a - 2.0 * b + c;
            const double d = std::abs (den) > 1e-12 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
            const double peakLog = b - 0.25 * (a - c) * d;

            freqOut = (float) ((best + d) * binHz);
            ampOut = (float) (2.0 * std::exp (peakLog) / sumW);
        };

        // ---- Parciales fijos para campanas: picos del espectro promedio
        std::vector<double> bellBins;
        int bellRoot = -1;
        if (bell)
        {
            std::vector<double> avg ((size_t) (mSize / 2 + 1), 0.0);
            const int framesToAverage = std::min (m.numFrames, (int) std::ceil (2.0 / spec.hopSeconds));
            const int stride = std::max (1, (int) std::lround (0.01 / spec.hopSeconds));
            for (int t = 0; t < framesToAverage; t += stride)
            {
                if (cancelled (cancel))
                    return false;
                computeMag (t * hopS);
                for (size_t j = 0; j < avg.size(); ++j)
                    avg[j] += mag[j];
            }

            const double maxAvg = *std::max_element (avg.begin(), avg.end());
            std::vector<std::pair<double, int>> peaks;
            const int minBin = (int) std::ceil (25.0 / binHz);
            const int maxBin = (int) std::floor (0.47 * sr / binHz);
            for (int j = std::max (3, minBin); j < std::min ((int) avg.size() - 3, maxBin); ++j)
            {
                bool isMax = true;
                for (int k = -3; k <= 3 && isMax; ++k)
                    if (k != 0 && avg[(size_t) (j + k)] > avg[(size_t) j])
                        isMax = false;
                if (isMax && avg[(size_t) j] > maxAvg * 1e-3)
                    peaks.push_back ({ avg[(size_t) j], j });
            }

            std::sort (peaks.begin(), peaks.end(), [] (auto& a, auto& b) { return a.first > b.first; });
            for (const auto& p : peaks)
            {
                if ((int) bellBins.size() >= spec.partials)
                    break;
                bool farEnough = true;
                for (double b : bellBins)
                    if (std::abs (b - p.second) < 3.0)
                        farEnough = false;
                if (farEnough)
                    bellBins.push_back (p.second);
            }
            std::sort (bellBins.begin(), bellBins.end());

            // Altura: el parcial grave significativo (en sonidos inarmónicos el seguimiento de f0 no sirve)
            if (! bellBins.empty())
            {
                double strongest = 0.0;
                for (double b : bellBins)
                    strongest = std::max (strongest, avg[(size_t) b]);
                for (size_t i = 0; i < bellBins.size(); ++i)
                    if (avg[(size_t) bellBins[i]] >= strongest * 0.1)
                    {
                        bellRoot = (int) i;
                        m.rootHz = bellBins[i] * binHz;
                        m.pitched = true;
                        break;
                    }
            }
        }

        // ---- Cuadro por cuadro
        const int numP = bell ? (int) bellBins.size() : spec.partials;
        m.numPartials = numP;
        m.partFreq.assign ((size_t) m.numFrames * (size_t) numP, 0.0f);
        m.partAmp.assign ((size_t) m.numFrames * (size_t) numP, 0.0f);
        m.noisePower.assign ((size_t) m.numFrames * (size_t) m.numBands, 0.0f);

        std::vector<std::uint8_t> occupied ((size_t) (mSize / 2 + 1));
        const int lobe = 2 * (mSize / n) + 1;      // ancho del lóbulo principal de Hann (en bins)

        for (int t = 0; t < m.numFrames; ++t)
        {
            if (cancelled (cancel))
                return false;

            const double centre = t * hopS;
            computeMag (centre);

            float* pf = m.partFreq.data() + (size_t) t * (size_t) numP;
            float* pa = m.partAmp.data() + (size_t) t * (size_t) numP;
            const float f0t = m.f0[(size_t) t];
            const float wv = voicing[(size_t) t];

            std::fill (occupied.begin(), occupied.end(), (std::uint8_t) 0);

            for (int k = 0; k < numP; ++k)
            {
                double targetBin, radius;
                if (bell)
                {
                    targetBin = bellBins[(size_t) k];
                    radius = 2.0;
                }
                else
                {
                    targetBin = (k + 1) * f0t / binHz;
                    radius = std::max (1.0, 0.3 * f0t / binHz);
                }

                if (targetBin * binHz > 0.47 * sr)
                {
                    pf[k] = (float) (targetBin * binHz);
                    pa[k] = 0.0f;
                    continue;
                }

                float f = 0.0f, a = 0.0f;
                findPeak (targetBin, radius, f, a);
                pf[k] = f;
                pa[k] = a * wv;

                if (wv > 0.5f)
                {
                    const int c = (int) std::lround (f / binHz);
                    for (int j = std::max (0, c - lobe); j <= std::min (mSize / 2, c + lobe); ++j)
                        occupied[(size_t) j] = 1;
                }
            }

            // Ruido residual por banda (lo que no explican los parciales)
            float* np = m.noisePower.data() + (size_t) t * (size_t) m.numBands;
            for (int b = 0; b < m.numBands; ++b)
            {
                const int j0 = std::max (1, (int) std::ceil (m.bandLo[(size_t) b] / binHz));
                const int j1 = std::min (mSize / 2 - 1, (int) std::floor (m.bandHi[(size_t) b] / binHz));
                double sum = 0.0;
                int total = 0, free = 0;
                for (int j = j0; j <= j1; ++j)
                {
                    ++total;
                    if (! occupied[(size_t) j])
                    {
                        ++free;
                        sum += (double) mag[(size_t) j] * mag[(size_t) j];
                    }
                }
                if (free > 0 && total > 0)
                    np[b] = (float) (sum * ((double) total / free) * 2.0 / ((double) mSize * sumW2));
            }

            // Corrección de envolvente: la ventana larga suaviza los ataques; se compara con
            // la energía real en una ventana corta y se ajusta (quita el "pre-eco").
            double modelE = 0.0;
            for (int k = 0; k < numP; ++k)
                modelE += 0.5 * (double) pa[k] * pa[k];
            for (int b = 0; b < m.numBands; ++b)
                modelE += np[b];

            const int shortLen = (int) std::lround (std::clamp (2.0 * sr / std::max (20.0f, f0t), 0.004 * sr, 0.03 * sr));
            const double realE = meanSquare (x, centre, shortLen);

            if (modelE > 1e-14)
            {
                const double g = std::sqrt (realE / modelE);
                const float ga = (float) std::min (g, 2.0);
                for (int k = 0; k < numP; ++k)
                    pa[k] *= ga;
                for (int b = 0; b < m.numBands; ++b)
                    np[b] *= ga * ga;
            }
        }

        // Campana: afinar la altura con la frecuencia medida del parcial base
        if (bell && bellRoot >= 0)
        {
            float maxA = 0.0f;
            for (int t = 0; t < m.numFrames; ++t)
                maxA = std::max (maxA, m.partAmp[(size_t) t * (size_t) numP + (size_t) bellRoot]);
            std::vector<float> fr;
            for (int t = 0; t < m.numFrames; ++t)
                if (m.partAmp[(size_t) t * (size_t) numP + (size_t) bellRoot] > 0.2f * maxA)
                    fr.push_back (m.partFreq[(size_t) t * (size_t) numP + (size_t) bellRoot]);
            if (! fr.empty())
                m.rootHz = median (fr);
        }

        return true;
    }

    //==========================================================================
    // Motor espectral: Drums y Texture
    bool analyseSpectral (Model& m, const std::vector<float>& x, double sr, const PitchTrack& pitch,
                          const std::atomic<bool>* cancel)
    {
        const auto spec = specFor (m.quality);
        int n = scaledWindow (spec.spectralWindow, sr);
        if (m.type == SourceType::Drums)
            n = std::max (256, n / 2);
        else
            n = std::min (16384, n * 2);

        const int hop = n / 4;
        const int bins = n / 2 + 1;
        m.fftSize = n;
        m.fftHop = hop;
        m.numBins = bins;
        m.hopSeconds = hop / sr;
        m.frameOffset = 2;
        m.numFrames = (int) std::ceil ((double) x.size() / hop) + 2 + m.frameOffset;
        m.diffuse = (m.type == SourceType::Texture);

        // Altura
        std::vector<float> voiced;
        for (size_t i = 0; i < pitch.f0.size(); ++i)
            if (pitch.f0[i] > 0.0f && pitch.aper[i] < 0.25f)
                voiced.push_back (pitch.f0[i]);
        const double vf = pitch.f0.empty() ? 0.0 : (double) voiced.size() / pitch.f0.size();
        m.pitched = vf > 0.5;
        m.rootHz = m.pitched ? (double) median (voiced) : kDefaultRootHz;

        const size_t total = (size_t) m.numFrames * (size_t) bins;
        m.mag.assign (total, 0.0f);
        m.phase.assign (total, 0.0f);
        m.instFreq.assign (total, 0.0f);
        m.peak.assign (total, 0);
        m.transient.assign ((size_t) m.numFrames, 0);

        const auto win = hann (n);
        Fft fft (n);
        std::vector<float> re ((size_t) n), im ((size_t) n);
        std::vector<double> energy ((size_t) m.numFrames, 0.0);

        for (int t = 0; t < m.numFrames; ++t)
        {
            if (cancelled (cancel))
                return false;

            frameSpectrum (x, (double) (t - m.frameOffset) * hop, win, fft, re, im);

            float* mg = m.mag.data() + (size_t) t * bins;
            float* ph = m.phase.data() + (size_t) t * bins;
            float* fr = m.instFreq.data() + (size_t) t * bins;
            const float* prevPh = t > 0 ? m.phase.data() + (size_t) (t - 1) * bins : nullptr;

            double e = 0.0;
            for (int j = 0; j < bins; ++j)
            {
                mg[j] = std::sqrt (re[(size_t) j] * re[(size_t) j] + im[(size_t) j] * im[(size_t) j]);
                ph[j] = std::atan2 (im[(size_t) j], re[(size_t) j]);
                e += (double) mg[j] * mg[j];

                const double expected = 2.0 * kPi * j * hop / n;
                const double dev = prevPh != nullptr ? wrapPhase ((float) (ph[j] - prevPh[j] - expected)) : 0.0;
                fr[j] = (float) ((j + dev * n / (2.0 * kPi * hop)) * sr / n);
            }
            energy[(size_t) t] = e;

            // Componentes tonales: máximos locales claramente sobre su entorno
            std::uint8_t* pk = m.peak.data() + (size_t) t * bins;
            for (int j = 2; j < bins - 2; ++j)
            {
                if (mg[j] < mg[j - 1] || mg[j] < mg[j + 1] || mg[j] < mg[j - 2] || mg[j] < mg[j + 2])
                    continue;

                double local = 0.0;
                int cnt = 0;
                for (int k = std::max (0, j - 10); k <= std::min (bins - 1, j + 10); ++k, ++cnt)
                    local += mg[k];
                if (mg[j] > 3.0 * local / cnt)
                    for (int k = j - 2; k <= j + 2; ++k)
                        pk[k] = 1;
            }
        }

        // Ataques: subidas bruscas de energía
        const double maxE = *std::max_element (energy.begin(), energy.end());
        for (int t = 1; t < m.numFrames; ++t)
        {
            const double prev = std::max (energy[(size_t) (t - 1)], t > 1 ? energy[(size_t) (t - 2)] : 0.0);
            if (energy[(size_t) t] > 2.5 * prev && energy[(size_t) t] > maxE * 1e-4)
                m.transient[(size_t) t] = 1;
        }
        m.transient[(size_t) m.frameOffset] = 1;

        return true;
    }
} // namespace

//==============================================================================
PitchTrack trackPitch (const std::vector<float>& x, double sr, double hopSeconds, double minHz, double maxHz)
{
    PitchTrack out;
    out.hopSeconds = hopSeconds;
    if (x.empty())
        return out;

    const int tauMax = (int) std::ceil (sr / minHz);
    const int tauMin = std::max (2, (int) std::floor (sr / maxHz));
    const int w = tauMax;                            // largo de integración
    const int segment = w + tauMax;
    const int m = nextPow2 (2 * segment);

    Fft fft (m);
    std::vector<float> ar ((size_t) m), ai ((size_t) m), br ((size_t) m), bi ((size_t) m);
    std::vector<double> seg ((size_t) segment), cum ((size_t) segment + 1), d ((size_t) tauMax + 1), dn ((size_t) tauMax + 1);

    double peakRms = 0.0;
    const int frames = (int) std::ceil ((double) x.size() / (hopSeconds * sr)) + 1;
    out.f0.assign ((size_t) frames, 0.0f);
    out.aper.assign ((size_t) frames, 1.0f);
    out.rms.assign ((size_t) frames, 0.0f);

    for (int f = 0; f < frames; ++f)
    {
        const long start = (long) std::lround (f * hopSeconds * sr) - w / 2;

        for (int i = 0; i < segment; ++i)
        {
            const long idx = start + i;
            seg[(size_t) i] = (idx >= 0 && idx < (long) x.size()) ? x[(size_t) idx] : 0.0;
        }

        cum[0] = 0.0;
        for (int i = 0; i < segment; ++i)
            cum[(size_t) i + 1] = cum[(size_t) i] + seg[(size_t) i] * seg[(size_t) i];

        const double e0 = cum[(size_t) w];
        out.rms[(size_t) f] = (float) std::sqrt (e0 / w);
        peakRms = std::max (peakRms, (double) out.rms[(size_t) f]);
        if (e0 < 1e-10)
            continue;

        std::fill (ar.begin(), ar.end(), 0.0f);
        std::fill (ai.begin(), ai.end(), 0.0f);
        std::fill (br.begin(), br.end(), 0.0f);
        std::fill (bi.begin(), bi.end(), 0.0f);
        for (int i = 0; i < w; ++i)
            ar[(size_t) i] = (float) seg[(size_t) i];
        for (int i = 0; i < segment; ++i)
            br[(size_t) i] = (float) seg[(size_t) i];

        fft.forward (ar.data(), ai.data());
        fft.forward (br.data(), bi.data());
        for (int i = 0; i < m; ++i)
        {
            // conj(A) * B
            const float r = ar[(size_t) i] * br[(size_t) i] + ai[(size_t) i] * bi[(size_t) i];
            const float im = ar[(size_t) i] * bi[(size_t) i] - ai[(size_t) i] * br[(size_t) i];
            ar[(size_t) i] = r;
            ai[(size_t) i] = im;
        }
        fft.inverse (ar.data(), ai.data());

        double running = 0.0;
        dn[0] = 1.0;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            const double et = cum[(size_t) (tau + w)] - cum[(size_t) tau];
            d[(size_t) tau] = std::max (0.0, e0 + et - 2.0 * ar[(size_t) tau]);
            running += d[(size_t) tau];
            dn[(size_t) tau] = running > 0.0 ? d[(size_t) tau] * tau / running : 1.0;
        }

        int best = -1;
        for (int tau = tauMin; tau < tauMax; ++tau)
            if (dn[(size_t) tau] < 0.15)
            {
                while (tau + 1 < tauMax && dn[(size_t) tau + 1] < dn[(size_t) tau])
                    ++tau;
                best = tau;
                break;
            }

        if (best < 0)
        {
            double lo = 1e9;
            for (int tau = tauMin; tau < tauMax; ++tau)
                if (dn[(size_t) tau] < lo)
                {
                    lo = dn[(size_t) tau];
                    best = tau;
                }
        }

        if (best <= tauMin || best >= tauMax)
            continue;

        const double a = dn[(size_t) best - 1], b = dn[(size_t) best], c = dn[(size_t) best + 1];
        const double den = a - 2.0 * b + c;
        const double shift = std::abs (den) > 1e-12 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;

        out.f0[(size_t) f] = (float) (sr / (best + shift));
        out.aper[(size_t) f] = (float) std::clamp (b, 0.0, 1.0);
    }

    // Cuadros muy silenciosos no cuentan
    for (int f = 0; f < frames; ++f)
        if (out.rms[(size_t) f] < peakRms * 0.01)
        {
            out.f0[(size_t) f] = 0.0f;
            out.aper[(size_t) f] = 1.0f;
        }

    // Mediana de 5 sobre los cuadros con tono (quita saltos de octava aislados)
    std::vector<float> smoothed = out.f0;
    for (int f = 2; f + 2 < frames; ++f)
    {
        if (out.f0[(size_t) f] <= 0.0f)
            continue;
        std::vector<float> win;
        for (int k = -2; k <= 2; ++k)
            if (out.f0[(size_t) (f + k)] > 0.0f)
                win.push_back (out.f0[(size_t) (f + k)]);
        if (win.size() >= 3)
            smoothed[(size_t) f] = median (win);
    }
    out.f0 = smoothed;
    return out;
}

//==============================================================================
SourceFeatures measureFeatures (const std::vector<float>& x, double sr, const PitchTrack& pitch)
{
    SourceFeatures f;
    f.duration = (double) x.size() / sr;
    if (x.empty())
        return f;

    // Fracción con altura clara (entre los cuadros con sonido)
    int loud = 0, voiced = 0;
    std::vector<float> vf;
    const float peakRms = pitch.rms.empty() ? 0.0f : *std::max_element (pitch.rms.begin(), pitch.rms.end());
    for (size_t i = 0; i < pitch.rms.size(); ++i)
    {
        if (pitch.rms[i] < peakRms * 0.05f)
            continue;
        ++loud;
        if (pitch.f0[i] > 0.0f && pitch.aper[i] < 0.25f)
        {
            ++voiced;
            vf.push_back (pitch.f0[i]);
        }
    }
    f.voicedFraction = loud > 0 ? (double) voiced / loud : 0.0;
    f.medianF0 = median (vf);

    // Caída de altura al inicio: f0 en los primeros 40 ms con sonido vs la mediana
    if (f.medianF0 > 0.0)
    {
        double early = 0.0;
        int firstLoud = -1;
        for (size_t i = 0; i < pitch.rms.size(); ++i)
            if (pitch.rms[i] >= peakRms * 0.05f) { firstLoud = (int) i; break; }
        if (firstLoud >= 0)
            for (int i = firstLoud; i < (int) pitch.f0.size() && (i - firstLoud) * pitch.hopSeconds <= 0.04; ++i)
                if (pitch.f0[(size_t) i] > 0.0f)
                    early = std::max (early, (double) pitch.f0[(size_t) i]);
        if (early > 0.0)
            f.pitchSweep = std::max (0.0, 12.0 * std::log2 (early / f.medianF0));
    }

    // Ataque y caída
    if (! pitch.rms.empty())
    {
        const auto peakIt = std::max_element (pitch.rms.begin(), pitch.rms.end());
        const double peakPos = (double) (peakIt - pitch.rms.begin()) / pitch.rms.size();
        const size_t third = pitch.rms.size() * 2 / 3;
        double tail = 0.0;
        for (size_t i = third; i < pitch.rms.size(); ++i)
            tail += pitch.rms[i];
        tail /= std::max<size_t> (1, pitch.rms.size() - third);
        const double tailRatio = *peakIt > 0.0f ? tail / *peakIt : 1.0;
        const double attackTime = (double) (peakIt - pitch.rms.begin()) * pitch.hopSeconds;
        f.attackDecay = (attackTime < 0.05 && peakPos < 0.2) ? std::clamp (1.0 - tailRatio / 0.3, 0.0, 1.0) : 0.0;
    }

    // Picos estables: energía en los 40 picos más fuertes del espectro promedio
    {
        const int n = nextPow2 ((int) (4096 * sr / 44100.0));
        const auto win = hann (n);
        Fft fft (n);
        std::vector<float> re ((size_t) n), im ((size_t) n);
        std::vector<double> avg ((size_t) (n / 2 + 1), 0.0);
        const int frames = std::max (1, (int) std::min<size_t> (x.size() / (size_t) (n / 2), 60));
        const double step = (double) x.size() / frames;
        for (int i = 0; i < frames; ++i)
        {
            frameSpectrum (x, (i + 0.5) * step, win, fft, re, im);
            for (size_t j = 0; j < avg.size(); ++j)
                avg[j] += (double) re[j] * re[j] + (double) im[j] * im[j];
        }

        const double total = std::accumulate (avg.begin(), avg.end(), 0.0);
        std::vector<double> peaks;
        for (size_t j = 3; j + 3 < avg.size(); ++j)
        {
            bool isMax = true;
            for (int k = -3; k <= 3 && isMax; ++k)
                if (k != 0 && avg[(size_t) ((long) j + k)] > avg[j])
                    isMax = false;
            if (isMax)
                peaks.push_back (avg[j - 1] + avg[j] + avg[j + 1]);
        }
        std::vector<std::pair<double, size_t>> ranked;
        for (size_t j = 3; j + 3 < avg.size(); ++j)
        {
            bool isMax = true;
            for (int k = -3; k <= 3 && isMax; ++k)
                if (k != 0 && avg[(size_t) ((long) j + k)] > avg[j])
                    isMax = false;
            if (isMax)
                ranked.push_back ({ avg[j - 1] + avg[j] + avg[j + 1], j });
        }
        std::sort (ranked.begin(), ranked.end(), [] (auto& a, auto& b) { return a.first > b.first; });

        std::sort (peaks.begin(), peaks.end(), std::greater<double>());
        double top = 0.0;
        for (size_t i = 0; i < std::min<size_t> (40, peaks.size()); ++i)
            top += peaks[i];
        f.peakiness = total > 0.0 ? top / total : 0.0;

        // Armonicidad: de los 12 picos más fuertes, cuánta energía cae en múltiplos enteros de f0
        if (f.medianF0 > 0.0 && ! ranked.empty())
        {
            const double binHz = sr / n;
            double inTune = 0.0, all = 0.0;
            for (size_t i = 0; i < std::min<size_t> (12, ranked.size()); ++i)
            {
                // Refinar la frecuencia del pico (parabólico)
                const size_t j = ranked[i].second;
                const double a = std::log (avg[j - 1] + 1e-20), b = std::log (avg[j] + 1e-20), c = std::log (avg[j + 1] + 1e-20);
                const double den = a - 2.0 * b + c;
                const double d = std::abs (den) > 1e-12 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
                const double ratio = (j + d) * binHz / f.medianF0;
                const double nearest = std::max (1.0, std::round (ratio));
                all += ranked[i].first;
                if (std::abs (ratio - nearest) / nearest < 0.03)
                    inTune += ranked[i].first;
            }
            f.harmonicity = all > 0.0 ? inTune / all : 1.0;
        }
    }

    return f;
}

SourceType detectType (const SourceFeatures& f)
{
    // Golpe corto sin altura estable (o con la caída típica de un bombo)
    if (f.attackDecay > 0.5 && f.duration < 2.5 && (f.voicedFraction < 0.5 || f.pitchSweep > 5.0))
        return SourceType::Drums;
    // Picos estables que no son múltiplos enteros: campana / metálico
    if (f.peakiness > 0.6 && f.harmonicity < 0.8)
        return SourceType::Bell;
    if (f.voicedFraction > 0.35)
        return SourceType::Tonal;
    return SourceType::Texture;
}

//==============================================================================
std::shared_ptr<Model> analyze (std::vector<float> x, double sr, SourceType requested, Quality quality,
                                const std::atomic<bool>* cancel)
{
    if (x.empty() || sr <= 0.0)
        return nullptr;

    x.resize (std::min (x.size(), (size_t) (kMaxSeconds * sr)));

    // Quitar DC y normalizar a -1 dB
    const double mean = std::accumulate (x.begin(), x.end(), 0.0) / (double) x.size();
    float peak = 0.0f;
    for (auto& s : x)
    {
        s = (float) (s - mean);
        peak = std::max (peak, std::abs (s));
    }
    if (peak < 1e-6f)
        return nullptr;
    for (auto& s : x)
        s *= 0.89f / peak;

    // Quitar silencio final (< -70 dB), dejando 20 ms
    {
        size_t last = x.size();
        while (last > 0 && std::abs (x[last - 1]) < 3.2e-4f)
            --last;
        x.resize (std::min (x.size(), last + (size_t) (0.02 * sr)));
    }

    auto model = std::make_shared<Model>();
    model->sourceRate = sr;
    model->numSamples = (int) x.size();
    model->duration = (double) x.size() / sr;
    model->quality = quality;

    const auto pitch = trackPitch (x, sr);
    if (cancelled (cancel))
        return nullptr;

    SourceType type = requested;
    if (type == SourceType::Auto || type == SourceType::count)
        type = detectType (measureFeatures (x, sr, pitch));

    model->type = type;
    model->engine = engineFor (type);

    const bool ok = model->engine == Engine::Additive ? analyseAdditive (*model, x, sr, pitch, cancel)
                                                       : analyseSpectral (*model, x, sr, pitch, cancel);
    if (! ok || cancelled (cancel))
        return nullptr;

    makeOverview (*model, x);

    // Nivel por cuadro (para la vista)
    model->frameLevel.resize ((size_t) model->numFrames);
    for (int t = 0; t < model->numFrames; ++t)
    {
        const double ms = meanSquare (x, (t - model->frameOffset) * model->hopSeconds * sr, std::max (32, (int) (model->hopSeconds * sr)));
        model->frameLevel[(size_t) t] = (float) (10.0 * std::log10 (ms + 1e-12));
    }

    return model;
}

} // namespace mirror
