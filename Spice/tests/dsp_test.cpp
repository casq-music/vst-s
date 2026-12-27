// Pruebas de las curvas y filtros de Spice (sin JUCE):
//   g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp -o dsp_test && ./dsp_test

#include "Dsp/Shapers.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace spice;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what, double v, const char* unit = "")
{
    std::printf ("  [%s] %s: %.4f %s\n", ok ? "OK  " : "FALLA", what.c_str(), v, unit);
    if (! ok) ++failures;
}

double toneGainDb (Shelf::Type t, double gainDb, double freq, double testFreq, double fs = 48000.0)
{
    Shelf s;
    s.setup (t, fs, freq, gainDb);
    double peak = 0.0;
    const int n = (int) (fs * 2.0);
    for (int i = 0; i < n; ++i)
    {
        const float x = (float) std::sin (2.0 * 3.14159265358979 * testFreq * i / fs);
        const float y = s.process (x);
        if (i > n / 2) peak = std::max (peak, (double) std::fabs (y));
    }
    return 20.0 * std::log10 (peak);
}
}

int main()
{
    std::printf ("\n1) Curvas: pendiente 1 en el origen, continuas, acotadas\n");
    for (int c = 0; c < (int) Curve::count; ++c)
    {
        const Curve cv = (Curve) c;
        const float h = 1.0e-4f;
        const float slope = (shape (cv, h) - shape (cv, -h)) / (2.0f * h);
        check (std::fabs (slope - 1.0f) < 0.01f, std::string (curveName (c)) + " pendiente en 0", slope);

        float maxJump = 0.0f, maxAbs = 0.0f;
        bool finite = true;
        float prev = shape (cv, -40.0f);
        for (int i = 1; i <= 800000; ++i)
        {
            const float x = -40.0f + 80.0f * (float) i / 800000.0f;
            const float y = shape (cv, x);
            if (! std::isfinite (y)) finite = false;
            maxJump = std::max (maxJump, std::fabs (y - prev));
            maxAbs = std::max (maxAbs, std::fabs (y));
            prev = y;
        }
        check (finite && maxJump < 0.002f, std::string (curveName (c)) + " sin saltos (continua)", maxJump);
        check (maxAbs <= 1.5f, std::string (curveName (c)) + " salida acotada con entrada de +-40", maxAbs);
    }

    std::printf ("\n2) Filtros de tono (48 kHz)\n");
    check (std::fabs (toneGainDb (Shelf::Type::low, 6.0, 120.0, 20.0) - 6.0) < 0.3, "Low +6 dB: ganancia a 20 Hz", toneGainDb (Shelf::Type::low, 6.0, 120.0, 20.0), "dB");
    check (std::fabs (toneGainDb (Shelf::Type::low, 6.0, 120.0, 5000.0)) < 0.1, "Low +6 dB: sin cambio a 5 kHz", toneGainDb (Shelf::Type::low, 6.0, 120.0, 5000.0), "dB");
    check (std::fabs (toneGainDb (Shelf::Type::high, -6.0, 4500.0, 18000.0) + 6.0) < 0.5, "High -6 dB: ganancia a 18 kHz", toneGainDb (Shelf::Type::high, -6.0, 4500.0, 18000.0), "dB");
    check (std::fabs (toneGainDb (Shelf::Type::high, -6.0, 4500.0, 100.0)) < 0.1, "High -6 dB: sin cambio a 100 Hz", toneGainDb (Shelf::Type::high, -6.0, 4500.0, 100.0), "dB");
    check (std::fabs (toneGainDb (Shelf::Type::low, 0.0, 120.0, 60.0)) < 0.01, "0 dB = transparente", toneGainDb (Shelf::Type::low, 0.0, 120.0, 60.0), "dB");

    std::printf ("\n3) Quitar DC\n");
    {
        DcBlocker d; d.setup (48000.0);
        float y = 0.0f;
        for (int i = 0; i < 48000; ++i) y = d.process (0.5f);
        check (std::fabs (y) < 0.001f, "una entrada constante de 0.5 cae a ~0 en 1 s", y);
    }

    std::printf ("\n4) Anti-aliasing ADAA: la antiderivada de cada curva es correcta\n");
    for (int ci = 0; ci < (int) Curve::count; ++ci)
    {
        const auto c = (Curve) ci;
        double worst = 0.0;
        for (double x = -40.0; x <= 40.0; x += 0.01)
        {
            const double h = 1.0e-4;
            const double deriv = (antiderivative (c, x + h) - antiderivative (c, x - h)) / (2.0 * h);
            worst = std::max (worst, std::fabs (deriv - (double) shape (c, (float) x)));
        }
        check (worst < 1.0e-3, std::string (curveName (ci)) + ": derivada de la antiderivada = curva", worst);
        // con muestras casi iguales tiene que dar la curva (sin ruido numerico)
        const float a = shapeAdaa (c, 0.7f, 0.7f + 1.0e-6f), b = shape (c, 0.7f);
        check (std::fabs (a - b) < 1.0e-4f, std::string (curveName (ci)) + ": ADAA estable con muestras iguales", std::fabs (a - b));
    }

    std::printf ("\n%s\n", failures == 0 ? "TODO OK" : "HAY FALLAS");
    return failures == 0 ? 0 : 1;
}
