// Pruebas del motor de corrección de Balance (sin JUCE).
//
//   g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp Source/Dsp/FilterDesigner.cpp -o dsp_test && ./dsp_test
//
// Mide: error entre la respuesta REAL del FIR y la curva de corrección deseada, simetría
// (fase lineal exacta), cola de la fase mínima, límites de realce, headroom, y cuánto queda
// de la desviación original después de corregir (qué tan plano queda el audífono).

#include "Dsp/FilterDesigner.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#ifndef BALANCE_PRESET_DIR
#define BALANCE_PRESET_DIR "Presets"
#endif

using namespace balance;

namespace
{
int failures = 0;

void check (bool ok, const std::string& what, double value, const char* unit = "")
{
    std::printf ("  [%s] %s: %.3f %s\n", ok ? "OK  " : "FALLA", what.c_str(), value, unit);
    if (! ok) ++failures;
}

std::vector<double> readArray (const std::string& text, const std::string& key)
{
    std::vector<double> v;
    const auto k = text.find ("\"" + key + "\"");
    if (k == std::string::npos) return v;
    auto p = text.find ('[', k);
    const auto e = text.find (']', p);
    std::stringstream ss (text.substr (p + 1, e - p - 1));
    std::string tok;
    while (std::getline (ss, tok, ','))
        v.push_back (std::stod (tok));
    return v;
}

struct Preset { std::string name; Curve left, right; };

Preset loadPreset (const std::string& path)
{
    std::ifstream f (path);
    std::stringstream buf; buf << f.rdbuf();
    const auto text = buf.str();
    Preset p;
    p.name = path.substr (path.find_last_of ("/\\") + 1);
    const auto freq = readArray (text, "freq_hz");
    p.left  = { freq, readArray (text, "left_db") };
    p.right = { freq, readArray (text, "right_db") };
    return p;
}

double interp (const std::vector<double>& fx, const std::vector<double>& y, double f)
{
    if (f <= fx.front()) return y.front();
    if (f >= fx.back())  return y.back();
    const auto it = std::upper_bound (fx.begin(), fx.end(), f);
    const std::size_t i = (std::size_t) (it - fx.begin());
    const double t = std::log (f / fx[i - 1]) / std::log (fx[i] / fx[i - 1]);
    return y[i - 1] + t * (y[i] - y[i - 1]);
}

struct Err { double rms = 0, maxAbs = 0; };

// Error entre la respuesta medida del FIR y la curva deseada, entre f0 y f1
Err firError (const DesignResult& r, double fs, double f0, double f1)
{
    std::vector<double> fq, want;
    for (std::size_t i = 0; i < r.displayFreq.size(); ++i)
        if (r.displayFreq[i] >= f0 && r.displayFreq[i] <= f1)
        {
            fq.push_back (r.displayFreq[i]);
            want.push_back (r.displayCorrectionDb[i]);
        }
    const auto got = measureResponseDb (r.ir, fs, fq);
    Err e; double s = 0;
    for (std::size_t i = 0; i < fq.size(); ++i)
    {
        const double d = got[i] - want[i];
        s += d * d;
        e.maxAbs = std::max (e.maxAbs, std::fabs (d));
    }
    e.rms = std::sqrt (s / (double) fq.size());
    return e;
}

// Lo que queda de la desviacion original tras aplicar la correccion (con el headroom devuelto)
Err residual (const Curve& dev, const DesignResult& r, double f0, double f1)
{
    Err e; double s = 0; int n = 0;
    for (std::size_t i = 0; i < r.displayFreq.size(); ++i)
    {
        const double f = r.displayFreq[i];
        if (f < f0 || f > f1) continue;
        const double d = interp (dev.freqHz, dev.db, f) + r.displayCorrectionDb[i] + r.headroomDb;
        s += d * d; ++n;
        e.maxAbs = std::max (e.maxAbs, std::fabs (d));
    }
    e.rms = n ? std::sqrt (s / n) : 0.0;
    return e;
}

double correctionAt (const DesignResult& r, double f) { return interp (r.displayFreq, r.displayCorrectionDb, f); }
}

