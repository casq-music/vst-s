// Pruebas del motor DSP de Crystals (sin JUCE).
//
// Compilar y ejecutar (Linux/macOS):
//   g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp Source/Dsp/ResonatorBank.cpp -o dsp_test && ./dsp_test
//
// Con CMake (cualquier sistema):
//   cmake -B build-test -DCRYSTALS_BUILD_TESTS=ON && cmake --build build-test --target crystals_dsp_test --config Release

#include "Dsp/ResonatorBank.h"
#include "Scales.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace crystals;

namespace
{
constexpr double kPi = 3.14159265358979323846;
int failures = 0;

void check (bool ok, const std::string& what, double value, const char* unit = "")
{
    std::printf ("  [%s] %s: %.3f %s\n", ok ? "OK  " : "FALLA", what.c_str(), value, unit);
    if (! ok)
        ++failures;
}

// Amplitud (pico) de una frecuencia dentro de un tramo de la señal
double goertzelAmp (const std::vector<float>& x, double fs, double freq, double t0, double t1)
{
    const int a = (int) (t0 * fs), b = std::min ((int) (t1 * fs), (int) x.size());
    double re = 0.0, im = 0.0;
    for (int i = a; i < b; ++i)
    {
        const double ph = 2.0 * kPi * freq * (double) i / fs;
        re += x[(size_t) i] * std::cos (ph);
        im += x[(size_t) i] * std::sin (ph);
    }
    return 2.0 * std::sqrt (re * re + im * im) / (double) (b - a);
}

double rms (const std::vector<float>& x, int a, int b)
{
    double s = 0.0;
    for (int i = a; i < b; ++i)
        s += (double) x[(size_t) i] * x[(size_t) i];
    return std::sqrt (s / (double) (b - a));
}

double toDb (double v) { return 20.0 * std::log10 (std::max (v, 1.0e-12)); }

BankParams baseParams (std::uint16_t mask)
{
    BankParams p;
    p.noteMask = mask;
    p.lowNote = kMinNote;
    p.highNote = kMaxNote;
    p.decaySeconds = 1.0f;
    return p;
}

// Procesa una señal mono en bloques de 'block' muestras
std::vector<float> runMono (ResonatorBank& bank, const std::vector<float>& in, int block)
{
    std::vector<float> out (in.size(), 0.0f);
    for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, in.size() - pos);
        const float* inPtr = in.data() + pos;
        float* outPtr = out.data() + pos;
        bank.process (&inPtr, &outPtr, 1, n);
    }
    return out;
}

constexpr std::uint16_t maskOf (int pc) { return (std::uint16_t) (1u << pc); }
}

