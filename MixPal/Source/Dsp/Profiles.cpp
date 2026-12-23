#include "Profiles.h"

#include <cmath>
#include <initializer_list>
#include <utility>
#include <vector>

namespace mixpal
{

namespace
{
    using I = Instrument;

    // Estilo = rasgos de la curva tonal + loudness típico + ajustes de nivel por instrumento
    struct StyleDef
    {
        const char* name;
        float sub, lowMid, presence, air, tilt;      // dB, dB, dB, dB, dB/oct (pendiente sobre 250 Hz)
        float loudness;                              // LUFS integrado típico
        std::vector<std::pair<I, float>> levels;     // ajuste de nivel vs. la tabla base
    };

    struct GenreDef
    {
        const char* name;
        std::vector<StyleDef> styles;               // el primero es "General"
    };

    const std::vector<GenreDef>& genres()
    {
        static const std::vector<GenreDef> g {
            { "Dubstep", {
                { "General",          4.0f, -0.5f, 0.5f,  0.0f, 3.0f, -5.5f, { { I::MidBass, 1.5f }, { I::Kick, -0.5f } } },
                { "Colour Bass",      3.0f, -1.0f, 1.2f,  0.8f, 2.9f, -6.0f, { { I::MidBass, 1.0f }, { I::Lead, 1.0f }, { I::Pad, 1.0f } } },
                { "Tearout",          4.0f,  0.0f, 1.6f,  0.2f, 2.7f, -4.5f, { { I::MidBass, 2.0f }, { I::Snare, 0.5f }, { I::Pad, -2.0f } } },
                { "Riddim",           4.5f,  0.5f, 0.8f, -0.3f, 3.2f, -5.0f, { { I::MidBass, 2.0f }, { I::Lead, -1.0f }, { I::Pad, -3.0f } } },
                { "Melodic Dubstep",  3.0f, -1.5f, 1.0f,  1.5f, 2.9f, -6.5f, { { I::Pad, 3.0f }, { I::Lead, 1.0f }, { I::Vocal, 1.0f }, { I::MidBass, -1.0f } } },
                { "Brostep",          3.5f,  0.0f, 1.8f,  0.5f, 2.7f, -5.0f, { { I::MidBass, 1.5f }, { I::Lead, 0.5f } } },
            } },
            { "Drum & Bass", {
                { "General",          3.5f, -1.0f, 1.0f,  0.5f, 3.0f, -6.5f, { { I::Snare, 1.5f }, { I::Sub, 0.5f }, { I::Hats, 1.0f } } },
                { "Liquid",           2.5f, -1.5f, 0.5f,  1.5f, 3.0f, -8.0f, { { I::Pad, 2.0f }, { I::Vocal, 1.0f }, { I::MidBass, -2.0f }, { I::Snare, 1.0f } } },
                { "Neurofunk",        3.5f, -0.5f, 1.5f,  0.5f, 2.8f, -5.5f, { { I::MidBass, 1.5f }, { I::Snare, 1.5f }, { I::Pad, -2.0f } } },
                { "Jump Up",          4.0f,  0.0f, 1.2f,  0.0f, 3.0f, -5.5f, { { I::MidBass, 1.5f }, { I::Sub, 0.5f }, { I::Snare, 1.0f } } },
                { "Dancefloor",       3.5f, -1.0f, 1.3f,  1.0f, 2.9f, -6.0f, { { I::Lead, 1.0f }, { I::Vocal, 1.0f }, { I::Snare, 1.5f } } },
                { "Jungle",           2.5f, -0.5f, 0.5f,  0.5f, 3.3f, -8.0f, { { I::Drums, 1.5f }, { I::Snare, 1.0f }, { I::MidBass, -2.0f } } },
            } },
            { "House", {
                { "General",          3.0f, -1.0f, 0.5f,  1.0f, 3.3f, -7.5f, { { I::Kick, 1.0f }, { I::Hats, 2.0f }, { I::MidBass, -2.0f } } },
                { "Tech House",       3.5f, -1.0f, 0.3f,  1.0f, 3.4f, -7.0f, { { I::Kick, 1.5f }, { I::Hats, 1.0f }, { I::Lead, -1.0f } } },
                { "Deep House",       2.5f, -0.5f, 0.0f,  0.5f, 3.6f, -9.0f, { { I::Pad, 2.0f }, { I::Vocal, 1.0f }, { I::Hats, -1.0f } } },
                { "Bass House",       4.0f, -0.5f, 1.0f,  0.8f, 3.1f, -6.0f, { { I::MidBass, 2.0f }, { I::Kick, 0.5f } } },
                { "Progressive House",2.5f, -1.0f, 1.0f,  1.5f, 3.1f, -7.5f, { { I::Lead, 1.5f }, { I::Pad, 1.5f } } },
                { "Future House",     3.0f, -1.0f, 1.3f,  1.2f, 3.0f, -6.5f, { { I::Lead, 1.0f }, { I::MidBass, 1.0f } } },
            } },
            { "Trap / Hip-Hop", {
                { "General",          5.0f, -1.0f, 0.5f,  1.0f, 3.2f, -7.0f, { { I::Sub, 1.5f }, { I::Kick, -1.0f }, { I::Hats, 1.0f }, { I::Vocal, 1.0f } } },
                { "Hybrid Trap",      4.5f, -0.5f, 1.3f,  0.8f, 2.9f, -5.5f, { { I::MidBass, 1.5f }, { I::Lead, 0.5f } } },
                { "Festival Trap",    4.5f, -1.0f, 1.2f,  1.0f, 3.0f, -5.5f, { { I::Lead, 1.0f }, { I::Snare, 1.0f } } },
                { "Drill",            5.5f, -1.0f, 0.3f,  0.8f, 3.4f, -7.5f, { { I::Sub, 2.0f }, { I::Vocal, 1.0f }, { I::Kick, -2.0f } } },
                { "Phonk",            5.0f,  0.0f, 0.8f,  0.5f, 3.2f, -6.0f, { { I::Sub, 1.0f }, { I::Hats, 1.0f }, { I::Lead, 0.5f } } },
                { "Boom Bap",         2.5f, -0.5f, 0.5f,  0.0f, 3.6f, -9.0f, { { I::Drums, 2.0f }, { I::Snare, 1.0f }, { I::Vocal, 1.0f } } },
            } },
            { "Future Bass", {
                { "General",          2.5f, -1.5f, 1.5f,  1.0f, 2.8f, -7.0f, { { I::Pad, 3.0f }, { I::Lead, 1.0f }, { I::MidBass, -1.0f } } },
                { "Kawaii",           2.0f, -1.5f, 1.8f,  1.8f, 2.6f, -7.0f, { { I::Lead, 1.5f }, { I::Pad, 2.0f } } },
                { "Melodic Bass",     3.0f, -1.5f, 1.2f,  1.2f, 2.9f, -6.5f, { { I::Pad, 2.0f }, { I::Lead, 1.0f } } },
                { "Wave",             3.5f, -1.0f, 0.5f,  1.0f, 3.3f, -8.0f, { { I::Pad, 3.0f }, { I::Sub, 1.0f }, { I::FX, 2.0f } } },
                { "Future Garage",    2.5f, -0.5f, 0.3f,  0.5f, 3.6f, -10.0f, { { I::Drums, 1.0f }, { I::Pad, 2.0f }, { I::Vocal, 1.0f } } },
                { "Chillstep",        2.5f, -1.0f, 0.5f,  1.0f, 3.4f, -9.0f, { { I::Pad, 3.0f }, { I::Vocal, 1.0f }, { I::MidBass, -2.0f } } },
            } },
            { "Pop", {
                { "General",          1.5f, -0.5f, 1.0f,  1.5f, 3.0f, -8.0f, { { I::Vocal, 2.0f }, { I::Lead, -1.0f }, { I::MidBass, -2.0f } } },
                { "Dance Pop",        2.5f, -1.0f, 1.2f,  1.5f, 2.9f, -7.0f, { { I::Kick, 1.0f }, { I::Vocal, 2.0f } } },
                { "Electropop",       2.0f, -1.0f, 1.0f,  1.5f, 3.0f, -7.5f, { { I::Lead, 1.0f }, { I::Vocal, 1.5f } } },
                { "Hyperpop",         3.0f,  0.0f, 2.0f,  1.5f, 2.5f, -5.0f, { { I::Lead, 1.5f }, { I::Vocal, 1.5f }, { I::MidBass, 1.0f } } },
                { "Indie Pop",        1.0f,  0.0f, 0.5f,  1.0f, 3.3f, -10.0f, { { I::Vocal, 1.5f }, { I::Drums, 1.0f } } },
                { "R&B",              3.0f, -0.5f, 0.5f,  1.0f, 3.4f, -9.0f, { { I::Vocal, 2.5f }, { I::Sub, 1.0f } } },
            } },
        };
        return g;
    }

