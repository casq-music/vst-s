#pragma once

// Curvas de saturación de Spice (C++ puro, sin JUCE: se prueban en tests/dsp_test.cpp).
// Todas tienen pendiente 1 en el origen: con señales pequeñas no cambian el volumen,
// solo cambia el "carácter" cuando la señal empuja hacia la curva.

#include <algorithm>
#include <cmath>

namespace spice
{

enum class Curve { soft = 0, hard, tube, tape, fuzz, fold, count };

inline const char* curveName (int i)
{
    static const char* const names[] = { "Soft", "Hard", "Tube", "Tape", "Fuzz", "Fold" };
    return names[std::clamp (i, 0, (int) Curve::count - 1)];
}

inline float shape (Curve c, float x) noexcept
{
    switch (c)
    {
        case Curve::soft:                                       // tanh: redonda y cálida
            return std::tanh (x);

        case Curve::hard:                                       // recorte duro con rodilla mínima
        {
            const float knee = 0.9f;
            const float a = std::fabs (x);
            if (a <= knee) return x;
            const float over = (a - knee) / (1.0f - knee);
            const float y = knee + (1.0f - knee) * std::tanh (over);
            return std::copysign (y, x);
        }

        case Curve::tube:                                       // asimétrica: añade armónicos pares
        {
            constexpr float b = 0.25f;
            const float tb = std::tanh (b);
            return (std::tanh (x + b) - tb) / (1.0f - tb * tb);
        }

        case Curve::tape:                                       // arcotangente: suave, comprime los picos
            return 0.63661977f * std::atan (1.5707963f * x);

        case Curve::fuzz:                                       // asimétrica y agresiva
            return x >= 0.0f ? 1.0f - std::exp (-x)
                             : -(1.0f - std::exp (1.5f * x)) / 1.5f;

        case Curve::fold:                                       // plegado de onda: armónicos metálicos
            return std::sin (x);

        default:
            return x;
    }
}

// Antiderivada de cada curva (en double: se restan valores parecidos y float no alcanza).
// Sirve para el anti-aliasing ADAA de abajo.
inline double logCosh (double x) noexcept
{
    const double a = std::fabs (x);
    return a + std::log1p (std::exp (-2.0 * a)) - 0.69314718055994531;
}

inline double antiderivative (Curve c, double x) noexcept
{
    switch (c)
    {
        case Curve::soft: return logCosh (x);

        case Curve::hard:
        {
            const double knee = 0.9, a = std::fabs (x);
            if (a <= knee) return 0.5 * x * x;
            const double w = 1.0 - knee;
            return 0.5 * knee * knee + knee * (a - knee) + w * w * logCosh ((a - knee) / w);
        }

        case Curve::tube:
        {
            const double b = 0.25, tb = std::tanh (b);
            return (logCosh (x + b) - logCosh (b) - tb * x) / (1.0 - tb * tb);
        }

        case Curve::tape:
        {
            const double k = 1.5707963267948966, c = 0.63661977236758134;
            return c * (x * std::atan (k * x) - std::log1p (k * k * x * x) / (2.0 * k));
        }

        case Curve::fuzz:
            return x >= 0.0 ? x + std::exp (-x) - 1.0
                            : -(x - std::exp (1.5 * x) / 1.5) / 1.5 - 1.0 / 2.25;

        case Curve::fold:
            return 1.0 - std::cos (x);

        default:
            return 0.5 * x * x;
    }
}

// Anti-aliasing ADAA de 1er orden (antiderivada): en vez de evaluar la curva en cada muestra, se usa
// el promedio exacto de la curva entre la muestra anterior y la actual. Corta gran parte del aliasing
// que el oversampling no alcanza a quitar (sobre todo con mucho Drive, Hard y Fold).
// Atrasa media muestra: la señal limpia de la mezcla se promedia igual para que queden alineadas.
inline float shapeAdaa (Curve c, float x, float xPrev) noexcept
{
    const double d = (double) x - (double) xPrev;
    if (std::fabs (d) < 1.0e-5)
        return shape (c, 0.5f * (x + xPrev));
    return (float) ((antiderivative (c, x) - antiderivative (c, xPrev)) / d);
}

// La curva "Tube" y "Fuzz" generan componente continua (DC): conviene quitarla después
inline bool curveMakesDc (Curve c) noexcept { return c == Curve::tube || c == Curve::fuzz; }

//==============================================================================
// Filtro shelving (estante) en forma SVF/TPT (Cytomic): estable aunque se mueva la ganancia.
struct Shelf
{
    enum class Type { low, high };

    void setup (Type t, double sampleRate, double freqHz, double gainDb, double q = 0.7071) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = std::tan (3.14159265358979323846 * std::min (freqHz, 0.45 * sampleRate) / sampleRate);
        const double g = (t == Type::low) ? w / std::sqrt (A) : w * std::sqrt (A);
        k = 1.0 / q;
        a1 = 1.0 / (1.0 + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;

        if (t == Type::low) { m0 = 1.0;   m1 = k * (A - 1.0);       m2 = A * A - 1.0; }
        else                { m0 = A * A; m1 = k * (1.0 - A) * A;   m2 = 1.0 - A * A; }
    }

    void reset() noexcept { ic1 = ic2 = 0.0; }

    float process (float in) noexcept
    {
        const double v0 = in;
        const double v3 = v0 - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return (float) (m0 * v0 + m1 * v1 + m2 * v2);
    }

    double k = 1.4142, a1 = 0, a2 = 0, a3 = 0, m0 = 1, m1 = 0, m2 = 0;
    double ic1 = 0, ic2 = 0;
};

// Pasa-altos de un polo a ~8 Hz para quitar la componente continua
struct DcBlocker
{
    void setup (double sampleRate) noexcept { r = std::exp (-2.0 * 3.14159265358979323846 * 8.0 / sampleRate); }
    void reset() noexcept { x1 = y1 = 0.0; }
    float process (float x) noexcept
    {
        const double y = (double) x - x1 + r * y1;
        x1 = x; y1 = y;
        return (float) y;
    }
    double r = 0.999, x1 = 0, y1 = 0;
};

} // namespace spice
