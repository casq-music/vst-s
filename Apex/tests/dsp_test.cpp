// Pruebas del motor de Apex (sin JUCE):
//   g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp Source/Dsp/*.cpp -o dsp_test && ./dsp_test

#include "Dsp/Chain.h"
#include "Dsp/Core.h"
#include "Dsp/Modules.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <string>

using namespace apex;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what, double v, const char* unit = "")
{
    std::printf ("  [%s] %s: %.4f %s\n", ok ? "OK  " : "FALLA", what.c_str(), v, unit);
    if (! ok) ++failures;
}

std::vector<float> noise (int n, float rmsDb, unsigned seed)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> d (0.0f, dbToGain (rmsDb));
    std::vector<float> v ((size_t) n);
    for (auto& x : v) x = d (rng);
    return v;
}
double rmsDb (const std::vector<float>& v, int from = 0)
{
    double s = 0; for (size_t i = (size_t) from; i < v.size(); ++i) s += (double) v[i] * v[i];
    return 10.0 * std::log10 (s / (double) (v.size() - (size_t) from) + 1e-30);
}
std::vector<float> defaults (int idx) { std::vector<float> d; for (auto& p : registry()[(size_t) idx].params) d.push_back (p.def); return d; }

void runModule (Module& m, std::vector<float>& L, std::vector<float>& R, int block)
{
    for (size_t pos = 0; pos < L.size(); pos += (size_t) block)
        m.process (L.data() + pos, R.data() + pos, (int) std::min ((size_t) block, L.size() - pos));
}
}