    // Niveles base (dB respecto de la mezcla) antes de los ajustes del estilo
    constexpr std::array<float, kNumInstruments> kBaseLevels {
        -6.0f,   // Kick
        -8.0f,   // Snare / Clap
        -16.0f,  // Hats / Perc
        -4.0f,   // Drums (bus)
        -7.0f,   // Sub Bass
        -6.0f,   // Mid Bass
        -9.0f,   // Lead / Synth
        -14.0f,  // Pad / Chords
        -7.0f,   // Vocal
        -15.0f,  // FX / Riser
        -12.0f,  // Other
    };

    float bell (float octavesFromCentre, float widthOct)
    {
        const float x = octavesFromCentre / widthOct;
        return std::exp (-0.5f * x * x * 4.0f);
    }

    // Curva por puntos (frecuencia, dB) interpolada en escala logarítmica
    std::array<float, kNumBands> fromPoints (std::initializer_list<std::pair<float, float>> pts)
    {
        std::vector<std::pair<float, float>> p (pts);
        std::array<float, kNumBands> out {};
        for (int b = 0; b < kNumBands; ++b)
        {
            const float f = bandCentres()[(size_t) b];
            if (f <= p.front().first)
            {
                // Bajo el primer punto: cae 12 dB por octava
                out[(size_t) b] = p.front().second - 12.0f * std::log2 (p.front().first / f);
                continue;
            }
            if (f >= p.back().first)
            {
                out[(size_t) b] = p.back().second - 12.0f * std::log2 (f / p.back().first);
                continue;
            }
            for (size_t i = 0; i + 1 < p.size(); ++i)
                if (f >= p[i].first && f <= p[i + 1].first)
                {
                    const float t = std::log2 (f / p[i].first) / std::log2 (p[i + 1].first / p[i].first);
                    out[(size_t) b] = p[i].second + (p[i + 1].second - p[i].second) * t;
                    break;
                }
        }
        return out;
    }
}

//==============================================================================
const char* instrumentName (int i)
{
    static const char* const n[kNumInstruments] = { "Kick", "Snare / Clap", "Hats / Perc", "Drums (bus)", "Sub Bass",
                                                    "Mid Bass", "Lead / Synth", "Pad / Chords", "Vocal", "FX / Riser", "Other" };
    return (i >= 0 && i < kNumInstruments) ? n[i] : "?";
}

int numGenres() { return (int) genres().size(); }

const char* genreName (int g)
{
    return (g >= 0 && g < numGenres()) ? genres()[(size_t) g].name : "?";
}

int numStyles (int g)
{
    return (g >= 0 && g < numGenres()) ? (int) genres()[(size_t) g].styles.size() : 0;
}

const char* styleName (int g, int s)
{
    return (s >= 0 && s < numStyles (g)) ? genres()[(size_t) g].styles[(size_t) s].name : "?";
}

Profile makeProfile (int genre, int style)
{
    genre = std::clamp (genre, 0, numGenres() - 1);
    style = std::clamp (style, 0, numStyles (genre) - 1);
    const auto& st = genres()[(size_t) genre].styles[(size_t) style];

    Profile p;
    for (int b = 0; b < kNumBands; ++b)
    {
        const float f = bandCentres()[(size_t) b];
        float db = 0.0f;
        db += st.sub * bell (std::log2 (f / 55.0f), 1.3f);
        db += st.lowMid * bell (std::log2 (f / 350.0f), 1.1f);
        db += st.presence * bell (std::log2 (f / 3000.0f), 1.3f);
        if (f > 6000.0f)
            db += st.air * std::min (1.0f, std::log2 (f / 6000.0f));
        if (f > 250.0f)
            db -= st.tilt * std::log2 (f / 250.0f);
        if (f > 10000.0f)
            db -= 2.0f * std::log2 (f / 10000.0f);       // caída natural del extremo agudo
        if (f < 30.0f)
            db -= 8.0f * std::log2 (30.0f / f);          // infrasónicos
        p.tonal[(size_t) b] = db;
    }

    p.loudness = st.loudness;
    p.relLevel = kBaseLevels;
    for (const auto& adj : st.levels)
        p.relLevel[(size_t) adj.first] += adj.second;
    return p;
}

//==============================================================================
bool hasTonalTarget (Instrument i)
{
    return i != Instrument::Other;
}

std::array<float, kNumBands> instrumentShape (Instrument i)
{
    switch (i)
    {
        case I::Kick:    return fromPoints ({ { 30, -6 }, { 45, 0 }, { 65, 1 }, { 100, -2 }, { 160, -7 }, { 300, -12 }, { 600, -14 },
                                              { 1200, -14 }, { 2500, -11 }, { 4500, -10 }, { 8000, -15 }, { 14000, -24 } });
        case I::Snare:   return fromPoints ({ { 100, -12 }, { 180, -2 }, { 230, 0 }, { 400, -4 }, { 900, -5 }, { 2500, -4 },
                                              { 5000, -5 }, { 9000, -9 }, { 15000, -16 } });
        case I::Hats:    return fromPoints ({ { 400, -28 }, { 1000, -16 }, { 3000, -6 }, { 6000, 0 }, { 10000, 0 }, { 15000, -5 } });
        case I::Drums:   return fromPoints ({ { 35, -3 }, { 60, 0 }, { 100, -1 }, { 250, -6 }, { 500, -8 }, { 1000, -9 },
                                              { 3000, -9 }, { 6000, -9 }, { 10000, -11 }, { 15000, -16 } });
        case I::Sub:     return fromPoints ({ { 25, -4 }, { 40, 0 }, { 80, 0 }, { 120, -6 }, { 250, -22 }, { 500, -36 } });
        case I::MidBass: return fromPoints ({ { 45, -10 }, { 80, -2 }, { 150, 0 }, { 300, -2 }, { 600, -4 }, { 1500, -5 },
                                              { 3000, -6 }, { 6000, -10 }, { 12000, -18 } });
        case I::Lead:    return fromPoints ({ { 90, -22 }, { 150, -10 }, { 300, -3 }, { 600, 0 }, { 1200, 0 }, { 2400, -1 },
                                              { 4500, -3 }, { 8000, -8 }, { 15000, -16 } });
        case I::Pad:     return fromPoints ({ { 80, -18 }, { 160, -6 }, { 320, -2 }, { 650, 0 }, { 1500, -2 }, { 4000, -6 },
                                              { 8000, -10 }, { 15000, -16 } });
        case I::Vocal:   return fromPoints ({ { 80, -22 }, { 120, -10 }, { 220, -2 }, { 400, -3 }, { 800, -2 }, { 1600, -3 },
                                              { 3000, -1 }, { 5000, -3 }, { 8000, -6 }, { 12000, -8 }, { 16000, -14 } });
        case I::FX:      return fromPoints ({ { 50, -10 }, { 200, -3 }, { 1000, -2 }, { 4000, -4 }, { 10000, -8 }, { 16000, -12 } });
        case I::Other:
        case I::count:
        default:         break;
    }
    std::array<float, kNumBands> flat {};
    return flat;
}

CompTarget compTarget (Instrument i)
{
    switch (i)
    {
        case I::Kick:    return { true, 2.5f, 25.0f, 80.0f, 2.5f };
        case I::Snare:   return { true, 4.0f, 15.0f, 90.0f, 4.0f };
        case I::Hats:    return { true, 2.0f, 5.0f, 60.0f, 2.0f };
        case I::Drums:   return { true, 4.0f, 30.0f, 100.0f, 3.5f };
        case I::Sub:     return { true, 4.0f, 10.0f, 120.0f, 4.0f };
        case I::MidBass: return { true, 3.0f, 8.0f, 90.0f, 4.0f };
        case I::Lead:    return { true, 3.0f, 10.0f, 120.0f, 3.0f };
        case I::Pad:     return { true, 2.0f, 30.0f, 250.0f, 2.0f };
        case I::Vocal:   return { true, 3.5f, 5.0f, 80.0f, 6.0f };
        case I::FX:      return { false, 2.0f, 20.0f, 150.0f, 2.0f };
        case I::Other:
        case I::count:
        default:         return { false, 2.0f, 15.0f, 120.0f, 2.0f };
    }
}

HpfRange hpfRange (Instrument i)
{
    switch (i)
    {
        case I::Kick:    return { true, 20.0f, 30.0f };
        case I::Snare:   return { true, 80.0f, 160.0f };
        case I::Hats:    return { true, 250.0f, 700.0f };
        case I::Drums:   return { true, 20.0f, 30.0f };
        case I::Sub:     return { true, 18.0f, 25.0f };
        case I::MidBass: return { true, 30.0f, 70.0f };
        case I::Lead:    return { true, 90.0f, 220.0f };
        case I::Pad:     return { true, 110.0f, 260.0f };
        case I::Vocal:   return { true, 70.0f, 150.0f };
        case I::FX:      return { true, 40.0f, 160.0f };
        case I::Other:
        case I::count:
        default:         return { true, 20.0f, 40.0f };
    }
}

float warmthDefault (Instrument i)
{
    switch (i)
    {
        case I::MidBass: return 0.15f;
        case I::Drums:   return 0.10f;
        case I::Lead:    return 0.08f;
        case I::Vocal:   return 0.05f;
        case I::Snare:   return 0.08f;
        default:         return 0.0f;
    }
}

bool inHomeRange (Instrument i, float hz)
{
    auto in = [hz] (float a, float b) { return hz >= a && hz <= b; };
    switch (i)
    {
        case I::Kick:    return in (35, 120) || in (2000, 5000);
        case I::Snare:   return in (150, 300) || in (1000, 5000);
        case I::Hats:    return in (5000, 16000);
        case I::Drums:   return in (40, 120) || in (150, 300) || in (2000, 12000);
        case I::Sub:     return in (20, 90);
        case I::MidBass: return in (90, 500) || in (800, 4000);
        case I::Lead:    return in (500, 5000);
        case I::Vocal:   return in (150, 500) || in (1000, 5000);
        default:         return false;
    }
}

int priority (Instrument i)
{
    switch (i)
    {
        case I::Vocal:   return 10;
        case I::Kick:    return 9;
        case I::Snare:   return 8;
        case I::Sub:     return 7;
        case I::Lead:    return 6;
        case I::MidBass: return 5;
        case I::Drums:   return 4;
        case I::Hats:    return 3;
        case I::Pad:     return 2;
        case I::FX:      return 1;
        default:         return 0;
    }
}

} // namespace mixpal