int main()
{
    // ------------------------------------------------------------------ 1. Impulso
    std::printf ("\n1) Respuesta a un impulso (solo La, decay 1 s, 48 kHz)\n");
    {
        const double fs = 48000.0;
        ResonatorBank bank;
        bank.prepare (fs);
        bank.setParams (baseParams (maskOf (9)));          // La

        std::vector<float> in ((size_t) (5.0 * fs), 0.0f);
        in[0] = 1.0f;
        const auto out = runMono (bank, in, 512);

        const double a1 = goertzelAmp (out, fs, 110.0, 0.2, 0.4);
        const double a2 = goertzelAmp (out, fs, 110.0, 1.2, 1.4);
        check (std::fabs ((toDb (a2) - toDb (a1)) + 60.0) < 3.0, "caida de 1 s en La2 (esperado -60 dB)", toDb (a2) - toDb (a1), "dB");

        const double on   = goertzelAmp (out, fs, 110.0, 0.3, 1.3);
        const double off  = goertzelAmp (out, fs, 130.81, 0.3, 1.3);   // Do3, fuera de la escala
        check (toDb (on) - toDb (off) > 25.0, "selectividad La2 vs Do3", toDb (on) - toDb (off), "dB");

        const double oct  = goertzelAmp (out, fs, 220.0, 0.3, 1.3);    // La3: otra octava de la misma nota
        check (toDb (oct) > toDb (off) + 25.0, "tambien suena la octava (La3)", toDb (oct) - toDb (off), "dB sobre Do3");
    }

    // ------------------------------------------------------------------ 2. Seno afinado / desafinado
    std::printf ("\n2) Seno de entrada\n");
    {
        const double fs = 48000.0;
        auto makeSine = [fs] (double f, double amp, double secs)
        {
            std::vector<float> s ((size_t) (secs * fs));
            for (size_t i = 0; i < s.size(); ++i)
                s[i] = (float) (amp * std::sin (2.0 * kPi * f * (double) i / fs));
            return s;
        };

        ResonatorBank bank;
        bank.prepare (fs);
        bank.setParams (baseParams (maskOf (9)));
        auto out = runMono (bank, makeSine (110.0, 0.5, 6.0), 480);
        const double amp = goertzelAmp (out, fs, 110.0, 4.0, 6.0);
        check (std::fabs (toDb (amp) - toDb (0.5)) < 0.5, "La2 pasa con ganancia ~0 dB", toDb (amp) - toDb (0.5), "dB");

        bank.reset();
        out = runMono (bank, makeSine (130.81, 0.5, 6.0), 480);
        const double offAmp = goertzelAmp (out, fs, 130.81, 4.0, 6.0);
        check (toDb (offAmp) - toDb (0.5) < -20.0, "Do3 (fuera de escala) se atenua (teoria: ~-24 dB con decay 1 s)", toDb (offAmp) - toDb (0.5), "dB");
    }

    // ------------------------------------------------------------------ 3. Ruido: nivel de salida
    std::printf ("\n3) Nivel con ruido blanco (para ajustar el volumen de compensacion)\n");
    {
        const double fs = 48000.0;
        std::mt19937 rng (7);
        std::normal_distribution<float> dist (0.0f, 0.25f);
        std::vector<float> noise ((size_t) (8.0 * fs));
        for (auto& v : noise) v = dist (rng);
        const double inRms = rms (noise, (int) fs, (int) noise.size());

        const float decays[] = { 0.1f, 0.3f, 0.8f, 2.0f, 6.0f };
        for (float d : decays)
        {
            ResonatorBank bank;
            bank.prepare (fs);
            auto p = baseParams (scaleMask (0, 3));          // Do pentatonica mayor
            p.lowNote = 36; p.highNote = 96;
            p.decaySeconds = d;
            bank.setParams (p);
            const auto out = runMono (bank, noise, 512);
            const double r = rms (out, (int) fs, (int) out.size());
            std::printf ("     decay %.1f s -> salida %.1f dB respecto a la entrada\n", d, toDb (r) - toDb (inRms));
        }
    }

    // ------------------------------------------------------------------ 4. Estabilidad con cambios bruscos
    std::printf ("\n4) Estabilidad: parametros al azar en cada bloque, varias frecuencias y tamanos de bloque\n");
    {
        const double rates[] = { 22050.0, 44100.0, 48000.0, 96000.0, 192000.0 };
        const int blocks[] = { 1, 7, 64, 480, 4096 };
        bool allFinite = true;
        double worstPeak = 0.0;

        std::mt19937 rng (123);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);

        for (double fs : rates)
        {
            for (int block : blocks)
            {
                ResonatorBank bank;
                bank.prepare (fs);
                const size_t total = (size_t) (fs * (block == 1 ? 0.3 : 3.0));
                std::vector<float> in (total), out (total);
                for (auto& v : in) v = 2.0f * u (rng) - 1.0f;     // ruido a nivel maximo

                for (size_t pos = 0; pos < total; pos += (size_t) block)
                {
                    BankParams p;
                    p.noteMask = (std::uint16_t) (rng() & 0x0FFFu);
                    p.lowNote  = 24 + (int) (u (rng) * 40.0f);
                    p.highNote = 70 + (int) (u (rng) * 38.0f);
                    p.decaySeconds = 0.05f + u (rng) * 5.95f;
                    p.shiftSemitones = -12.0f + u (rng) * 24.0f;
                    p.drift = u (rng);
                    p.spread = u (rng);
                    p.tiltDbPerOctave = -4.5f + u (rng) * 9.0f;
                    bank.setParams (p);

                    const int n = (int) std::min ((size_t) block, total - pos);
                    const float* inPtr[2]  = { in.data() + pos,  in.data() + pos };
                    float* outPtr[2]       = { out.data() + pos, out.data() + pos };
                    // Se procesa en estereo usando el mismo canal dos veces (en el sitio)
                    std::vector<float> tmpL (inPtr[0], inPtr[0] + n), tmpR (inPtr[1], inPtr[1] + n);
                    const float* inS[2] = { tmpL.data(), tmpR.data() };
                    std::vector<float> oL ((size_t) n), oR ((size_t) n);
                    float* outS[2] = { oL.data(), oR.data() };
                    bank.process (inS, outS, 2, n);
                    for (int i = 0; i < n; ++i)
                        outPtr[0][i] = oL[(size_t) i];
                }

                for (float v : out)
                {
                    if (! std::isfinite (v)) allFinite = false;
                    worstPeak = std::max (worstPeak, (double) std::fabs (v));
                }
            }
        }
        check (allFinite, "ninguna muestra es NaN/infinito", allFinite ? 1.0 : 0.0);
        check (worstPeak < 40.0, "pico maximo razonable con ruido a 0 dBFS y parametros extremos", worstPeak);
    }

    // ------------------------------------------------------------------ 5. Clics al cambiar de nota
    std::printf ("\n5) Cambios de nota sin clics\n");
    {
        const double fs = 48000.0;
        ResonatorBank bank;
        bank.prepare (fs);

        const size_t total = (size_t) (4.0 * fs);
        std::vector<float> in (total), out (total);
        for (size_t i = 0; i < total; ++i)
            in[i] = (float) (0.5 * std::sin (2.0 * kPi * 220.0 * (double) i / fs));

        const int block = 256;
        for (size_t pos = 0; pos < total; pos += block)
        {
            // Cada 0.25 s se enciende o apaga La (la nota del seno)
            const bool on = ((pos / (size_t) (0.25 * fs)) % 2) == 0;
            auto p = baseParams (on ? maskOf (9) : maskOf (3));
            p.decaySeconds = 0.2f;
            bank.setParams (p);
            const float* inPtr = in.data() + pos;
            float* outPtr = out.data() + pos;
            const int n = (int) std::min ((size_t) block, total - pos);
            bank.process (&inPtr, &outPtr, 1, n);
        }

        double maxDiff = 0.0;
        for (size_t i = 1; i < total; ++i)
            maxDiff = std::max (maxDiff, (double) std::fabs (out[i] - out[i - 1]));
        // Un seno de 220 Hz con amplitud 0.5 cambia como maximo ~0.0144 por muestra
        check (maxDiff < 0.04, "salto maximo entre muestras consecutivas", maxDiff);
    }

    // ------------------------------------------------------------------ 6. CPU
    std::printf ("\n6) Uso de CPU (cromatica, rango completo = 85 voces, estereo, 48 kHz)\n");
    {
        const double fs = 48000.0;
        ResonatorBank bank;
        bank.prepare (fs);
        auto p = baseParams (0x0FFF);
        p.drift = 0.5f; p.spread = 0.5f;
        bank.setParams (p);

        const int secs = 10, block = 512;
        std::mt19937 rng (5);
        std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        std::vector<float> l ((size_t) block), r ((size_t) block), ol ((size_t) block), orr ((size_t) block);

        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < (int) (secs * fs / block); ++b)
        {
            for (int i = 0; i < block; ++i) { l[(size_t) i] = u (rng); r[(size_t) i] = u (rng); }
            const float* inS[2] = { l.data(), r.data() };
            float* outS[2] = { ol.data(), orr.data() };
            bank.process (inS, outS, 2, block);
        }
        const double seconds = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        const double load = 100.0 * seconds / (double) secs;
        check (load < 25.0, "carga de un nucleo en el peor caso", load, "%");
    }


    // ------------------------------------------------------------------ 7. Tipos de resonancia
    std::printf ("\n7) Tipos de resonancia (impulso, solo La, decay 1 s)\n");
    {
        const double fs = 48000.0;
        auto impulseResponse = [fs] (int type, double secs)
        {
            ResonatorBank bank;
            bank.prepare (fs);
            BankParams p = baseParams (maskOf (9));
            p.lowNote = 45; p.highNote = 45;                 // solo La2 = 110 Hz
            p.type = type;
            bank.setParams (p);
            std::vector<float> in ((size_t) (secs * fs), 0.0f);
            std::vector<float> warm (2048, 0.0f);            // primer bloque: aplica el tipo
            { const float* i0 = warm.data(); float* o0 = warm.data(); bank.process (&i0, &o0, 1, 2048); }
            in[0] = 1.0f;
            return runMono (bank, in, 512);
        };
        auto amp = [fs] (const std::vector<float>& x, double f) { return toDb (goertzelAmp (x, fs, f, 0.05, 0.6)); };

        for (int t = 0; t < (int) ResonanceType::count; ++t)
        {
            const auto y = impulseResponse (t, 1.5);
            bool finite = true; for (float v : y) if (! std::isfinite (v)) finite = false;
            const double fund = amp (y, 110.0), off = amp (y, 130.81);
            std::printf ("     %-7s fundamental %.1f dB  2f %.1f  3f %.1f  2.76f %.1f  f/2 %.1f\n", resonanceTypeName (t),
                         fund, amp (y, 220.0) - fund, amp (y, 330.0) - fund, amp (y, 110.0 * 2.756) - fund, amp (y, 55.0) - fund);
            const bool tuned = t == (int) ResonanceType::sub ? (amp (y, 55.0) > off + 15.0 && fund > off + 15.0) : (fund > off + 15.0);
            check (finite && tuned, std::string (resonanceTypeName (t)) + ": afinado en La (sobre Do3)", fund - off, "dB");
        }

        const auto saw = impulseResponse ((int) ResonanceType::saw, 1.5);
        check (amp (saw, 220.0) - amp (saw, 110.0) > -12.0, "Saw tiene el 2o armonico", amp (saw, 220.0) - amp (saw, 110.0), "dB");
        const auto sq = impulseResponse ((int) ResonanceType::square, 1.5);
        check (amp (sq, 330.0) - amp (sq, 220.0) > 15.0, "Square: el 3er armonico domina al 2o (solo impares)", amp (sq, 330.0) - amp (sq, 220.0), "dB");
        const auto bell = impulseResponse ((int) ResonanceType::bell, 1.5);
        check (amp (bell, 110.0 * 2.756) - amp (bell, 220.0) > 10.0, "Bell: parcial inarmonico 2.76f (no 2f)", amp (bell, 110.0 * 2.756) - amp (bell, 220.0), "dB");
        const auto str = impulseResponse ((int) ResonanceType::string, 1.5);
        check (amp (str, 220.0) - amp (str, 110.0) > -12.0 && amp (str, 330.0) - amp (str, 110.0) > -15.0, "String: armonicos 2f y 3f presentes", amp (str, 330.0) - amp (str, 110.0), "dB");
        // afinacion de la cuerda: el maximo cerca de 110 Hz debe estar a menos de 5 centesimas
        double best = 0, bestF = 0;
        for (double f = 104.0; f <= 116.0; f += 0.05) { const double a = goertzelAmp (str, fs, f, 0.05, 1.4); if (a > best) { best = a; bestF = f; } }
        check (std::fabs (1200.0 * std::log2 (bestF / 110.0)) < 5.0, "String: afinacion (centesimas)", 1200.0 * std::log2 (bestF / 110.0), "cents");
        const auto str1 = impulseResponse ((int) ResonanceType::string, 2.5);
        const double d1 = toDb (goertzelAmp (str1, fs, 110.0, 0.1, 0.3)), d2 = toDb (goertzelAmp (str1, fs, 110.0, 1.1, 1.3));
        check (std::fabs ((d2 - d1) + 60.0) < 8.0, "String: el decay de 1 s cae ~60 dB en 1 s", d2 - d1, "dB");
    }

    // ------------------------------------------------------------------ 8. Cambio de tipo sin clics y CPU
    std::printf ("\n8) Cambio de tipo mientras suena, estabilidad y CPU\n");
    {
        const double fs = 48000.0;
        ResonatorBank bank;
        bank.prepare (fs);
        const size_t total = (size_t) (4.0 * fs);
        std::vector<float> in (total), out (total);
        for (size_t i = 0; i < total; ++i) in[i] = (float) (0.3 * std::sin (2.0 * kPi * 220.0 * (double) i / fs));
        for (size_t pos = 0; pos < total; pos += 256)
        {
            auto p = baseParams (maskOf (9));
            p.decaySeconds = 0.3f;
            p.type = (int) ((pos / (size_t) (0.5 * fs)) % (size_t) ResonanceType::count);
            bank.setParams (p);
            const float* ip = in.data() + pos; float* op = out.data() + pos;
            bank.process (&ip, &op, 1, 256);
        }
        double maxDiff = 0.0, peak = 0.0;
        for (size_t i = 1; i < total; ++i) { maxDiff = std::max (maxDiff, (double) std::fabs (out[i] - out[i - 1])); peak = std::max (peak, (double) std::fabs (out[i])); }
        // la derivada maxima no debe superar la de la propia senal resonando (sin saltos)
        check (maxDiff < peak * 2.0 * kPi * 330.0 / fs * 1.5 + 1.0e-4, "salto maximo al cambiar de tipo (sin clics)", maxDiff);

        bool allFinite = true;
        std::mt19937 rng (3);
        std::uniform_real_distribution<float> u (-1.0f, 1.0f);
        for (int t = 0; t < (int) ResonanceType::count; ++t)
            for (double rate : { 44100.0, 96000.0 })
            {
                ResonatorBank b; b.prepare (rate);
                auto p = baseParams (0x0FFF); p.type = t; p.decaySeconds = 6.0f; p.shiftSemitones = -12.0f; p.spread = 1.0f; p.drift = 1.0f;
                b.setParams (p);
                std::vector<float> x ((size_t) rate), y ((size_t) rate);
                for (auto& v : x) v = u (rng);
                for (size_t pos = 0; pos < x.size(); pos += 480)
                {
                    const int n = (int) std::min ((size_t) 480, x.size() - pos);
                    const float* ip[2] = { x.data() + pos, x.data() + pos };
                    std::vector<float> o1 ((size_t) n), o2 ((size_t) n);
                    float* op[2] = { o1.data(), o2.data() };
                    b.process (ip, op, 2, n);
                    for (int i = 0; i < n; ++i) { if (! std::isfinite (o1[(size_t) i]) || std::fabs (o1[(size_t) i]) > 50.0f) allFinite = false; y[pos + (size_t) i] = o1[(size_t) i]; }
                }
            }
        check (allFinite, "los 7 tipos son estables con ruido a 0 dBFS, decay largo y Shift -12", allFinite ? 1.0 : 0.0);

        for (int t : { (int) ResonanceType::vowel, (int) ResonanceType::string })
        {
            ResonatorBank b; b.prepare (fs);
            auto p = baseParams (0x0FFF); p.type = t; p.drift = 0.5f; p.spread = 0.5f;
            b.setParams (p);
            std::vector<float> l (512), r (512), ol (512), orr (512);
            for (auto& v : l) v = u (rng);
            for (auto& v : r) v = u (rng);
            const auto t0 = std::chrono::steady_clock::now();
            for (int blk = 0; blk < (int) (5 * fs / 512); ++blk)
            {
                const float* ip[2] = { l.data(), r.data() }; float* op[2] = { ol.data(), orr.data() };
                b.process (ip, op, 2, 512);
            }
            const double load = 100.0 * std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count() / 5.0;
            check (load < 60.0, std::string ("CPU peor caso (cromatica, 85 notas) ") + resonanceTypeName (t), load, "%");
        }
    }

    // ------------------------------------------------------------------ Glide
    std::printf ("9. Glide entre notas\n");
    {
        const double fs = 48000.0;
        for (float glide : { 0.0f, 0.4f })
        {
            ResonatorBank b;
            b.prepare (fs);
            auto p = baseParams ((std::uint16_t) (1u << 0));      // Do
            p.lowNote = 60; p.highNote = 71;                     // solo una octava: C4..B4
            p.glideSeconds = glide;
            b.setParams (p);
            std::vector<float> in (512), out (512);
            std::mt19937 rng (5);
            std::uniform_real_distribution<float> u (-0.1f, 0.1f);
            auto run = [&] (int blocks)
            {
                for (int k = 0; k < blocks; ++k)
                {
                    for (auto& v : in) v = u (rng);
                    const float* ip[1] = { in.data() }; float* op[1] = { out.data() };
                    b.process (ip, op, 1, 512);
                }
            };
            run (40);
            p.noteMask = (std::uint16_t) (1u << 4);              // Mi: 4 semitonos arriba
            b.setParams (p);
            run (2);                                             // ~21 ms después del cambio
            const float early = b.getVoicePitch (64 - kMinNote);
            run (90);                                            // ~1 s después
            const float late = b.getVoicePitch (64 - kMinNote);
            if (glide > 0.0f)
            {
                check (early < 63.5f && early >= 60.0f, "con glide: al cambiar, la nota nueva parte cerca de la anterior", early, "MIDI");
                check (std::abs (late - 64.0f) < 0.05f, "con glide: llega a su nota", late, "MIDI");
            }
            else
            {
                check (std::abs (early - 64.0f) < 0.05f, "sin glide: salta directo a la nota", early, "MIDI");
            }
        }
    }

    std::printf ("\n10. Cuerda (String) afinada en todo el rango\n");
    {
        const double sr = 48000.0;
        double worst = 0.0;
        for (int note = 36; note <= 104; note += 4)
        {
            ResonatorBank b; b.prepare (sr);
            BankParams p; p.noteMask = (std::uint16_t) (1u << (note % 12)); p.lowNote = note; p.highNote = note;
            p.decaySeconds = 2.0f; p.type = (int) ResonanceType::string; b.setParams (p);
            const int n = (int) sr;
            std::vector<float> in ((size_t) n, 0.0f), out ((size_t) n, 0.0f);
            std::mt19937 g (5); std::uniform_real_distribution<float> u (-0.1f, 0.1f);
            for (int i = 0; i < (int) (sr * 0.05); ++i) in[(size_t) i] = u (g);
            const float* ip[1] = { in.data() }; float* op[1] = { out.data() };
            b.process (ip, op, 1, n);
            const double f0 = 440.0 * std::pow (2.0, (note - 69) / 12.0);
            double best = 0, bf = f0;
            for (double f = f0 * 0.97; f <= f0 * 1.03; f += f0 * 0.0002)
            {
                double re = 0, im = 0;
                for (int i = (int) (sr * 0.2); i < n; ++i) { re += out[(size_t) i] * std::cos (2 * kPi * f * i / sr); im += out[(size_t) i] * std::sin (2 * kPi * f * i / sr); }
                if (re * re + im * im > best) { best = re * re + im * im; bf = f; }
            }
            worst = std::max (worst, std::fabs (1200.0 * std::log2 (bf / f0)));
        }
        check (worst < 3.0, "peor desafinacion de la cuerda (C2..G#7)", worst, "cents");
    }

    std::printf ("\n%s\n", failures == 0 ? "TODO OK" : "HAY FALLAS");
    return failures == 0 ? 0 : 1;
}
