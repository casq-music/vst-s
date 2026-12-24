// Pruebas del motor de Pulse (sin JUCE):
//   g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp -o dsp_test && ./dsp_test

#include "Dsp/DrumEngine.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace pulse;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what, double v, const char* unit = "")
{
    std::printf ("  [%s] %s: %.4f %s\n", ok ? "OK  " : "FALLA", what.c_str(), v, unit);
    if (! ok) ++failures;
}

constexpr double fs = 48000.0;

std::vector<float> renderHit (int voice, VoiceParams p, double seconds, float vel = 1.0f)
{
    DrumEngine e;
    e.prepare (fs);
    p.pan = 0.0f;
    p.levelDb = 0.0f;
    e.setParams (voice, p);
    e.trigger (voice, vel);
    const int n = (int) (seconds * fs);
    std::vector<float> l ((size_t) n, 0.0f), r ((size_t) n, 0.0f);
    for (int i = 0; i < n; i += 256)
        e.render (l.data() + i, r.data() + i, std::min (256, n - i));
    for (int i = 0; i < n; ++i) l[(size_t) i] = (l[(size_t) i] + r[(size_t) i]) * 0.70710678f;
    return l;
}

double peakOf (const std::vector<float>& x, double from = 0, double to = 1e9)
{
    double pk = 0;
    for (size_t i = (size_t) (from * fs); i < x.size() && i < (size_t) (to * fs); ++i)
        pk = std::max (pk, (double) std::fabs (x[i]));
    return pk;
}

double dominantFreq (const std::vector<float>& x, double from, double to)   // por cruces por cero
{
    int crossings = 0;
    for (size_t i = (size_t) (from * fs) + 1; i < (size_t) (to * fs) && i < x.size(); ++i)
        if ((x[i - 1] < 0) != (x[i] < 0)) ++crossings;
    return crossings / 2.0 / (to - from);
}

bool allFinite (const std::vector<float>& x)
{
    for (float v : x) if (! std::isfinite (v)) return false;
    return true;
}
}