int main()
{
    const auto& reg = registry();
    std::printf ("Modulos registrados: %d\n", (int) reg.size());
    check (reg.size() == 21, "hay 21 modulos", (double) reg.size());
    {
        std::vector<std::string> ids { "in", "out", "mix" };
        for (const auto& m : reg)
        {
            for (const auto& p : m.params) ids.push_back (m.id + "_" + p.id);
            ids.push_back (m.id + "_bypass");
            ids.push_back (m.id + "_mix");
        }
        auto sorted = ids; std::sort (sorted.begin(), sorted.end());
        const bool unique = std::adjacent_find (sorted.begin(), sorted.end()) == sorted.end();
        check (unique, "ningun parametro repite id (ni choca con Dry/Wet o Bypass)", (double) ids.size());
        int ownMix = 0;
        for (const auto& m : reg) for (const auto& p : m.params) if (p.id == "mix" || p.id == "wet" || p.id == "dry") ++ownMix;
        check (ownMix == 0, "ningun modulo trae su propio knob de mezcla", ownMix);
    }

    // ------------------------------------------------------------------ 1. Oversampling
    std::printf ("\n1) Oversampling 2x\n");
    {
        Oversampler2x os;
        std::vector<float> out (400, 0.0f);
        for (int i = 0; i < 400; ++i) { float a, b; os.up (i == 10 ? 1.0f : 0.0f, a, b); out[(size_t) i] = os.down (a, b); }
        int peak = 0; for (int i = 0; i < 400; ++i) if (std::fabs (out[(size_t) i]) > std::fabs (out[(size_t) peak])) peak = i;
        check (peak - 10 == Oversampler2x::kLatency, "latencia exacta (muestras)", peak - 10);
        for (double f : { 100.0, 1000.0, 10000.0, 18000.0 })
        {
            Oversampler2x o2; double eo = 0, ei = 0;
            for (int i = 0; i < 48000; ++i)
            {
                const float x = (float) std::sin (2 * kPi * f * i / 48000.0);
                float a, b; o2.up (x, a, b);
                const float y = o2.down (a, b);
                if (i > 24000) { eo += (double) y * y; ei += (double) x * x; }
            }
            const double pk = std::sqrt (eo / ei);
            check (std::fabs (gainToDb ((float) pk)) < 0.05, "ida y vuelta plana a " + std::to_string ((int) f) + " Hz", gainToDb ((float) pk), "dB");
        }
    }

    // ------------------------------------------------------------------ 2. Splitter
    std::printf ("\n2) Division en bandas: la suma es plana\n");
    {
        double worst = 0;
        for (double f : { 30.0, 150.0, 1000.0, 3000.0, 8000.0, 16000.0 })
        {
            Splitter s; s.set (48000, { 150, 1000, 5000 });
            double eo = 0, ei = 0;
            for (int i = 0; i < 48000; ++i)
            {
                const float x = (float) std::sin (2 * kPi * f * i / 48000.0);
                float b[4]; s.process (x, b);
                const float y = b[0] + b[1] + b[2] + b[3];
                if (i > 24000) { eo += (double) y * y; ei += (double) x * x; }
            }
            const double pk = std::sqrt (eo / ei);
            worst = std::max (worst, std::fabs ((double) gainToDb ((float) pk)));
        }
        check (worst < 0.05, "desviacion maxima de la suma de 4 bandas", worst, "dB");
    }

    // ------------------------------------------------------------------ 3. Estabilidad de los 21 modulos
    std::printf ("\n3) Estabilidad (ruido a -12 dBFS y a +6 dBFS, 44.1/48/96 kHz, bloques 1/64/480)\n");
    for (int m = 0; m < (int) reg.size(); ++m)
    {
        bool finite = true; double peak = 0;
        for (double fs : { 44100.0, 48000.0, 96000.0 })
            for (int block : { 1, 64, 480 })
                for (float lvl : { -12.0f, 6.0f })
                {
                    auto mod = reg[(size_t) m].create();
                    mod->prepare (fs, 512);
                    auto d = defaults (m);
                    mod->setParams (d.data());
                    const int n = block == 1 ? 6000 : (int) (fs * 0.5);
                    auto L = noise (n, lvl, 1), R = noise (n, lvl, 2);
                    runModule (*mod, L, R, block);
                    for (size_t i = 0; i < L.size(); ++i)
                    {
                        if (! std::isfinite (L[i]) || ! std::isfinite (R[i])) finite = false;
                        peak = std::max (peak, (double) std::max (std::fabs (L[i]), std::fabs (R[i])));
                    }
                }
        check (finite && peak < 40.0, reg[(size_t) m].name + " (pico maximo)", peak);
    }

    // ------------------------------------------------------------------ 4. Transparencia con valores neutros
    std::printf ("\n4) Modulos neutros por defecto: no cambian el nivel\n");
    for (const char* id : { "eq1", "eq2", "dyneq", "imager", "match", "impact", "lowfocus", "rebalance", "stemeq" })
    {
        const int m = findModule (id);
        auto mod = reg[(size_t) m].create();
        mod->prepare (48000, 512);
        auto d = defaults (m); mod->setParams (d.data());
        auto L = noise (96000, -20, 3), R = noise (96000, -20, 4);
        const double before = rmsDb (L, 4800);
        runModule (*mod, L, R, 256);
        check (std::fabs (rmsDb (L, 4800) - before) < 0.1, reg[(size_t) m].name + " cambio de nivel", rmsDb (L, 4800) - before, "dB");
    }

    // ------------------------------------------------------------------ 5. Maximizer
    std::printf ("\n5) Maximizer: techo y latencia\n");
    {
        const int m = findModule ("maxim");
        auto mod = reg[(size_t) m].create();
        mod->prepare (48000, 512);
        auto d = defaults (m); d[0] = 12.0f; d[1] = -1.0f;            // +12 dB de ganancia, techo -1 dB
        mod->setParams (d.data());
        auto L = noise (96000, -10, 5), R = noise (96000, -10, 6);
        runModule (*mod, L, R, 512);
        double pk = 0; long clipped = 0; const float ceil = dbToGain (-1.0f);
        for (size_t i = 0; i < L.size(); ++i)
        {
            pk = std::max (pk, (double) std::max (std::fabs (L[i]), std::fabs (R[i])));
            if (std::fabs (L[i]) >= ceil * 0.9999f) ++clipped;
        }
        check (gainToDb ((float) pk) <= -1.0f + 0.001f, "pico de salida <= techo de -1 dB", gainToDb ((float) pk), "dBFS");
        check ((double) clipped / L.size() < 0.002, "muestras que tocan el recorte de seguridad", 100.0 * clipped / L.size(), "%");
        std::printf ("     reduccion maxima: %.1f dB, latencia %d muestras\n", mod->getMeter(), mod->latency());

        // con señal baja el Maximizer debe ser un retardo exacto
        auto mod2 = reg[(size_t) m].create();
        mod2->prepare (48000, 512);
        auto d2 = defaults (m); mod2->setParams (d2.data());
        auto x = noise (20000, -40, 7);
        { Svf a, b; a.set (Svf::Mode::lowpass, 48000, 15000, 0.54); b.set (Svf::Mode::lowpass, 48000, 15000, 1.31);
          for (auto& v : x) v = b.process (a.process (v)); }                 // contenido solo bajo 15 kHz
        auto L2 = x, R2 = x;
        runModule (*mod2, L2, R2, 333);
        const int lat = mod2->latency();
        double err = 0;
        for (size_t i = (size_t) lat + 200; i < x.size(); ++i) err = std::max (err, (double) std::fabs (L2[i] - x[i - (size_t) lat]));
        check (err < 1.0e-3 * dbToGain (-40.0f), "con nivel bajo = retardo exacto de la latencia informada (error < -60 dB)", err);
    }

    // ------------------------------------------------------------------ 6. Bypass sin clics
    std::printf ("\n6) Bypass con fundido (Maximizer, que tiene latencia)\n");
    {
        Chain chain;
        chain.prepare (48000, 512);
        const int idx = findModule ("maxim");
        int order[1] = { idx };
        std::vector<float> L (48000), R (48000);
        for (int i = 0; i < 48000; ++i) L[(size_t) i] = R[(size_t) i] = 0.3f * (float) std::sin (2 * kPi * 440 * i / 48000.0);
        for (int pos = 0; pos < 48000; pos += 256)
        {
            chain.setBypassed (idx, (pos / 4800) % 2 == 1);
            chain.process (L.data() + pos, R.data() + pos, std::min (256, 48000 - pos), order, 1);
        }
        double jump = 0;
        for (size_t i = 1000; i < L.size(); ++i) jump = std::max (jump, (double) std::fabs (L[i] - L[i - 1]));
        check (jump < 0.3 * 2 * kPi * 440 / 48000 * 1.05, "salto maximo entre muestras (sin clics)", jump);
        check (chain.latencyOf (order, 1) == chain.module (idx).latency(), "latencia de la cadena", chain.latencyOf (order, 1));
    }

    // ------------------------------------------------------------------ 7. Match EQ
    std::printf ("\n7) Match EQ: aprende una referencia oscura y la aplica a ruido blanco\n");
    {
        const int m = findModule ("match");
        auto mod = reg[(size_t) m].create();
        mod->prepare (48000, 512);
        auto d = defaults (m); mod->setParams (d.data());
        auto* ctl = dynamic_cast<MatchEqControl*> (mod.get());
        check (ctl != nullptr, "Match EQ expone el control de captura", ctl != nullptr);

        // referencia: ruido filtrado (pocos agudos)
        std::array<float, kMatchBands> ref {}, src {};
        {
            auto L = noise (96000, -20, 8);
            Svf lp; lp.set (Svf::Mode::lowpass, 48000, 2000, 0.7);
            for (auto& v : L) v = lp.process (v);
            auto R = L;
            ctl->startCapture(); runModule (*mod, L, R, 512); ctl->stopCapture (ref);
        }
        {
            auto L = noise (96000, -20, 9), R = L;
            ctl->startCapture(); runModule (*mod, L, R, 512); ctl->stopCapture (src);
        }
        ctl->setCurves (ref, src, true);
        mod->setParams (d.data());

        auto L = noise (96000, -20, 10), R = L;
        auto before = L;
        runModule (*mod, L, R, 512);
        auto bandDb = [] (std::vector<float> v, double f)
        {
            Svf bp; bp.set (Svf::Mode::bandpass, 48000, f, 4.0);
            double s = 0; for (size_t i = 0; i < v.size(); ++i) { const float y = bp.process (v[i]); if (i > 9600) s += (double) y * y; }
            return 10.0 * std::log10 (s + 1e-30);
        };
        const double tiltBefore = bandDb (before, 8000) - bandDb (before, 200);
        const double tiltAfter  = bandDb (L, 8000) - bandDb (L, 200);
        check (tiltAfter < tiltBefore - 3.0, "los agudos bajan hacia la referencia (cambio de inclinacion)", tiltAfter - tiltBefore, "dB");
    }

    // ------------------------------------------------------------------ 8. CPU
    std::printf ("\n8) CPU: los 21 modulos en cadena, estereo, 48 kHz\n");
    {
        Chain chain;
        chain.prepare (48000, 512);
        std::vector<int> order; for (int i = 0; i < chain.numModules(); ++i) order.push_back (i);
        auto L = noise (48000 * 4, -14, 11), R = noise (48000 * 4, -14, 12);
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos < L.size(); pos += 512)
            chain.process (L.data() + pos, R.data() + pos, (int) std::min ((size_t) 512, L.size() - pos), order.data(), (int) order.size());
        const double s = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        bool finite = true; for (float v : L) if (! std::isfinite (v)) finite = false;
        check (finite, "salida valida con los 21 modulos", finite);
        check (100.0 * s / 4.0 < 60.0, "carga de un nucleo (21 modulos a la vez)", 100.0 * s / 4.0, "%");
        std::printf ("     latencia total de la cadena completa: %d muestras\n", chain.latencyOf (order.data(), (int) order.size()));
    }


    // ------------------------------------------------------------------ 9. Dry/wet por modulo
    std::printf ("\n9) Dry/wet por modulo\n");
    {
        // Maximizer con mucha ganancia y wet 0: la salida debe ser la entrada retrasada, exacta
        Chain chain;
        chain.prepare (48000, 512);
        const int idx = findModule ("maxim");
        auto d = defaults (idx); d[0] = 18.0f;
        chain.setParams (idx, d.data());
        chain.setWet (idx, 0.0f);
        chain.prepare (48000, 512);                       // aplica wet 0 sin rampa
        chain.setParams (idx, d.data());
        int order[1] = { idx };
        auto x = noise (24000, -6, 13);
        auto L = x, R = x;
        for (int pos = 0; pos < 24000; pos += 480) chain.process (L.data() + pos, R.data() + pos, 480, order, 1);
        const int lat = chain.latencyOf (order, 1);
        double err = 0;
        for (size_t i = (size_t) lat; i < x.size(); ++i) err = std::max (err, (double) std::fabs (L[i] - x[i - (size_t) lat]));
        check (err < 1.0e-6, "wet 0 = senal original alineada (error maximo)", err);

        // EQ con +12 dB y wet 50 %: el resultado queda entre ambos
        Chain c2; c2.prepare (48000, 512);
        const int eq = findModule ("eq1");
        auto e = defaults (eq); e[7] = 12.0f;               // Bell 2 +12 dB en 1 kHz
        c2.setParams (eq, e.data());
        c2.setWet (eq, 0.5f); c2.prepare (48000, 512); c2.setParams (eq, e.data());
        int o2[1] = { eq };
        std::vector<float> sL (48000), sR (48000);
        for (int i = 0; i < 48000; ++i) sL[(size_t) i] = sR[(size_t) i] = 0.1f * (float) std::sin (2 * kPi * 1000 * i / 48000.0);
        for (int pos = 0; pos < 48000; pos += 480) c2.process (sL.data() + pos, sR.data() + pos, 480, o2, 1);
        const double gain = rmsDb (sL, 24000) - gainToDb (0.1f / std::sqrt (2.0f));
        const double expected = 20.0 * std::log10 (0.5 + 0.5 * std::pow (10.0, 12.0 / 20.0));
        check (std::fabs (gain - expected) < 0.2, "wet 50 % con +12 dB da la mezcla esperada (" + std::to_string (expected).substr (0, 4) + " dB)", gain, "dB");
    }

    // ------------------------------------------------------------------ 10. Graficos
    std::printf ("\n10) Curvas de respuesta de los graficos = respuesta real\n");
    {
        const int eq = findModule ("eq1");
        auto mod = reg[(size_t) eq].create();
        mod->prepare (48000, 512);
        auto e = defaults (eq); e[2] = -6.0f; e[7] = 9.0f; e[13] = 4.0f; e[0] = 40.0f;
        mod->setParams (e.data());
        const std::vector<double> fr { 30, 100, 1000, 5000, 12000 };
        std::vector<double> curve;
        check (mod->responseDb (fr, curve), "Equalizer entrega su curva", 1);
        double worst = 0;
        for (size_t k = 0; k < fr.size(); ++k)
        {
            auto m2 = reg[(size_t) eq].create(); m2->prepare (48000, 512); m2->setParams (e.data());
            std::vector<float> L (48000), R (48000), X (48000);
            for (int i = 0; i < 48000; ++i) X[(size_t) i] = L[(size_t) i] = R[(size_t) i] = 0.1f * (float) std::sin (2 * kPi * fr[k] * i / 48000.0);
            runModule (*m2, L, R, 480);
            worst = std::max (worst, std::fabs ((rmsDb (L, 24000) - rmsDb (X, 24000)) - curve[k]));
        }
        check (worst < 0.05, "diferencia maxima entre el grafico y lo medido", worst, "dB");

        // Con la copia privada (sin audio), mover el knob cambia la curva en todos los modulos tipo EQ
        struct K { const char* mod; const char* param; float value; double freq; };
        const K knobs[] = {
            { "eq1", "b1g", 8, 250 },  { "eq1", "lsg", -6, 40 }, { "eq1", "hsg", 5, 15000 }, { "eq1", "b3f", 2000, 2000 },
            { "eq2", "b2g", -9, 1000 }, { "eq2", "lowcut", 200, 50 }, { "eq2", "highcut", 5000, 15000 },
            { "dyneq", "g2", 9, 800 }, { "dyneq", "f3", 6000, 6000 },
            { "veq", "lboost", 8, 60 }, { "veq", "hboost", 6, 10000 }, { "veq", "hatten", 8, 18000 },
            { "vtape", "bump", 5, 70 }, { "vtape", "out", -6, 1000 }, { "rebalance", "vocals", 5, 1500 }, { "rebalance", "bass", 5, 50 },
            { "stemeq", "bgain", -8, 50 }, { "stemeq", "vgain", 6, 1500 }, { "stemeq", "vtone", 5, 12000 },
        };
        int moved = 0, total = 0;
        for (const auto& k : knobs)
        {
            const int m = findModule (k.mod);
            const auto& specs = reg[(size_t) m].params;
            auto mod = reg[(size_t) m].create();
            mod->prepare (48000, 512);
            auto v = defaults (m);
            const std::vector<double> f1 { k.freq };
            std::vector<double> before, after;
            mod->setParams (v.data());
            mod->settingsResponseDb (f1, before);
            for (size_t p = 0; p < specs.size(); ++p)
                if (specs[p].id == k.param)
                {
                    v[p] = k.value;
                    if (specs[p].id[0] == 'f' || std::string (k.param) == "b3f")    // los knobs de frecuencia: ganancia para ver el desplazamiento
                        for (size_t q = 0; q < specs.size(); ++q)
                            if (specs[q].id == std::string ("g") + specs[p].id.substr (1) || specs[q].id == "b3g") v[q] = 9.0f;
                }
            mod->setParams (v.data());
            mod->settingsResponseDb (f1, after);
            ++total;
            if (std::fabs (after[0] - before[0]) > 1.0) ++moved;
            else std::printf ("     sin cambio: %s / %s\n", k.mod, k.param);
        }
        check (moved == total, "knobs que mueven la curva del grafico (sin audio)", moved);

        // Stem EQ: los knobs de instrumentos (lados) mueven la curva de lados
        {
            const int m = findModule ("stemeq");
            auto mod = reg[(size_t) m].create(); mod->prepare (48000, 512);
            auto v = defaults (m);
            const std::vector<double> f1 { 12000 };
            std::vector<double> a, b, c;
            mod->setParams (v.data()); mod->sideResponseDb (f1, a);
            v[4] = -6.0f; mod->setParams (v.data()); mod->sideResponseDb (f1, b);
            v[5] = 5.0f;  mod->setParams (v.data()); mod->sideResponseDb (f1, c);
            check (std::fabs (b[0] - a[0] + 6.0) < 0.1 && c[0] - b[0] > 3.0, "Stem EQ: Instr. Gain y Tone mueven la curva de lados", c[0] - a[0], "dB");
        }
        // Drums (transitorios): el indicador en vivo se mueve con los golpes
        {
            const int m = findModule ("rebalance");
            auto mod = reg[(size_t) m].create(); mod->prepare (48000, 512);
            auto v = defaults (m); v[2] = 6.0f; mod->setParams (v.data());
            std::vector<float> L (4800, 0.0f), R (4800, 0.0f);
            for (int i = 2400; i < 4800; ++i) L[(size_t) i] = R[(size_t) i] = 0.5f * (float) std::sin (2 * kPi * 200 * i / 48000.0);
            runModule (*mod, L, R, 4800);
            check (mod->getMeter() > 2.0f, "Rebalance: Drums se ve en el indicador al llegar un golpe", mod->getMeter(), "dB");
        }

        // punto de escucha (vectorscopio)
        Chain c; c.prepare (48000, 512);
        const int im = findModule ("imager");
        c.setTap (im);
        int o[2] = { im, findModule ("eq1") };
        std::vector<float> L (256, 0.25f), R (256, -0.25f);
        c.process (L.data(), R.data(), 256, o, 2);
        check (c.getTapCount() == 256, "el vectorscopio recibe la salida del Imager", c.getTapCount());
    }


    // ------------------------------------------------------------------ 11. Dry/wet sin filtro peine
    std::printf ("\n11) Dry/wet al 50 %% sin filtro peine (modulos neutros, senal baja)\n");
    {
        auto gainAt = [] (Chain& c, const int* o, int cnt, double f, bool global)
        {
            std::vector<float> L (48000), R (48000);
            for (int i = 0; i < 48000; ++i) L[(size_t) i] = R[(size_t) i] = 0.01f * (float) std::sin (2 * kPi * f * i / 48000.0);
            std::vector<float> X = L, dL (480), dR (480);
            for (int p = 0; p < 48000; p += 480)
            {
                std::copy (L.begin() + p, L.begin() + p + 480, dL.begin());
                std::copy (R.begin() + p, R.begin() + p + 480, dR.begin());
                c.process (L.data() + p, R.data() + p, 480, o, cnt);
                if (global)
                {
                    c.processDryPath (dL.data(), dR.data(), 480, o, cnt);
                    for (int i = 0; i < 480; ++i) L[(size_t) (p + i)] = 0.5f * (L[(size_t) (p + i)] + dL[(size_t) i]);
                }
            }
            double eo = 0, ei = 0;
            for (int i = 24000; i < 48000; ++i) { eo += (double) L[(size_t) i] * L[(size_t) i]; ei += (double) X[(size_t) i] * X[(size_t) i]; }
            return 10.0 * std::log10 (eo / ei);
        };
        const double freqs[] = { 80, 120, 150, 250, 800, 1000, 3000, 4000, 5000, 10000 };

        for (const char* id : { "dyn", "imager", "impact", "exciter", "bass", "lowfocus", "eq1", "maxim" })
        {
            double worst = 0;
            for (double f : freqs)
            {
                Chain c; c.prepare (48000, 480);
                const int m = findModule (id);
                auto d = defaults (m);
                c.setParams (m, d.data()); c.setWet (m, 0.5f); c.prepare (48000, 480); c.setParams (m, d.data());
                int o[1] = { m };
                const double g = gainAt (c, o, 1, f, false);
                if (std::fabs (g) > std::fabs (worst)) worst = g;
            }
            check (std::fabs (worst) < 0.3, std::string ("Dry/Wet del modulo al 50 %: ") + reg[(size_t) findModule (id)].name + " (peor desviacion)", worst, "dB");
        }

        // Dry/Wet general con la cadena por defecto + modulos multibanda
        double worst = 0;
        for (double f : freqs)
        {
            Chain c; c.prepare (48000, 480);
            int o[6] = { findModule ("eq1"), findModule ("dyn"), findModule ("imager"), findModule ("impact"), findModule ("bass"), findModule ("maxim") };
            for (int m : o) { auto d = defaults (m); c.setParams (m, d.data()); }
            const double g = gainAt (c, o, 6, f, true);
            if (std::fabs (g) > std::fabs (worst)) worst = g;
        }
        check (std::fabs (worst) < 0.3, "Dry/Wet general al 50 % (6 modulos, 3 multibanda): peor desviacion", worst, "dB");
    }

    // ------------------------------------------------------------------ 12. Graves limpios y sin aliasing
    std::printf ("\n12) Calidad: graves sin distorsion al comprimir/limitar, saturaciones sin aliasing\n");
    {
        const double fs = 48000.0;
        auto goert = [fs] (const std::vector<float>& x, int from, double f)
        {
            double re = 0, im = 0; const int n = (int) x.size() - from;
            for (int i = 0; i < n; ++i)
            {
                const double w = 0.5 - 0.5 * std::cos (2 * kPi * i / (n - 1));
                re += x[(size_t) (from + i)] * w * std::cos (2 * kPi * f * i / fs);
                im += x[(size_t) (from + i)] * w * std::sin (2 * kPi * f * i / fs);
            }
            return std::sqrt (re * re + im * im);
        };
        auto runWith = [fs] (const char* id, std::vector<std::pair<int, float>> set, const std::vector<float>& sig)
        {
            const int idx = findModule (id);
            auto m = registry()[(size_t) idx].create();
            m->prepare (fs, 512);
            auto p = defaults (idx);
            for (auto& kv : set) p[(size_t) kv.first] = kv.second;
            m->setParams (p.data());
            auto L = sig, R = sig;
            runModule (*m, L, R, 512);
            return L;
        };
        const int n = (int) (fs * 3), from = (int) (fs * 1.5);
        std::vector<float> bass ((size_t) n), high ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            bass[(size_t) i] = (float) (0.7 * std::sin (2 * kPi * 40 * i / fs) + 0.1 * std::sin (2 * kPi * 2000 * i / fs));
            high[(size_t) i] = (float) (0.5 * std::sin (2 * kPi * 15000 * i / fs));
        }

        // Dinámica: bajo de 40 Hz comprimido/limitado -> distorsion e intermodulacion < -80 dB
        struct D { const char* id; std::vector<std::pair<int, float>> set; const char* what; };
        for (const D& d : std::vector<D> {
                 { "maxim", { { 0, 6.0f }, { 2, 10.0f } }, "Maximizer (+6 dB, release 10 ms)" },
                 { "dyn", { { 8, 0.1f }, { 9, 10.0f }, { 2, -30.0f }, { 3, 10.0f } }, "Dynamics (ataque 0.1 ms, release 10 ms)" },
                 { "bass", { { 1, -30.0f }, { 2, 10.0f } }, "Bass Control (10:1)" },
                 { "impact", { { 0, 100.0f } }, "Impact (Low +100)" },
                 { "lowfocus", { { 1, 100.0f } }, "Low End Focus (+100)" },
                 { "unlimiter", { { 0, 100.0f } }, "Unlimiter (100 %)" },
                 { "rebalance", { { 2, 6.0f } }, "Master Rebalance (drums +6)" },
                 { "vcomp", { { 4, 0.0f }, { 0, -30.0f }, { 2, 0.1f } }, "Vintage Comp (sin tubo, ataque 0.1 ms)" },
                 { "vlimit", { { 3, 0.0f } }, "Vintage Limiter (sin color)" } })
        {
            auto y = runWith (d.id, d.set, bass);
            double h = 0, sb = 0;
            const double f1 = goert (y, from, 40), c = goert (y, from, 2000);
            for (int k = 2; k <= 20; ++k) { const double v = goert (y, from, 40.0 * k); h += v * v; }
            for (int k = 1; k <= 6; ++k) { const double u = goert (y, from, 2000 + 40.0 * k), w = goert (y, from, 2000 - 40.0 * k); sb += u * u + w * w; }
            const double worst = std::max (20 * std::log10 (std::sqrt (h) / f1 + 1e-20), 20 * std::log10 (std::sqrt (sb) / c + 1e-20));
            check (worst < -80.0, std::string (d.what) + ": distorsion/intermodulacion del bajo", worst, "dB");
        }

        // Saturaciones con sus valores de fabrica: poco aliasing con un tono de 15 kHz
        for (const char* id : { "exciter", "vcomp", "veq", "vlimit", "vtape" })
        {
            auto y = runWith (id, {}, high);
            double al = 0;
            for (double f : { 3000.0, 6000.0, 9000.0, 12000.0, 18000.0, 21000.0 }) { const double v = goert (y, from, f); al += v * v; }
            const double rel = 20 * std::log10 (std::sqrt (al) / goert (y, from, 15000) + 1e-20);
            check (rel < -85.0, registry()[(size_t) findModule (id)].name + " (fabrica): aliasing de un tono de 15 kHz", rel, "dB");
        }
    }

    std::printf ("\n%s\n", failures == 0 ? "TODO OK" : "HAY FALLAS");
    return failures == 0 ? 0 : 1;
}
