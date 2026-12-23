// Pruebas del motor de Mirror (sin JUCE).
//   g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp Source/Dsp/*.cpp -o dsp_test && ./dsp_test

#include "Dsp/Analyzer.h"
#include "Dsp/FactorySources.h"
#include "Dsp/Fft.h"
#include "Dsp/Synth.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace mirror;

static int failures = 0;

static void check (bool ok, const std::string& what)
{
    std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what.c_str());
    if (! ok)
        ++failures;
}

static double rms (const std::vector<float>& x, size_t a = 0, size_t b = (size_t) -1)
{
    b = std::min (b, x.size());
    double s = 0.0;
    for (size_t i = a; i < b; ++i)
        s += (double) x[i] * x[i];
    return b > a ? std::sqrt (s / (double) (b - a)) : 0.0;
}

static double db (double v) { return 20.0 * std::log10 (v + 1e-12); }

static std::vector<float> renderNote (Synth& synth, int note, double seconds, double sr, double holdSeconds = -1.0,
                                      std::vector<float>* right = nullptr)
{
    const int total = (int) (seconds * sr);
    const int hold = holdSeconds < 0.0 ? total : (int) (holdSeconds * sr);
    std::vector<float> l ((size_t) total), r ((size_t) total);
    synth.noteOn (note, 1.0f);
    int done = 0;
    while (done < total)
    {
        int n = std::min (256, total - done);
        if (done < hold && done + n > hold)
            n = hold - done;
        synth.render (l.data() + done, r.data() + done, n);
        done += n;
        if (done == hold)
            synth.noteOff (note);
    }
    synth.allNotesOff();
    if (right != nullptr)
        *right = r;
    return l;
}

// Magnitud (dB) de la componente en la frecuencia f, en una ventana de "len" muestras desde "start"
static double toneLevel (const std::vector<float>& x, size_t start, int len, double f, double sr)
{
    double re = 0.0, im = 0.0, wsum = 0.0;
    for (int i = 0; i < len && start + (size_t) i < x.size(); ++i)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * M_PI * i / len);
        const double ph = 2.0 * M_PI * f * i / sr;
        re += x[start + (size_t) i] * w * std::cos (ph);
        im += x[start + (size_t) i] * w * std::sin (ph);
        wsum += w;
    }
    return db (2.0 * std::sqrt (re * re + im * im) / wsum);
}

static int hzToNote (double hz) { return (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0)); }

static SynthParams defaults()
{
    SynthParams p;
    p.attack = 0.0f;
    p.release = 0.05f;
    p.velocity = 0.0f;
    return p;
}