int main()
{
    std::printf ("\n1) Cada voz suena, sin NaN, acotada y se apaga\n");
    for (int v = 0; v < numVoices; ++v)
    {
        auto p = defaultParams (v);
        auto x = renderHit (v, p, 3.0);
        const double pk = peakOf (x);
        check (allFinite (x) && pk > 0.05 && pk < 2.5, std::string (voiceName (v)) + ": pico", pk);
        check (peakOf (x, 2.5) < 1.0e-3, std::string (voiceName (v)) + ": silencio al final (>2.5 s)", peakOf (x, 2.5));
    }

    std::printf ("\n2) Afinacion del kick\n");
    {
        auto p = defaultParams (kick); p.tone = 0.0f; p.snap = 0.0f; p.drive = 0.0f; p.decayMs = 1500;
        auto x = renderHit (kick, p, 1.0);
        const double f = dominantFreq (x, 0.25, 0.75);
        check (std::fabs (f - 50.0) < 2.0, "Tune 0 -> ~50 Hz", f, "Hz");
        p.tune = 12.0f;
        x = renderHit (kick, p, 1.0);
        const double f2 = dominantFreq (x, 0.25, 0.75);
        check (std::fabs (f2 - 100.0) < 3.0, "Tune +12 -> ~100 Hz", f2, "Hz");
        p.tune = 0.0f; p.tone = 1.0f;
        x = renderHit (kick, p, 1.0);
        const double fStart = dominantFreq (x, 0.0, 0.012);
        check (fStart > 120.0, "Tone 100%: arranca agudo (barrido)", fStart, "Hz");
    }

    std::printf ("\n3) Decay: el kick cae ~60 dB en el tiempo pedido\n");
    {
        auto p = defaultParams (kick); p.snap = 0.0f; p.drive = 0.0f; p.tone = 0.0f; p.decayMs = 400;
        auto x = renderHit (kick, p, 1.0);
        const double early = peakOf (x, 0.0, 0.05), at = peakOf (x, 0.38, 0.42);
        const double drop = 20.0 * std::log10 (at / early);
        check (drop < -50.0 && drop > -70.0, "caida a 400 ms", drop, "dB");
    }

    std::printf ("\n4) Velocity\n");
    {
        auto p = defaultParams (snare);
        const double loud = peakOf (renderHit (snare, p, 0.5, 1.0)), soft = peakOf (renderHit (snare, p, 0.5, 0.2));
        check (soft < loud * 0.6, "velocity 0.2 suena mas bajo", soft / loud);
    }

    std::printf ("\n5) El hat cerrado corta al abierto\n");
    {
        DrumEngine e; e.prepare (fs);
        e.trigger (openHat, 1.0f);
        std::vector<float> l (24000, 0.0f), r (24000, 0.0f);
        e.render (l.data(), r.data(), 4800);
        e.trigger (closedHat, 1.0f);
        e.render (l.data() + 4800, r.data() + 4800, 24000 - 4800);
        check (! e.isActive (openHat), "Open Hat se detiene", e.isActive (openHat) ? 1 : 0);
    }

    std::printf ("\n6) Re-golpe sin clic: el salto entre muestras queda acotado\n");
    {
        DrumEngine e; e.prepare (fs);
        auto p = defaultParams (kick); p.snap = 0.0f; e.setParams (kick, p);
        std::vector<float> l (9600, 0.0f), r (9600, 0.0f);
        e.trigger (kick, 1.0f);
        e.render (l.data(), r.data(), 2407);
        e.trigger (kick, 1.0f);
        e.render (l.data() + 2407, r.data() + 2407, 9600 - 2407);
        double maxJump = 0;
        for (int i = 2400; i < 2500; ++i) maxJump = std::max (maxJump, (double) std::fabs (l[(size_t) i] - l[(size_t) i - 1]));
        check (maxJump < 0.2, "salto maximo alrededor del re-golpe", maxJump);
    }

    std::printf ("\n7) Valores extremos\n");
    for (int v = 0; v < numVoices; ++v)
    {
        VoiceParams p; p.tune = 24; p.decayMs = 4000; p.tone = 1; p.snap = 1; p.drive = 1;
        auto x = renderHit (v, p, 0.5);
        VoiceParams q; q.tune = -24; q.decayMs = 10; q.tone = 0; q.snap = 0; q.drive = 0;
        auto y = renderHit (v, q, 0.5);
        check (allFinite (x) && allFinite (y) && peakOf (x) < 3.0, std::string (voiceName (v)) + ": extremos estables", peakOf (x));
    }

    std::printf ("\n8) Todas las formas de onda en todas las voces: suenan, sin NaN y con volumen parejo\n");
    for (int v = 0; v < numVoices; ++v)
    {
        auto p = defaultParams (v);
        const double ref = peakOf (renderHit (v, p, 1.0));
        double lo = 1e9, hi = 0; bool finite = true;
        for (int w = 0; w < numWaves; ++w)
        {
            p.wave = w;
            auto x = renderHit (v, p, 1.0);
            finite = finite && allFinite (x);
            const double pk = peakOf (x) / ref;
            lo = std::min (lo, pk); hi = std::max (hi, pk);
        }
        check (finite && lo > 0.25 && hi < 2.5, std::string (voiceName (v)) + ": pico relativo min", lo);
        check (finite && lo > 0.25 && hi < 2.5, std::string (voiceName (v)) + ": pico relativo max", hi);
    }

    std::printf ("\n9) Mute: la voz deja de oirse en pocos ms\n");
    {
        DrumEngine e; e.prepare (fs);
        auto p = defaultParams (kick); p.decayMs = 2000; e.setParams (kick, p);
        std::vector<float> l (48000, 0.0f), r (48000, 0.0f);
        e.trigger (kick, 1.0f);
        e.render (l.data(), r.data(), 4800);
        e.setAudible (kick, false);
        e.render (l.data() + 4800, r.data() + 4800, 48000 - 4800);
        double after = 0;
        for (int i = 4800 + 1440; i < 48000; ++i) after = std::max (after, (double) std::fabs (l[(size_t) i]));
        check (after < 1.0e-3 && e.isActive (kick), "silencio 30 ms despues del mute (la voz sigue activa)", after);
    }

    std::printf ("\n10) Attack: sube suave y despues llega al volumen normal\n");
    {
        auto p = defaultParams (kick); p.snap = 0.0f; p.drive = 0.0f; p.decayMs = 600;
        auto dry = renderHit (kick, p, 1.0);
        p.attackMs = 40;
        auto soft = renderHit (kick, p, 1.0);
        const double early = peakOf (soft, 0, 0.004) / peakOf (dry, 0, 0.004);
        const double full = peakOf (soft) / peakOf (dry);
        check (early < 0.2, "primeros 4 ms con attack 40 ms (relativo a seco)", early);
        check (full > 0.85 && full < 1.4, "pico total con attack (relativo a seco)", full);
        bool okAll = true;
        for (int v = 0; v < numVoices; ++v)
        {
            auto q = defaultParams (v); q.attackMs = 250;
            auto x = renderHit (v, q, 1.5);
            okAll = okAll && allFinite (x) && peakOf (x) > 0.01;
        }
        check (okAll, "todas las voces suenan con attack maximo", 1);
    }

    std::printf ("\n11) Mapa MIDI\n");
    check (voiceForNote (36) == kick && voiceForNote (38) == snare && voiceForNote (42) == closedHat && voiceForNote (60) == -1, "notas GM", 1);

    std::printf ("\n%s\n", failures == 0 ? "TODO OK" : "HAY FALLAS");
    return failures == 0 ? 0 : 1;
}