int main()
{
    const char* names[] = { "KZ_EDX_Pro_Sample_1.json", "KZ_EDX_Pro_Sample_2.json", "KZ_EDX_Pro_Promedio.json",
                            "Focusrite_Scarlett_Studio_HP60_MkIII.json" };
    std::vector<Preset> presets;
    for (auto* n : names)
    {
        auto p = loadPreset (std::string (BALANCE_PRESET_DIR) + "/" + n);
        if (! p.left.valid() || ! p.right.valid()) { std::printf ("No se pudo leer %s\n", n); return 2; }
        presets.push_back (std::move (p));
    }

    // ------------------------------------------------------------------ 1. Fidelidad del FIR
    std::printf ("\n1) Respuesta REAL del FIR vs curva deseada (48 kHz, 25 Hz - 16 kHz)\n");
    for (bool lin : { true, false })
    {
        for (const auto& p : presets)
        {
            DesignParams dp; dp.linearPhase = lin;
            const auto r = design (p.left, dp);
            const auto e = firError (r, 48000.0, 25.0, 16000.0);
            std::printf ("     %-42s %-12s RMS %.3f dB  max %.3f dB  (%d taps)\n", p.name.c_str(),
                         lin ? "fase lineal" : "fase minima", e.rms, e.maxAbs, (int) r.ir.size());
            check (e.rms < (lin ? 0.05 : 0.10) && e.maxAbs < (lin ? 0.25 : 0.40),
                   std::string (lin ? "lineal " : "minima ") + p.name, e.maxAbs, "dB max");
        }
    }

    // ------------------------------------------------------------------ 2. Que tan plano queda
    std::printf ("\n2) Desviacion que queda tras corregir (limites por defecto, headroom devuelto)\n");
    std::printf ("     %-42s %8s %8s %8s %8s %8s\n", "", "20-200", "200-2k", "2k-6k", "6k-10k", "10k-16k");
    for (const auto& p : presets)
    {
        DesignParams dp;
        const auto r = design (p.left, dp);
        const Err b1 = residual (p.left, r, 20, 200), b2 = residual (p.left, r, 200, 2000),
                  b3 = residual (p.left, r, 2000, 6000), b4 = residual (p.left, r, 6000, 10000),
                  b5 = residual (p.left, r, 10000, 16000);
        std::printf ("     %-42s %7.2f  %7.2f  %7.2f  %7.2f  %7.2f   (RMS dB)\n", p.name.c_str(),
                     b1.rms, b2.rms, b3.rms, b4.rms, b5.rms);
        check (b1.maxAbs < 0.3, "graves 20-200 Hz: error maximo " + p.name, b1.maxAbs, "dB");
        check (b2.maxAbs < 0.8, "medios 200-2k: error maximo " + p.name, b2.maxAbs, "dB");
        check (std::max (b1.rms, std::max (b2.rms, b3.rms)) < 0.6, "RMS 20 Hz-6 kHz " + p.name,
               std::max (b1.rms, std::max (b2.rms, b3.rms)), "dB");
    }

    // ------------------------------------------------------------------ 3. L y R por separado
    std::printf ("\n3) Canales L/R por separado (Sample 2 tiene ~1 dB de diferencia en graves)\n");
    {
        DesignParams dp;
        const auto& p = presets[1];
        // El headroom debe ser comun a ambos canales (si no, se borra la diferencia de nivel entre L y R)
        dp.fixedHeadroomDb = std::max (requiredHeadroomDb (p.left, dp), requiredHeadroomDb (p.right, dp));
        const auto rl = design (p.left, dp), rr = design (p.right, dp);
        const double devDiff = interp (p.left.freqHz, p.left.db, 60.0) - interp (p.right.freqHz, p.right.db, 60.0);
        const double corrDiff = correctionAt (rl, 60.0) - correctionAt (rr, 60.0);
        std::printf ("     desviacion L-R a 60 Hz: %.2f dB   correccion L-R: %.2f dB\n", devDiff, corrDiff);
        check (std::fabs (devDiff + corrDiff) < 0.1, "L y R se corrigen cada uno por su lado", std::fabs (devDiff + corrDiff), "dB de error");
    }

    // ------------------------------------------------------------------ 4. Fase lineal exacta
    std::printf ("\n4) Fase lineal: simetria del impulso\n");
    {
        DesignParams dp;
        const auto r = design (presets[0].left, dp);
        const int c = r.latencySamples;
        double maxAsym = 0, peak = 0;
        for (int k = 1; k < c; ++k)
        {
            maxAsym = std::max (maxAsym, (double) std::fabs (r.ir[(std::size_t) (c + k)] - r.ir[(std::size_t) (c - k)]));
            peak = std::max (peak, (double) std::fabs (r.ir[(std::size_t) (c + k)]));
        }
        check (maxAsym < 1.0e-6, "asimetria maxima del IR (0 = fase exactamente lineal)", maxAsym);
        std::printf ("     latencia: %d muestras = %.1f ms a 48 kHz\n", r.latencySamples, 1000.0 * r.latencySamples / 48000.0);
    }

    // ------------------------------------------------------------------ 5. Cola de fase minima
    std::printf ("\n5) Fase minima: cola del impulso\n");
    for (const auto& p : presets)
    {
        DesignParams dp; dp.linearPhase = false;
        const auto r = design (p.left, dp);
        double tot = 0, tail = 0;
        for (std::size_t n = 0; n < r.ir.size(); ++n)
        {
            const double e = (double) r.ir[n] * r.ir[n];
            tot += e;
            if (n > r.ir.size() * 3 / 4) tail += e;
        }
        check (tail / tot < 1.0e-6, "energia en el ultimo cuarto " + p.name, tail / tot);
    }

    // ------------------------------------------------------------------ 6. Strength
    std::printf ("\n6) Strength\n");
    {
        DesignParams dp; dp.strength = 0.0;
        const auto r0 = design (presets[0].left, dp);
        const int c = r0.latencySamples;
        double off = 0;
        for (std::size_t n = 0; n < r0.ir.size(); ++n)
            if ((int) n != c) off = std::max (off, (double) std::fabs (r0.ir[n]));
        check (std::fabs (r0.ir[(std::size_t) c] - 1.0f) < 1.0e-6 && off < 1.0e-6, "strength 0 = impulso unitario (sin cambios)", off);

        dp.strength = 1.0; dp.autoHeadroom = false; dp.maxBoostDb = 60; dp.maxCutDb = 60;
        const auto r1 = design (presets[0].left, dp);
        dp.strength = 0.5;
        const auto rh = design (presets[0].left, dp);
        const double a = correctionAt (r1, 60.0), b = correctionAt (rh, 60.0);
        check (std::fabs (a - 2.0 * b) < 0.1, "strength 0.5 aplica la mitad de los dB (a 60 Hz)", std::fabs (a - 2.0 * b), "dB de error");
    }

    // ------------------------------------------------------------------ 7. Limites y headroom
    std::printf ("\n7) Limites de realce y headroom\n");
    {
        DesignParams dp; dp.autoHeadroom = false; dp.maxBoostDb = 6.0;
        double maxC = -99;
        const auto r = design (presets[2].left, dp);
        for (double c : r.displayCorrectionDb) maxC = std::max (maxC, c);
        check (maxC <= 6.0 + 0.01, "realce maximo <= limite (6 dB)", maxC, "dB");
        check (correctionAt (r, 10000.0) <= 6.0 * 0.56 + 0.01, "agudos seguros: a 10 kHz el realce esta recortado por el limite de agudos", correctionAt (r, 10000.0), "dB");

        dp.autoHeadroom = true;
        const auto rh = design (presets[2].left, dp);
        double m = -99;
        for (double c : rh.displayCorrectionDb) m = std::max (m, c);
        check (m <= 1.0e-6, "con headroom automatico la ganancia maxima es <= 0 dB", m, "dB");
        std::printf ("     atenuacion global aplicada: %.2f dB\n", rh.headroomDb);
    }

    // ------------------------------------------------------------------ 8. Frecuencias de muestreo
    std::printf("\n8) Distintas frecuencias de muestreo\n");
    for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        for (bool lin : { true, false })
        {
            DesignParams dp; dp.sampleRate = fs; dp.linearPhase = lin;
            const auto t0 = std::chrono::steady_clock::now();
            const auto r = design (presets[0].left, dp);
            const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
            bool finite = true;
            for (float v : r.ir) if (! std::isfinite (v)) finite = false;
            const auto e = firError (r, fs, 25.0, 16000.0);
            std::printf ("     %6.0f Hz %-12s %6d taps  latencia %5.1f ms  RMS %.3f dB  max %.3f dB  diseno %.0f ms\n",
                         fs, lin ? "fase lineal" : "fase minima", (int) r.ir.size(), 1000.0 * r.latencySamples / fs, e.rms, e.maxAbs, ms);
            check (finite && e.rms < 0.15, std::to_string ((int) fs) + (lin ? " lineal" : " minima"), e.rms, "dB RMS");
        }

    std::printf ("\n%s\n", failures == 0 ? "TODO OK" : "HAY FALLAS");
    return failures == 0 ? 0 : 1;
}