int main()
{
    const double sr = 44100.0;

    //--------------------------------------------------------------------------
    std::printf ("1. FFT\n");
    {
        Fft fft (1024);
        std::vector<float> re (1024), im (1024, 0.0f), orig (1024);
        std::mt19937 g (3);
        std::uniform_real_distribution<float> d (-1.0f, 1.0f);
        for (auto& v : re) v = d (g);
        orig = re;
        fft.forward (re.data(), im.data());
        fft.inverse (re.data(), im.data());
        double err = 0.0;
        for (int i = 0; i < 1024; ++i)
            err = std::max (err, (double) std::abs (re[(size_t) i] - orig[(size_t) i]));
        check (err < 1e-5, "ida y vuelta exacta (error " + std::to_string (err) + ")");
    }

    //--------------------------------------------------------------------------
    std::printf ("2. Seguimiento de altura\n");
    {
        for (double f : { 41.2, 110.0, 440.0, 1200.0 })
        {
            std::vector<float> x ((size_t) sr);
            for (size_t i = 0; i < x.size(); ++i)
                x[i] = (float) (0.5 * std::sin (2.0 * M_PI * f * i / sr) + 0.2 * std::sin (4.0 * M_PI * f * i / sr));
            const auto pt = trackPitch (x, sr);
            std::vector<float> v;
            for (size_t i = 5; i + 5 < pt.f0.size(); ++i)
                v.push_back (pt.f0[i]);
            std::sort (v.begin(), v.end());
            const double med = v[v.size() / 2];
            check (std::abs (1200.0 * std::log2 (med / f)) < 5.0, "f0 " + std::to_string (f) + " Hz -> " + std::to_string (med));
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("3. Detección automática del tipo y de la nota\n");
    struct Expect { const char* name; SourceType type; int note; };
    const Expect expects[] = {
        { "Saw Pluck",    SourceType::Tonal,   45 },
        { "Glass Bell",   SourceType::Bell,    72 },
        { "Vowel Choir",  SourceType::Tonal,   57 },
        { "Deep Kick",    SourceType::Drums,   -1 },
        { "Snare",        SourceType::Drums,   -1 },
        { "Wind Texture", SourceType::Texture, -1 },
        { "Reese Bass",   SourceType::Tonal,   28 },
        { "Square Lead",  SourceType::Tonal,   60 },
    };
    for (const auto& e : expects)
    {
        const auto x = generateFactorySource (e.name, sr);
        check (! x.empty(), std::string (e.name) + ": generado");
        const auto pt = trackPitch (x, sr);
        const auto feat = measureFeatures (x, sr, pt);
        const auto t = detectType (feat);
        std::printf ("      voiced %.2f  peaky %.2f  attack %.2f  dur %.2f\n",
                     feat.voicedFraction, feat.peakiness, feat.attackDecay, feat.duration);
        check (t == e.type, std::string (e.name) + ": tipo " + sourceTypeName ((int) t)
                                + " (esperado " + sourceTypeName ((int) e.type) + ")");

        if (e.note >= 0)
        {
            const auto m = analyze (x, sr, e.type, Quality::Normal);
            const int n = hzToNote (m->rootHz);
            check (n == e.note, std::string (e.name) + ": nota " + std::to_string (n) + " (esperada "
                                    + std::to_string (e.note) + ", " + std::to_string (m->rootHz) + " Hz)");
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("4. Fidelidad aditiva (Saw Pluck, misma nota)\n");
    {
        const auto x = generateFactorySource ("Saw Pluck", sr);
        for (int q = 0; q < (int) Quality::count; ++q)
        {
            const auto m = analyze (x, sr, SourceType::Tonal, (Quality) q);
            Synth s;
            s.prepare (sr);
            s.setModel (m.get());
            auto p = defaults();
            s.setParams (p);
            const auto y = renderNote (s, 45, m->duration, sr);

            // Armónicos a los 150 ms
            double worst = 0.0;
            for (int k = 1; k <= 10; ++k)
            {
                const double a = toneLevel (x, (size_t) (0.15 * sr), 8192, 110.0 * k, sr);
                const double b = toneLevel (y, (size_t) (0.15 * sr), 8192, 110.0 * k, sr);
                worst = std::max (worst, std::abs (a - b));
            }
            check (worst < 2.0, std::string (qualityName (q)) + ": armónicos 1-10 dentro de 2 dB (peor "
                                    + std::to_string (worst) + " dB)");

            // Envolvente cada 20 ms
            double sumDiff = 0.0;
            int count = 0;
            const size_t seg = (size_t) (0.02 * sr);
            for (size_t a = seg; a + seg < x.size() && a + seg < y.size(); a += seg)
            {
                const double rx = db (rms (x, a, a + seg)), ry = db (rms (y, a, a + seg));
                if (rx > -40.0)
                {
                    sumDiff += std::abs (rx - ry);
                    ++count;
                }
            }
            const double avg = count > 0 ? sumDiff / count : 99.0;
            check (avg < 1.5, std::string (qualityName (q)) + ": envolvente promedio dentro de 1.5 dB ("
                                  + std::to_string (avg) + " dB)");
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("5. Transposición y raíz manual\n");
    {
        const auto x = generateFactorySource ("Saw Pluck", sr);
        const auto m = analyze (x, sr, SourceType::Tonal, Quality::Normal);
        Synth s;
        s.prepare (sr);
        s.setModel (m.get());
        auto p = defaults();
        s.setParams (p);

        for (int note : { 33, 57, 69 })
        {
            const auto y = renderNote (s, note, 0.6, sr);
            const auto pt = trackPitch (y, sr);
            std::vector<float> v;
            for (size_t i = 3; i < pt.f0.size() / 2; ++i)
                if (pt.f0[i] > 0.0f)
                    v.push_back (pt.f0[i]);
            std::sort (v.begin(), v.end());
            const double got = v.empty() ? 0.0 : v[v.size() / 2];
            const double want = 440.0 * std::exp2 ((note - 69) / 12.0);
            check (std::abs (1200.0 * std::log2 (got / want)) < 10.0,
                   "nota " + std::to_string (note) + " -> " + std::to_string (got) + " Hz (esperado " + std::to_string (want) + ")");
        }

        p.rootNote = 60;      // el usuario dice que el sample es C3: tocar C3 = altura original
        s.setParams (p);
        const auto y = renderNote (s, 60, 0.6, sr);
        const auto pt = trackPitch (y, sr);
        check (pt.f0.size() > 10 && std::abs (pt.f0[10] - 110.0f) < 1.5f, "raíz manual: C3 suena a la altura original");
    }

    //--------------------------------------------------------------------------
    std::printf ("6. Ruido: nivel correcto\n");
    {
        std::vector<float> noise ((size_t) (2.0 * sr));
        std::mt19937 g (7);
        std::normal_distribution<float> d (0.0f, 0.2f);
        for (auto& v : noise) v = d (g);

        for (SourceType t : { SourceType::Tonal, SourceType::Texture })
        {
            const auto m = analyze (noise, sr, t, Quality::Normal);
            Synth s;
            s.prepare (sr);
            s.setModel (m.get());
            auto p = defaults();
            s.setParams (p);
            const auto y = renderNote (s, 60, 1.8, sr);

            // El análisis normaliza a -1 dB pico: se compara contra el ruido normalizado igual
            float peak = 0.0f;
            for (float v : noise) peak = std::max (peak, std::abs (v));
            const double ref = rms (noise, (size_t) (0.3 * sr), (size_t) (1.5 * sr)) * 0.89 / peak;
            const double got = rms (y, (size_t) (0.3 * sr), (size_t) (1.5 * sr));
            check (std::abs (db (got) - db (ref)) < 1.5, std::string (sourceTypeName ((int) t)) + ": nivel del ruido "
                                                            + std::to_string (db (got) - db (ref)) + " dB");
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("7. Motor espectral: reconstrucción (Drums a la altura original)\n");
    {
        for (const char* name : { "Deep Kick", "Snare" })
        {
            const auto x = generateFactorySource (name, sr);
            for (int q = 0; q < (int) Quality::count; ++q)
            {
                const auto m = analyze (x, sr, SourceType::Drums, (Quality) q);
                Synth s;
                s.prepare (sr);
                s.setModel (m.get());
                auto p = defaults();
                p.rootNote = 60;
                s.setParams (p);
                const auto y = renderNote (s, 60, m->duration, sr);

                // Referencia: el mismo audio normalizado como en el análisis
                double mean = 0.0;
                for (float v : x) mean += v;
                mean /= (double) x.size();
                float peak = 0.0f;
                for (float v : x) peak = std::max (peak, std::abs ((float) (v - mean)));

                double sig = 0.0, err = 0.0;
                const size_t from = (size_t) (0.002 * sr);
                for (size_t i = from; i < std::min (x.size(), y.size()); ++i)
                {
                    const double ref = (x[i] - mean) * 0.89 / peak;
                    sig += ref * ref;
                    err += (ref - y[i]) * (ref - y[i]);
                }
                const double snr = 10.0 * std::log10 (sig / (err + 1e-20));
                check (snr > 30.0, std::string (name) + " " + qualityName (q) + ": SNR " + std::to_string (snr) + " dB");
            }
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("8. Campana: parciales inarmónicos\n");
    {
        const auto x = generateFactorySource ("Glass Bell", sr);
        const auto m = analyze (x, sr, SourceType::Bell, Quality::Normal);
        const int t = (int) (0.2 / m->hopSeconds);
        for (double want : { 2.76, 5.40, 8.93 })
        {
            double best = 99.0;
            for (int k = 0; k < m->numPartials; ++k)
            {
                const double ratio = m->partFreq[(size_t) t * m->numPartials + k] / m->rootHz;
                best = std::min (best, std::abs (ratio - want));
            }
            check (best < 0.02, "parcial " + std::to_string (want) + " encontrado (error " + std::to_string (best) + ")");
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("9. Congelar (speed 0) y loop\n");
    {
        const auto x = generateFactorySource ("Vowel Choir", sr);
        for (SourceType t : { SourceType::Voice, SourceType::Texture })
        {
            const auto m = analyze (x, sr, t, Quality::Normal);
            Synth s;
            s.prepare (sr);
            s.setModel (m.get());
            auto p = defaults();
            p.speed = 0.0f;
            p.start = 0.4f;
            s.setParams (p);
            const auto y = renderNote (s, 57, 4.0, sr);
            const double a = db (rms (y, (size_t) (0.5 * sr), (size_t) (1.0 * sr)));
            const double b = db (rms (y, (size_t) (3.4 * sr), (size_t) (3.9 * sr)));
            check (b > -40.0 && std::abs (a - b) < 3.0, std::string (sourceTypeName ((int) t)) + ": congelado se sostiene ("
                                                           + std::to_string (a) + " / " + std::to_string (b) + " dB)");

            p.speed = 1.0f;
            p.start = 0.0f;
            p.loop = LoopMode::PingPong;
            p.loopStart = 0.3f;
            p.loopEnd = 0.6f;
            s.setParams (p);
            const auto z = renderNote (s, 57, 6.0, sr);
            const double c = db (rms (z, (size_t) (5.0 * sr), (size_t) (5.9 * sr)));
            check (c > -30.0, std::string (sourceTypeName ((int) t)) + ": loop ping-pong sigue sonando (" + std::to_string (c) + " dB)");
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("10. Estabilidad con parámetros extremos\n");
    {
        std::mt19937 g (11);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        bool allOk = true;
        float worstPeak = 0.0f;

        for (const auto& src : factorySources())
        {
            const auto x = generateFactorySource (src.name, 48000.0);
            for (int t = 1; t < (int) SourceType::count; ++t)
            {
                const auto m = analyze (x, 48000.0, (SourceType) t, (Quality) (g() % 4));
                if (m == nullptr)
                {
                    allOk = false;
                    continue;
                }
                Synth s;
                s.prepare (96000.0);       // también distinta frecuencia que el sample
                s.setModel (m.get());

                for (int trial = 0; trial < 3; ++trial)
                {
                    SynthParams p;
                    p.start = u (g);
                    p.speed = u (g) * 4.0f;
                    p.loop = (LoopMode) (g() % 3);
                    p.loopStart = u (g);
                    p.loopEnd = u (g);
                    p.transpose = (u (g) - 0.5f) * 48.0f;
                    p.flatPitch = u (g) > 0.5f;
                    p.sines = u (g) * 2.0f;
                    p.noise = u (g) * 2.0f;
                    p.bright = (u (g) - 0.5f) * 12.0f;
                    p.formant = (u (g) - 0.5f) * 24.0f;
                    p.keepFormants = u (g) > 0.5f;
                    p.inharm = (u (g) - 0.5f) * 2.0f;
                    p.attack = u (g) * 0.2f;
                    p.decay = u (g);
                    p.sustain = u (g);
                    p.release = u (g) * 0.5f;
                    p.voices = 1 + (int) (g() % 16);
                    p.unison = 1 + (int) (g() % 4);
                    p.detune = u (g) * 100.0f;
                    p.width = u (g);
                    p.glide = u (g) * 0.3f;
                    p.rootNote = u (g) > 0.5f ? -1 : 48;
                    s.setParams (p);

                    std::vector<float> l (512), r (512);
                    for (int b = 0; b < 300; ++b)
                    {
                        if (b % 20 == 0)
                            s.noteOn (24 + (int) (g() % 80), u (g));
                        if (b % 30 == 7)
                            s.noteOff (24 + (int) (g() % 80));
                        if (b % 50 == 3)
                            s.setPitchBend ((u (g) - 0.5f) * 4.0f);
                        s.render (l.data(), r.data(), 512);
                        for (int i = 0; i < 512; ++i)
                        {
                            if (! std::isfinite (l[(size_t) i]) || ! std::isfinite (r[(size_t) i]))
                                allOk = false;
                            worstPeak = std::max (worstPeak, std::max (std::abs (l[(size_t) i]), std::abs (r[(size_t) i])));
                        }
                    }
                    s.allNotesOff();
                }
            }
        }
        check (allOk, "sin NaN ni infinitos");
        check (worstPeak < 24.0f, "pico máximo razonable (" + std::to_string (worstPeak) + ")");
    }

    //--------------------------------------------------------------------------
    std::printf ("11. CPU (8 voces, 1 s de audio a 48 kHz)\n");
    {
        const auto pluck = generateFactorySource ("Saw Pluck", 48000.0);
        const auto kick = generateFactorySource ("Wind Texture", 48000.0);
        for (int q = 0; q < (int) Quality::count; ++q)
        {
            for (SourceType t : { SourceType::Tonal, SourceType::Texture })
            {
                const auto m = analyze (t == SourceType::Tonal ? pluck : kick, 48000.0, t, (Quality) q);
                Synth s;
                s.prepare (48000.0);
                s.setModel (m.get());
                SynthParams p;
                p.loop = LoopMode::Forward;
                s.setParams (p);
                for (int n = 0; n < 8; ++n)
                    s.noteOn (48 + n * 3, 0.8f);

                std::vector<float> l (512), r (512);
                const auto t0 = std::chrono::steady_clock::now();
                for (int b = 0; b < 48000 / 512; ++b)
                    s.render (l.data(), r.data(), 512);
                const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
                std::printf ("      %-8s %-7s  %.1f%% de un núcleo\n", qualityName (q), sourceTypeName ((int) t), secs * 100.0);
                check (secs < 1.0, std::string (qualityName (q)) + " " + sourceTypeName ((int) t) + ": tiempo real");
            }
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("12. Robo de voces, legato y notas cortas sin clics\n");
    {
        // Con una sinusoide pura cualquier clic se nota como un salto grande entre muestras
        std::vector<float> sine ((size_t) (2.0 * sr));
        for (size_t i = 0; i < sine.size(); ++i)
            sine[i] = (float) std::sin (2.0 * M_PI * 220.0 * i / sr) * (float) std::min (1.0, std::min (i, sine.size() - i) / (0.01 * sr));
        const auto m = analyze (sine, sr, SourceType::Tonal, Quality::Normal);

        for (int poly : { 1, 2, 8 })
        {
            Synth s;
            s.prepare (sr);
            s.setModel (m.get());
            auto p = defaults();
            p.voices = poly;
            p.attack = 0.003f;
            p.release = 0.02f;
            p.glide = poly == 1 ? 0.05f : 0.0f;
            s.setParams (p);

            std::vector<float> l ((size_t) sr), r ((size_t) sr);
            int done = 0, last = -1;
            for (int b = 0; done < (int) sr; ++b)
            {
                if (b % 9 == 0)
                {
                    const int note = 57 + (b / 9 * 5) % 12;
                    s.noteOn (note, 0.9f);
                    if (last >= 0 && (poly == 8 || b % 27 == 0))
                        s.noteOff (last);
                    last = note;
                }
                const int n = std::min (256, (int) sr - done);
                s.render (l.data() + done, r.data() + done, n);
                done += n;
            }
            float maxJump = 0.0f;
            for (size_t i = 1; i < l.size(); ++i)
                maxJump = std::max (maxJump, std::abs (l[i] - l[i - 1]));
            // Una sinusoide de 440 Hz a nivel 0.9 cambia como máximo ~0.056 por muestra; con varias voces algo más
            check (maxJump < 0.06f * std::min (poly, 3) + 0.03f, "polifonía " + std::to_string (poly) + ": salto máximo " + std::to_string (maxJump));
        }
    }

    std::printf ("13. End: corta el sample donde se indica, sin clic\n");
    {
        const auto x = generateFactorySource ("Vowel Choir", sr);
        for (SourceType t : { SourceType::Voice, SourceType::Texture })
        {
            const auto m = analyze (x, sr, t, Quality::Normal);
            Synth s;
            s.prepare (sr);
            s.setModel (m.get());
            auto p = defaults();
            p.end = 0.5f;
            s.setParams (p);
            const auto y = renderNote (s, 57, m->duration, sr);
            const double half = 0.5 * m->duration;
            const double before = db (rms (y, (size_t) ((half - 0.3) * sr), (size_t) ((half - 0.1) * sr)));
            const double after = db (rms (y, (size_t) ((half + 0.15) * sr), (size_t) ((half + 0.5) * sr)));
            float maxJump = 0.0f, natural = 0.0f;
            for (size_t i = 1; i < y.size(); ++i)
            {
                const float j = std::abs (y[i] - y[i - 1]);
                if (i < (size_t) ((half - 0.2) * sr)) natural = std::max (natural, j);
                else maxJump = std::max (maxJump, j);
            }
            check (before > -30.0 && after < -80.0, std::string (sourceTypeName ((int) t)) + ": suena hasta End y luego silencio ("
                                                       + std::to_string (before) + " / " + std::to_string (after) + " dB)");
            check (maxJump <= natural * 1.2f + 0.01f, std::string (sourceTypeName ((int) t)) + ": sin clic al cortar");
        }
    }

    std::printf ("\n%s (%d fallas)\n", failures == 0 ? "TODO OK" : "HAY FALLAS", failures);
    return failures == 0 ? 0 : 1;
}
