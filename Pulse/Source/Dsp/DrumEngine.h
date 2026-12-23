#pragma once

// Motor de sintesis de Pulse (sin JUCE, para poder probarlo aparte).
//
// 8 voces, todas sintetizadas (no usa samples):
//   Kick, Snare, Clap, Closed Hat, Open Hat, Low Tom, High Tom, Perc
//
// Cada voz tiene los mismos 7 controles (su efecto cambia un poco segun la voz):
//   Tune   semitonos (-24..+24) sobre la afinacion base de la voz
//   Decay  ms hasta -60 dB
//   Tone   0..1  (kick: barrido de tono / snare: cuerpo vs ruido / clap y hats: brillo /
//                 toms: barrido / perc: brillo)
//   Snap   0..1  (el golpe inicial: click, chasquido o separacion de las palmas del clap)
//   Drive  0..1  saturacion suave
//   Level  dB
//   Pan    -1..+1
//
// Tune, Decay, Tone, Snap y Drive se leen al momento del golpe; Level y Pan se aplican siempre.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace pulse
{

enum Voice { kick, snare, clap, closedHat, openHat, lowTom, highTom, perc, numVoices };

inline const char* voiceName (int v)
{
    static const char* const names[numVoices] = { "Kick", "Snare", "Clap", "Closed Hat", "Open Hat", "Low Tom", "High Tom", "Perc" };
    return (v >= 0 && v < numVoices) ? names[v] : "";
}

inline const char* voiceId (int v)
{
    static const char* const ids[numVoices] = { "kick", "snare", "clap", "chat", "ohat", "ltom", "htom", "perc" };
    return (v >= 0 && v < numVoices) ? ids[v] : "";
}

// Nota MIDI principal de cada voz (General MIDI, la misma que usa el Drum Rack de Live)
inline int voiceNote (int v)
{
    static const int notes[numVoices] = { 36, 38, 39, 42, 46, 45, 48, 37 };
    return (v >= 0 && v < numVoices) ? notes[v] : -1;
}

// Nota MIDI -> voz (-1 si no suena nada)
inline int voiceForNote (int note)
{
    switch (note)
    {
        case 35: case 36:                     return kick;
        case 38: case 40:                     return snare;
        case 39:                              return clap;
        case 42: case 44:                     return closedHat;
        case 46:                              return openHat;
        case 41: case 43: case 45:            return lowTom;
        case 47: case 48: case 50:            return highTom;
        case 37: case 56: case 75: case 76:   return perc;
        default:                              return -1;
    }
}

struct VoiceParams
{
    float tune = 0.0f, decayMs = 300.0f, tone = 0.5f, snap = 0.3f, drive = 0.0f, levelDb = 0.0f, pan = 0.0f;

    bool operator== (const VoiceParams& o) const
    {
        return tune == o.tune && decayMs == o.decayMs && tone == o.tone && snap == o.snap
            && drive == o.drive && levelDb == o.levelDb && pan == o.pan;
    }
    bool operator!= (const VoiceParams& o) const { return ! (*this == o); }
};

// Valores por defecto de cada voz ("Init")
inline VoiceParams defaultParams (int v)
{
    VoiceParams p;
    switch (v)
    {
        case kick:      p.decayMs = 450; p.tone = 0.55f; p.snap = 0.35f; p.drive = 0.15f; p.levelDb = 0;  break;
        case snare:     p.decayMs = 220; p.tone = 0.55f; p.snap = 0.40f; p.drive = 0.10f; p.levelDb = -3; break;
        case clap:      p.decayMs = 280; p.tone = 0.50f; p.snap = 0.45f; p.drive = 0.00f; p.levelDb = -4; break;
        case closedHat: p.decayMs = 70;  p.tone = 0.60f; p.snap = 0.30f; p.drive = 0.00f; p.levelDb = -8; p.pan = 0.12f; break;
        case openHat:   p.decayMs = 450; p.tone = 0.60f; p.snap = 0.20f; p.drive = 0.00f; p.levelDb = -9; p.pan = 0.12f; break;
        case lowTom:    p.decayMs = 420; p.tone = 0.45f; p.snap = 0.25f; p.drive = 0.10f; p.levelDb = -4; p.pan = -0.2f; break;
        case highTom:   p.decayMs = 320; p.tone = 0.45f; p.snap = 0.25f; p.drive = 0.10f; p.levelDb = -5; p.pan = 0.2f; break;
        case perc:      p.decayMs = 220; p.tone = 0.50f; p.snap = 0.30f; p.drive = 0.00f; p.levelDb = -8; p.pan = -0.15f; break;
        default: break;
    }
    return p;
}

namespace detail
{
    constexpr double twoPi = 6.283185307179586;

    struct Noise
    {
        uint32_t s = 0x9e3779b9u;
        float next() noexcept
        {
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            return (float) ((int32_t) s) * (1.0f / 2147483648.0f);
        }
    };

    // Filtro de estado variable (TPT, estable al modular)
    struct Svf
    {
        float g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0, ic1 = 0, ic2 = 0;
        void setup (double fs, double hz, double q)
        {
            hz = std::clamp (hz, 10.0, fs * 0.45);
            g = (float) std::tan (3.141592653589793 * hz / fs);
            k = (float) (1.0 / std::max (0.05, q));
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }
        void reset() { ic1 = ic2 = 0; }
        // devuelve {low, band, high}
        inline void process (float x, float& lp, float& bp, float& hp) noexcept
        {
            const float v3 = x - ic2;
            const float v1 = a1 * ic1 + a2 * v3;
            const float v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            lp = v2; bp = v1; hp = x - k * v1 - v2;
        }
    };

    inline float decayCoef (double fs, double ms)   // multiplicador por muestra para caer 60 dB en "ms"
    {
        const double samples = std::max (1.0, ms * 0.001 * fs);
        return (float) std::exp (-6.907755 / samples);
    }

    inline float tauCoef (double fs, double seconds)  // e^(-t/tau)
    {
        return (float) std::exp (-1.0 / std::max (1.0, seconds * fs));
    }

    inline float driveShape (float x, float drive) noexcept
    {
        if (drive <= 0.001f) return x;
        const float g = 1.0f + drive * 7.0f;
        return std::tanh (x * g) / std::tanh (g);
    }
}

class DrumEngine
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate > 0 ? sampleRate : 44100.0;
        for (int v = 0; v < numVoices; ++v)
        {
            states[(size_t) v] = {};
            states[(size_t) v].noise.s = 0x1234567u + 7919u * (uint32_t) v;
            if (! paramsSet) params[(size_t) v] = defaultParams (v);
        }
        declickCoef = detail::tauCoef (fs, 0.003);
        chokeCoef = detail::tauCoef (fs, 0.004);
    }

    void setParams (int v, const VoiceParams& p)
    {
        if (v < 0 || v >= numVoices) return;
        params[(size_t) v] = p;
        paramsSet = true;
    }

    const VoiceParams& getParams (int v) const { return params[(size_t) v]; }

    void setMasterGain (float g) noexcept { master = g; }

    // velocity 0..1 (ya con la sensibilidad aplicada)
    void trigger (int v, float velocity)
    {
        if (v < 0 || v >= numVoices) return;
        auto& s = states[(size_t) v];
        const auto& p = params[(size_t) v];

        s.carry += s.last;          // lo que sonaba se apaga en 3 ms (sin clic)
        s.active = true;
        s.choking = false;
        s.t = 0;
        s.vel = std::clamp (velocity, 0.0f, 1.0f);
        s.p = p;
        s.amp = 1.0f;
        s.amp2 = 0.0f;
        s.clickEnv = 0.0f;
        s.sweepEnv = 0.0f;
        s.chokeGain = 1.0f;
        s.ampCoef = detail::decayCoef (fs, std::max (5.0f, p.decayMs));
        s.phase1 = s.phase2 = 0.0;
        for (auto& ph : s.metal) ph = 0.0;
        s.f1.reset(); s.f2.reset(); s.f3.reset();

        const double ratio = std::pow (2.0, (double) p.tune / 12.0);

        switch (v)
        {
            case kick:
                s.base = 50.0 * ratio;
                s.sweep = 1.0 + p.tone * 7.0;                       // x1 .. x8 al inicio
                s.sweepCoef = detail::tauCoef (fs, 0.012 + 0.03 * (1.0 - p.tone));
                s.sweepEnv = 1.0f;
                s.clickEnv = 1.0f;
                s.clickCoef = detail::tauCoef (fs, 0.0015);
                s.f1.setup (fs, 3500.0, 0.7);
                break;

            case snare:
                s.base = 185.0 * ratio;
                s.sweep = 0.25;
                s.sweepCoef = detail::tauCoef (fs, 0.02);
                s.sweepEnv = 1.0f;
                s.amp2 = 1.0f;
                s.amp2Coef = detail::decayCoef (fs, std::max (5.0f, p.decayMs * 0.45f));   // el cuerpo dura menos que el ruido
                s.clickEnv = 1.0f;
                s.clickCoef = detail::tauCoef (fs, 0.002);
                s.f1.setup (fs, 900.0 + 3500.0 * p.tone, 0.6);         // pasa altos del ruido
                s.f2.setup (fs, 9000.0, 0.7);                          // suaviza arriba
                break;

            case clap:
                s.base = 1150.0 * ratio;
                s.f1.setup (fs, s.base, 0.9 + 2.2 * (1.0 - p.tone));
                s.f2.setup (fs, s.base * 2.4, 0.8);
                s.burstGap = (float) ((0.006 + 0.012 * p.snap) * fs);
                s.burstCoef = detail::tauCoef (fs, 0.0028);
                s.amp = 0.0f;                                          // la cola empieza despues de las palmas
                break;

            case closedHat:
            case openHat:
            {
                if (v == closedHat)                                    // el cerrado corta al abierto
                    states[openHat].choking = states[openHat].active;
                static const double f808[6] = { 205.3, 304.4, 369.6, 522.7, 540.0, 800.0 };
                for (int i = 0; i < 6; ++i)
                    s.metalInc[(size_t) i] = f808[i] * 1.7 * ratio / fs;
                s.f1.setup (fs, 7000.0 + 4500.0 * p.tone, 1.1);       // pasa banda metalico
                s.f2.setup (fs, 6000.0 + 3000.0 * p.tone, 0.7);       // pasa altos
                s.clickEnv = 1.0f;
                s.clickCoef = detail::tauCoef (fs, 0.0015);
                break;
            }

            case lowTom:
            case highTom:
                s.base = (v == lowTom ? 95.0 : 165.0) * ratio;
                s.sweep = 0.3 + 1.5 * p.tone;
                s.sweepCoef = detail::tauCoef (fs, 0.05);
                s.sweepEnv = 1.0f;
                s.clickEnv = 1.0f;
                s.clickCoef = detail::tauCoef (fs, 0.002);
                s.f1.setup (fs, 2500.0, 0.7);
                break;

            case perc:
                s.base = 540.0 * ratio;
                s.f1.setup (fs, 1800.0 + 2600.0 * p.tone, 1.4);
                s.amp2 = 1.0f;
                s.amp2Coef = detail::tauCoef (fs, 0.012);                 // primer golpe rapido
                s.clickEnv = 1.0f;
                s.clickCoef = detail::tauCoef (fs, 0.001);
                break;

            default: break;
        }
    }

    // Suma la mezcla estereo a L y R (n muestras)
    void render (float* left, float* right, int n)
    {
        for (int v = 0; v < numVoices; ++v)
        {
            auto& s = states[(size_t) v];
            if (! s.active && std::fabs (s.carry) < 1.0e-6f)
                continue;

            const auto& live = params[(size_t) v];
            const float gain = std::pow (10.0f, live.levelDb / 20.0f) * master;
            const float pan = std::clamp (live.pan, -1.0f, 1.0f);
            const float gl = gain * std::cos ((pan + 1.0f) * 0.785398f);
            const float gr = gain * std::sin ((pan + 1.0f) * 0.785398f);

            float peak = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                float y = s.active ? sample (v, s) : 0.0f;

                if (s.choking)
                {
                    s.chokeGain *= chokeCoef;
                    y *= s.chokeGain;
                    if (s.chokeGain < 1.0e-4f) { s.active = false; s.choking = false; s.chokeGain = 1.0f; }
                }

                y += s.carry;
                s.carry *= declickCoef;
                if (std::fabs (s.carry) < 1.0e-7f) s.carry = 0.0f;

                s.last = y;
                left[i]  += y * gl;
                right[i] += y * gr;
                peak = std::max (peak, std::fabs (y) * gain);
            }
            s.meter = std::max (peak, s.meter * 0.85f);
        }
    }

    float getMeter (int v) const noexcept { return states[(size_t) v].meter; }
    bool isActive (int v) const noexcept { return states[(size_t) v].active; }

