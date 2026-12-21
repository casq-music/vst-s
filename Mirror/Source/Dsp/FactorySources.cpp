#include "FactorySources.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mirror
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;

    struct Rng
    {
        std::uint32_t s = 22222;
        double next()        // -1..1
        {
            s ^= s << 13;
            s ^= s >> 17;
            s ^= s << 5;
            return (double) (s & 0xffffff) / (double) 0x800000 - 1.0;
        }
    };

    // Filtro pasa banda / pasa altos simple (SVF) para el ruido
    struct Svf
    {
        double ic1 = 0.0, ic2 = 0.0;
        double g = 0.0, k = 1.0, a1 = 0.0, a2 = 0.0, a3 = 0.0;

        void set (double fc, double q, double sr)
        {
            g = std::tan (kPi * std::min (fc, 0.45 * sr) / sr);
            k = 1.0 / q;
            a1 = 1.0 / (1.0 + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        // devuelve {low, band, high}
        void process (double x, double& lp, double& bp, double& hp)
        {
            const double v3 = x - ic2;
            const double v1 = a1 * ic1 + a2 * v3;
            const double v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0 * v1 - ic1;
            ic2 = 2.0 * v2 - ic2;
            lp = v2;
            bp = v1;
            hp = x - k * v1 - v2;
        }
    };

    double fade (double t, double attack, double len, double release)
    {
        double a = attack > 0.0 ? std::min (1.0, t / attack) : 1.0;
        if (release > 0.0 && t > len - release)
            a *= std::max (0.0, (len - t) / release);
        return a;
    }

    // Formantes de la vocal "a" (frecuencia, ancho, ganancia)
    double vowelA (double f)
    {
        const double F[4] = { 800.0, 1150.0, 2900.0, 3900.0 };
        const double B[4] = { 80.0, 90.0, 120.0, 130.0 };
        const double G[4] = { 1.0, 0.5, 0.15, 0.08 };
        double a = 0.02;
        for (int i = 0; i < 4; ++i)
        {
            const double d = (f - F[i]) / B[i];
            a += G[i] / (1.0 + d * d);
        }
        return a;
    }

    void normalise (std::vector<float>& x)
    {
        float peak = 0.0f;
        for (float s : x)
            peak = std::max (peak, std::abs (s));
        if (peak > 0.0f)
            for (auto& s : x)
                s *= 0.89f / peak;
    }
}

const std::vector<FactorySource>& factorySources()
{
    static const std::vector<FactorySource> list {
        { "Saw Pluck",    "Bright sawtooth pluck (A1)" },
        { "Glass Bell",   "Inharmonic glass bell (C4)" },
        { "Vowel Choir",  "Small choir singing 'ah' (A2)" },
        { "Deep Kick",    "Deep electronic kick" },
        { "Snare",        "Tight snare hit" },
        { "Wind Texture", "Evolving wind / noise texture" },
        { "Reese Bass",   "Detuned reese bass (E0)" },
        { "Square Lead",  "Hollow square lead with vibrato (C3)" },
    };
    return list;
}

std::vector<float> generateFactorySource (const std::string& name, double sr)
{
    std::vector<float> out;
    Rng rng;

    auto make = [&] (double seconds) { out.assign ((size_t) (seconds * sr), 0.0f); };

    if (name == "Saw Pluck")
    {
        const double len = 1.6, f = 110.0;
        make (len);
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / sr;
            double s = 0.0;
            for (int k = 1; k * f < 0.45 * sr && k <= 120; ++k)
                s += std::sin (2.0 * kPi * k * f * t) / k * std::exp (-t * (1.2 + 0.9 * k));
            out[i] = (float) (s * fade (t, 0.002, len, 0.05));
        }
    }
    else if (name == "Glass Bell")
    {
        const double len = 3.5, f = 523.251;
        const double ratio[7] = { 1.0, 2.0, 2.76, 4.07, 5.40, 6.9, 8.93 };
        const double amp[7]   = { 1.0, 0.45, 0.7, 0.3, 0.4, 0.2, 0.15 };
        const double dec[7]   = { 3.0, 2.0, 1.6, 1.1, 0.8, 0.6, 0.4 };
        make (len);
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / sr;
            double s = 0.0;
            for (int k = 0; k < 7; ++k)
                if (ratio[k] * f < 0.45 * sr)
                    s += amp[k] * std::sin (2.0 * kPi * ratio[k] * f * t + k) * std::exp (-t / dec[k] * 2.0);
            s += 0.15 * rng.next() * std::exp (-t / 0.004);
            out[i] = (float) (s * fade (t, 0.001, len, 0.1));
        }
    }
    else if (name == "Vowel Choir")
    {
        const double len = 3.0, f = 220.0;
        const double detune[3] = { 0.0, -9.0, 8.0 };
        double phase[3][64] = {};
        Svf breath;
        breath.set (3000.0, 0.7, sr);
        make (len);
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / sr;
            const double vib = t > 0.4 ? 0.25 * std::sin (2.0 * kPi * 5.2 * t) * std::min (1.0, (t - 0.4) / 0.5) : 0.0;
            double s = 0.0;
            for (int v = 0; v < 3; ++v)
            {
                const double fv = f * std::exp2 ((vib + detune[v] / 100.0 + 0.03 * std::sin (2.0 * kPi * (0.3 + v * 0.17) * t)) / 12.0);
                for (int k = 1; k <= 64 && k * fv < 0.45 * sr; ++k)
                {
                    phase[v][k - 1] += 2.0 * kPi * k * fv / sr;
                    s += vowelA (k * fv) * std::sin (phase[v][k - 1] + v * 1.3 * k);
                }
            }
            double lp, bp, hp;
            breath.process (rng.next(), lp, bp, hp);
            s += 0.25 * bp;
            out[i] = (float) (s * fade (t, 0.18, len, 0.35));
        }
    }
    else if (name == "Deep Kick")
    {
        const double len = 0.9;
        Svf click;
        click.set (4000.0, 0.7, sr);
        double phase = 0.0;
        make (len);
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / sr;
            const double f = 45.0 + 130.0 * std::exp (-t / 0.04);
            phase += 2.0 * kPi * f / sr;
            double lp, bp, hp;
            click.process (rng.next(), lp, bp, hp);
            const double s = std::sin (phase) * std::exp (-t / 0.32) + 0.35 * hp * std::exp (-t / 0.003);
            out[i] = (float) (s * fade (t, 0.0005, len, 0.05));
        }
    }
    else if (name == "Snare")
    {
        const double len = 0.6;
        Svf body;
        body.set (2500.0, 0.6, sr);
        make (len);
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / sr;
            double lp, bp, hp;
            body.process (rng.next(), lp, bp, hp);
            const double tone = 0.6 * std::sin (2.0 * kPi * 185.0 * t) * std::exp (-t / 0.08)
                              + 0.3 * std::sin (2.0 * kPi * 330.0 * t) * std::exp (-t / 0.05);
            const double s = tone + 0.9 * (bp + 0.4 * hp) * std::exp (-t / 0.13);
            out[i] = (float) (s * fade (t, 0.0005, len, 0.05));
        }
    }
    else if (name == "Wind Texture")
    {
        const double len = 5.0;
        Svf band, rumble;
        rumble.set (180.0, 0.7, sr);
        make (len);
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / sr;
            if (i % 32 == 0)
                band.set (900.0 * std::exp2 (1.2 * std::sin (2.0 * kPi * 0.17 * t) + 0.4 * std::sin (2.0 * kPi * 0.43 * t)), 2.5, sr);
            const double n = rng.next();
            double lp, bp, hp, lp2, bp2, hp2;
            band.process (n, lp, bp, hp);
            rumble.process (n, lp2, bp2, hp2);
            const double swell = 0.6 + 0.4 * std::sin (2.0 * kPi * 0.21 * t);
            out[i] = (float) ((bp * 1.2 + lp2 * 0.5) * swell * fade (t, 0.6, len, 0.8));
        }
    }
    else if (name == "Reese Bass")
    {
        const double len = 2.5, f = 41.2034;
        make (len);
        double ph[2][200] = {};
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / sr;
            double s = 0.6 * std::sin (2.0 * kPi * f * t);
            for (int v = 0; v < 2; ++v)
            {
                const double fv = f * std::exp2 ((v == 0 ? -0.12 : 0.12) / 12.0);
                for (int k = 1; k <= 200 && k * fv < 6000.0; ++k)
                {
                    ph[v][k - 1] += 2.0 * kPi * k * fv / sr;
                    const double roll = k * fv > 700.0 ? 700.0 / (k * fv) : 1.0;
                    s += 0.5 * std::sin (ph[v][k - 1]) / k * roll * roll;
                }
            }
            out[i] = (float) (s * fade (t, 0.01, len, 0.15));
        }
    }
    else if (name == "Square Lead")
    {
        const double len = 2.0, f = 261.626;
        make (len);
        double ph[80] = {};
        for (size_t i = 0; i < out.size(); ++i)
        {
            const double t = (double) i / sr;
            const double vib = t > 0.3 ? 0.18 * std::sin (2.0 * kPi * 5.6 * t) : 0.0;
            const double fv = f * std::exp2 (vib / 12.0);
            double s = 0.0;
            for (int k = 1; k <= 80 && k * fv < 0.45 * sr; k += 2)
            {
                ph[k - 1] += 2.0 * kPi * k * fv / sr;
                s += std::sin (ph[k - 1]) / k;
            }
            out[i] = (float) (s * fade (t, 0.005, len, 0.1));
        }
    }

    normalise (out);
    return out;
}

} // namespace mirror
