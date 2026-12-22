// Pruebas del motor de análisis de Vision (sin JUCE):
//   g++ -std=c++17 -O2 -Wall -Wextra -ISource tests/dsp_test.cpp Source/Dsp/*.cpp -o dsp_test && ./dsp_test
#include "Dsp/Analysis.h"
#include "Dsp/Loudness.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

using namespace vision;

static int failures = 0;
static void check (bool ok, const char* what, double value)
{
    std::printf ("  [%s] %s (%.3f)\n", ok ? "OK" : "FAIL", what, value);
    if (! ok)
        ++failures;
}

static std::vector<float> sine (double f, double amp, double fs, int n, double phase = 0.0)
{
    std::vector<float> x ((size_t) n);
    for (int i = 0; i < n; ++i)
        x[(size_t) i] = (float) (amp * std::sin (2.0 * kPi * f * i / fs + phase));
    return x;
}

static double db (double p) { return 10.0 * std::log10 (std::max (p, 1e-20)); }

int main()
{
    const double fs = 48000.0;

    std::printf ("1. Loudness EBU: 1 kHz a -23 dBFS en estereo = -23 LUFS\n");
    {
        LoudnessMeter m;
        m.prepare (fs);
        const auto x = sine (997.0, std::pow (10.0, -23.0 / 20.0) * std::sqrt (2.0), fs, (int) fs * 20);
        // -23 dBFS RMS por canal: en estéreo suma +3 dB, así que se baja 3 dB para el caso de referencia EBU
        std::vector<float> l = x;
        for (auto& v : l) v *= (float) std::pow (10.0, -3.0103 / 20.0);
        m.process (l.data(), l.data(), (int) l.size());
        check (std::abs (m.integrated() + 23.0f) < 0.1f, "integrado", m.integrated());
        check (std::abs (m.momentary() + 23.0f) < 0.1f, "momentaneo", m.momentary());
        check (std::abs (m.shortTerm() + 23.0f) < 0.1f, "corto plazo", m.shortTerm());
    }

    std::printf ("2. LRA (EBU 3342 caso 1): 20 s a -20 y 20 s a -30 LUFS = 10 LU\n");
    {
        LoudnessMeter m;
        m.prepare (fs);
        auto seg = [&] (double lufs)
        {
            const double a = std::pow (10.0, (lufs + 0.691 - 3.0103) / 20.0) * std::sqrt (2.0);
            auto x = sine (1000.0, a, fs, (int) fs * 20);
            m.process (x.data(), x.data(), (int) x.size());
        };
        seg (-20.0);
        seg (-30.0);
        check (std::abs (m.range() - 10.0f) < 1.0f, "LRA", m.range());
    }

    std::printf ("3. True peak: seno a fs/4 con fase 45 grados (muestras a -3 dB, pico real 0 dB)\n");
    {
        LoudnessMeter m;
        m.prepare (fs);
        auto x = sine (fs / 4.0, 1.0, fs, 48000, kPi / 4.0);
        float samplePeak = 0.0f;
        for (float v : x) samplePeak = std::max (samplePeak, std::abs (v));
        m.process (x.data(), x.data(), (int) x.size());
        check (20 * std::log10 (samplePeak) < -2.9, "pico de muestra (dB)", 20 * std::log10 (samplePeak));
        check (std::abs (m.truePeakMaxDb()) < 0.6f, "true peak (dBTP)", m.truePeakMaxDb());
    }

    std::printf ("4. Espectro: seno de 1 kHz amplitud 0,5 = -6 dB en su bin, ruido de fuga bajo\n");
    {
        StereoSpectrum s;
        s.setSize (8192);
        auto x = sine (1000.0, 0.5, fs, 8192);
        s.compute (x.data(), x.data());
        int best = 1;
        for (int k = 1; k < 4096; ++k)
            if (s.powM[(size_t) k] > s.powM[(size_t) best]) best = k;
        // la potencia de un seno se reparte entre bins vecinos: se suma el lóbulo principal
        double sum = 0;
        for (int k = best - 4; k <= best + 4; ++k) sum += s.powM[(size_t) k];
        const double peakDb = 20 * std::log10 (0.5);
        check (std::abs (best * fs / 8192 - 1000.0) < 6.0, "frecuencia del pico (Hz)", best * fs / 8192);
        check (std::abs (db (s.powM[(size_t) best]) - peakDb) < 1.0, "nivel del bin (dB)", db (s.powM[(size_t) best]));
        check (db (s.powM[(size_t) (best * 4)]) < -100.0, "fuga a 4 kHz (dB)", db (s.powM[(size_t) (best * 4)]));
        check (db (s.powS[(size_t) best]) < -120.0, "mono: Side vacio (dB)", db (s.powS[(size_t) best]));
        (void) sum;
    }

    std::printf ("5. Estereo por bandas: mono, invertido y ruido sin correlacion\n");
    {
        StereoSpectrum s;
        s.setSize (4096);
        std::mt19937 rng (3);
        std::normal_distribution<float> nd (0.0f, 0.2f);
        std::vector<float> a (4096), b (4096), inv (4096);
        for (int i = 0; i < 4096; ++i) { a[(size_t) i] = nd (rng); b[(size_t) i] = nd (rng); inv[(size_t) i] = -a[(size_t) i]; }

        s.compute (a.data(), a.data());
        auto bands = computeStereoBands (s, fs, 10);
        check (bands[5].correlation > 0.99f && bands[5].width < 0.01f, "mono: correlacion 1, ancho 0", bands[5].correlation);

        s.compute (a.data(), inv.data());
        bands = computeStereoBands (s, fs, 10);
        check (bands[5].correlation < -0.99f && bands[5].width > 0.99f, "invertido: correlacion -1", bands[5].correlation);

        s.compute (a.data(), b.data());
        bands = computeStereoBands (s, fs, 10);
        check (std::abs (bands[7].correlation) < 0.2f && std::abs (bands[7].width - 0.5f) < 0.15f, "sin correlacion: ~0", bands[7].correlation);
    }

    std::printf ("6. Afinacion (YIN): sierra de 55 Hz, seno de 440 Hz, voz 196 Hz desafinada +20 cents\n");
    {
        PitchDetector pd;
        auto saw = [&] (double f, int n)
        {
            std::vector<float> x ((size_t) n);
            double ph = 0;
            for (int i = 0; i < n; ++i) { x[(size_t) i] = (float) (0.5 * (2 * ph - 1)); ph += f / fs; if (ph >= 1) ph -= 1; }
            return x;
        };
        auto x = saw (55.0, 8192);
        auto r = pd.detect (x.data(), 8192, fs);
        check (std::abs (r.frequency - 55.0f) < 0.3f && r.midiNote == 33, "sierra 55 Hz = A1", r.frequency);

        x = sine (440.0, 0.3, fs, 8192);
        r = pd.detect (x.data(), 8192, fs);
        check (std::abs (r.frequency - 440.0f) < 1.0f && std::abs (r.cents) < 2.0f, "seno 440 Hz = A4", r.frequency);

        const double f = 196.0 * std::pow (2.0, 20.0 / 1200.0);
        x = saw (f, 8192);
        r = pd.detect (x.data(), 8192, fs);
        check (r.midiNote == 55 && std::abs (r.cents - 20.0f) < 3.0f, "G3 +20 cents", r.cents);

        std::vector<float> silence (8192, 0.0f);
        r = pd.detect (silence.data(), 8192, fs);
        check (r.frequency == 0.0f, "silencio: sin nota", r.frequency);
    }

    std::printf ("7. Cromagrama: acorde de La menor (A C E)\n");
    {
        StereoSpectrum s;
        s.setSize (8192);
        std::vector<float> x (8192, 0.0f);
        for (double f : { 220.0, 261.63, 329.63 })
        {
            auto t = sine (f, 0.2, fs, 8192);
            for (int i = 0; i < 8192; ++i) x[(size_t) i] += t[(size_t) i];
        }
        s.compute (x.data(), x.data());
        auto c = computeChroma (s.powM, fs, 8192);
        const float others = std::max ({ c[1], c[2], c[3], c[5], c[6], c[8], c[10], c[11] });
        std::printf ("  A %.2f C %.2f E %.2f\n", c[9], c[0], c[4]);
        check (c[9] > 0.8f && c[0] > 0.8f && c[4] > 0.8f && others < 0.3f, "A, C y E fuertes; el resto bajo", others);
    }

    std::printf ("7b. Tonalidad: escala de Do mayor y de La menor armonica\n");
    {
        std::array<float, 12> c {};
        for (int pc : { 0, 2, 4, 5, 7, 9, 11 }) c[(size_t) pc] = 1.0f;
        c[0] = 2.0f; c[7] = 1.5f; c[4] = 1.3f;
        auto k = estimateKey (c);
        check (k.tonic == 0 && ! k.minor, "Do mayor", k.confidence);
        std::array<float, 12> a {};
        for (int pc : { 9, 11, 0, 2, 4, 5, 8 }) a[(size_t) pc] = 1.0f;
        a[9] = 2.0f; a[4] = 1.5f; a[0] = 1.3f;
        k = estimateKey (a);
        check (k.tonic == 9 && k.minor, "La menor", k.confidence);
    }

    std::printf ("8. Paleta: extremos y mezcla\n");
    {
        check (palette::frequency (0.0f) == palette::sky && palette::frequency (1.0f) == palette::violet, "celeste a morado", 0);
        check (palette::heat (1.0f, 0) == palette::white, "calor maximo = blanco", 0);
        check (palette::mix (0xff000000, 0xffffffff, 0.5f) == 0xff808080, "mezcla al 50%", 0);
    }

    std::printf ("9. Estabilidad: silencio, DC y valores extremos sin NaN\n");
    {
        LoudnessMeter m;
        m.prepare (44100.0);
        std::vector<float> x (44100, 0.0f);
        m.process (x.data(), x.data(), 44100);
        const bool ok1 = m.integrated() <= -70.0f && std::isfinite (m.momentary());
        for (auto& v : x) v = 1.0f;
        m.process (x.data(), x.data(), 44100);
        StereoSpectrum s;
        s.setSize (1024);
        s.compute (x.data(), x.data());
        bool finite = true;
        for (float v : s.powM) finite = finite && std::isfinite (v);
        check (ok1 && finite && std::isfinite (m.truePeakMaxDb()), "todo finito", m.truePeakMaxDb());
    }

    std::printf (failures == 0 ? "\nTODAS LAS PRUEBAS PASARON\n" : "\n%d PRUEBAS FALLARON\n", failures);
    return failures == 0 ? 0 : 1;
}