private:
    struct State
    {
        bool active = false, choking = false;
        double t = 0, base = 100, sweep = 0, phase1 = 0, phase2 = 0;
        std::array<double, 6> metal {}, metalInc {};
        float vel = 1, amp = 0, ampCoef = 0, amp2 = 0, amp2Coef = 0;
        float sweepEnv = 0, sweepCoef = 0, clickEnv = 0, clickCoef = 0;
        float burstGap = 1, burstCoef = 0, chokeGain = 1.0f;
        float carry = 0, last = 0, meter = 0;
        VoiceParams p;
        detail::Noise noise;
        detail::Svf f1, f2, f3;
    };

    float sample (int v, State& s) noexcept
    {
        using namespace detail;
        float lp, bp, hp, y = 0.0f;
        const auto& p = s.p;

        switch (v)
        {
            case kick:
            {
                const double f = s.base * (1.0 + (s.sweep - 1.0) * s.sweepEnv);
                s.sweepEnv *= s.sweepCoef;
                s.phase1 += f / fs; if (s.phase1 >= 1.0) s.phase1 -= 1.0;
                const float body = (float) std::sin (twoPi * s.phase1) * s.amp;
                s.f1.process (s.noise.next(), lp, bp, hp);
                const float click = (hp * 0.6f + bp * 0.8f) * s.clickEnv * p.snap * 1.6f;
                s.clickEnv *= s.clickCoef;
                y = body + click;
                s.amp *= s.ampCoef;
                break;
            }

            case snare:
            {
                const double f = s.base * (1.0 + s.sweep * s.sweepEnv);
                s.sweepEnv *= s.sweepCoef;
                s.phase1 += f / fs;          if (s.phase1 >= 1.0) s.phase1 -= 1.0;
                s.phase2 += f * 1.62 / fs;   if (s.phase2 >= 1.0) s.phase2 -= 1.0;
                const float body = ((float) std::sin (twoPi * s.phase1) * 0.65f + (float) std::sin (twoPi * s.phase2) * 0.35f) * s.amp2;
                s.amp2 *= s.amp2Coef;

                s.f1.process (s.noise.next(), lp, bp, hp);
                float n2l, n2b, n2h; s.f2.process (hp, n2l, n2b, n2h);
                const float noise = n2l * s.amp;
                const float click = hp * s.clickEnv * p.snap;
                s.clickEnv *= s.clickCoef;

                y = body * (1.0f - 0.6f * p.tone) + noise * (0.45f + 0.9f * p.tone) + click;
                s.amp *= s.ampCoef;
                break;
            }

            case clap:
            {
                const double gap = std::max (1.0f, s.burstGap);
                const double tt = s.t;
                float env = 0.0f;
                for (int b = 0; b < 4; ++b)
                {
                    const double start = gap * b;
                    if (tt >= start)
                        env = std::max (env, (float) std::exp (-(tt - start) / (0.0028 * fs)) * (b == 3 ? 1.0f : 0.85f));
                }
                if (tt >= gap * 3.0)
                {
                    if (s.amp == 0.0f) s.amp = 0.55f;
                    env = std::max (env, s.amp);
                    s.amp *= s.ampCoef;
                }
                const float nz = s.noise.next();
                s.f1.process (nz, lp, bp, hp);
                float b2l, b2b, b2h; s.f2.process (nz, b2l, b2b, b2h);
                y = (bp * 1.6f + b2b * 0.5f * p.tone) * env;
                break;
            }

            case closedHat:
            case openHat:
            {
                float metal = 0.0f;
                for (int i = 0; i < 6; ++i)
                {
                    auto& ph = s.metal[(size_t) i];
                    ph += s.metalInc[(size_t) i]; if (ph >= 1.0) ph -= 1.0;
                    metal += ph < 0.5 ? 1.0f : -1.0f;
                }
                metal *= (1.0f / 6.0f);
                const float nz = s.noise.next();
                const float src = metal * 0.75f + nz * (0.25f + 0.35f * p.tone);
                s.f1.process (src, lp, bp, hp);
                float h2l, h2b, h2h; s.f2.process (bp, h2l, h2b, h2h);
                const float click = s.clickEnv * p.snap * 0.8f;
                s.clickEnv *= s.clickCoef;
                y = h2h * (s.amp + click) * 2.2f;
                s.amp *= s.ampCoef;
                break;
            }

            case lowTom:
            case highTom:
            {
                const double f = s.base * (1.0 + s.sweep * s.sweepEnv);
                s.sweepEnv *= s.sweepCoef;
                s.phase1 += f / fs; if (s.phase1 >= 1.0) s.phase1 -= 1.0;
                const float body = (float) std::sin (twoPi * s.phase1) * s.amp;
                s.f1.process (s.noise.next(), lp, bp, hp);
                const float click = bp * s.clickEnv * p.snap * 1.2f;
                s.clickEnv *= s.clickCoef;
                y = body + click;
                s.amp *= s.ampCoef;
                break;
            }

            case perc:
            {
                s.phase1 += s.base / fs;          if (s.phase1 >= 1.0) s.phase1 -= 1.0;
                s.phase2 += s.base * 1.4815 / fs; if (s.phase2 >= 1.0) s.phase2 -= 1.0;   // 540 / 800 como el 808
                const float sq = ((s.phase1 < 0.5 ? 1.0f : -1.0f) + (s.phase2 < 0.5 ? 1.0f : -1.0f)) * 0.5f;
                s.f1.process (sq, lp, bp, hp);
                const float env = s.amp * 0.6f + s.amp2 * 0.4f;
                s.amp2 *= s.amp2Coef;
                const float click = s.clickEnv * p.snap * 0.5f;
                s.clickEnv *= s.clickCoef;
                y = bp * 1.3f * (env + click);
                s.amp *= s.ampCoef;
                break;
            }

            default: break;
        }

        s.t += 1.0;
        y = driveShape (y, p.drive) * (0.25f + 0.75f * s.vel);

        // Fin de la voz: envolvente bajo -90 dB
        if (s.amp < 3.0e-5f && s.amp2 < 3.0e-5f && s.clickEnv < 3.0e-5f && (v != clap || s.t > s.burstGap * 3.0 + 10))
            s.active = false;

        return y;
    }

    double fs = 44100.0;
    float master = 1.0f, declickCoef = 0.99f, chokeCoef = 0.99f;
    bool paramsSet = false;
    std::array<VoiceParams, numVoices> params {};
    std::array<State, numVoices> states {};
};

} // namespace pulse
