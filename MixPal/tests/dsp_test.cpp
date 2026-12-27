// Pruebas del motor de MixPal (sin JUCE).
//   g++ -std=c++17 -O2 -ISource tests/dsp_test.cpp Source/Dsp/*.cpp -o dsp_test && ./dsp_test

#include "Dsp/Assistant.h"
#include "Dsp/Chain.h"
#include "Dsp/Hub.h"
#include "Dsp/Loudness.h"
#include "Dsp/Profiles.h"
#include "Dsp/Registry.h"
#include "Dsp/Spectrum.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace mixpal;

static int failures = 0;
static void check (bool ok, const std::string& what)
{
    std::printf ("  [%s] %s\n", ok ? " OK " : "FAIL", what.c_str());
    if (! ok)
        ++failures;
}

static const double SR = 48000.0;
using Buf = std::vector<float>;

//==============================================================================
// Señales de prueba
static Buf pinkNoise (double seconds, float level, unsigned seed = 1)
{
    std::mt19937 g (seed);
    std::normal_distribution<float> d (0.0f, 1.0f);
    Buf x ((size_t) (seconds * SR));
    float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;   // Paul Kellet
    for (auto& v : x)
    {
        const float w = d (g);
        b0 = 0.99886f * b0 + w * 0.0555179f; b1 = 0.99332f * b1 + w * 0.0750759f;
        b2 = 0.96900f * b2 + w * 0.1538520f; b3 = 0.86650f * b3 + w * 0.3104856f;
        b4 = 0.55000f * b4 + w * 0.5329522f; b5 = -0.7616f * b5 - w * 0.0168980f;
        v = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f) * 0.11f * level;
        b6 = w * 0.115926f;
    }
    return x;
}

static Buf kick (double seconds)
{
    Buf x ((size_t) (seconds * SR), 0.0f);
    for (double start = 0.0; start < seconds; start += 0.5)
    {
        double ph = 0.0;
        for (size_t i = (size_t) (start * SR); i < x.size() && i < (size_t) ((start + 0.4) * SR); ++i)
        {
            const double t = (double) i / SR - start;
            ph += 2.0 * M_PI * (48.0 + 120.0 * std::exp (-t / 0.03)) / SR;
            x[i] += (float) (0.9 * std::sin (ph) * std::exp (-t / 0.12));
        }
    }
    return x;
}

static Buf sub (double seconds)
{
    Buf x ((size_t) (seconds * SR));
    const double notes[] = { 49.0, 55.0, 41.2, 46.2 };
    double ph = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double f = notes[(i / (size_t) (SR)) % 4];
        ph += 2.0 * M_PI * f / SR;
        x[i] = (float) (0.7 * std::sin (ph));
    }
    return x;
}

static Buf hats (double seconds)
{
    std::mt19937 g (5);
    std::uniform_real_distribution<float> d (-1.0f, 1.0f);
    Buf x ((size_t) (seconds * SR), 0.0f);
    Biquad hp;
    hp.set (Biquad::Type::HighPass, SR, 7000.0, 0.7);
    for (double start = 0.0; start < seconds; start += 0.25)
        for (size_t i = (size_t) (start * SR); i < x.size() && i < (size_t) ((start + 0.1) * SR); ++i)
            x[i] = d (g) * 0.5f * (float) std::exp (-((double) i / SR - start) / 0.03);
    for (auto& v : x)
        v = hp.process (v);
    return x;
}

static Buf snare (double seconds)
{
    std::mt19937 g (9);
    std::uniform_real_distribution<float> d (-1.0f, 1.0f);
    Buf x ((size_t) (seconds * SR), 0.0f);
    Biquad bp;
    bp.set (Biquad::Type::BandPass, SR, 2500.0, 0.6);
    for (double start = 0.5; start < seconds; start += 1.0)
        for (size_t i = (size_t) (start * SR); i < x.size() && i < (size_t) ((start + 0.3) * SR); ++i)
        {
            const double t = (double) i / SR - start;
            x[i] = (float) (0.5 * std::sin (2 * M_PI * 200 * t) * std::exp (-t / 0.06)
                            + 0.8 * bp.process (d (g)) * std::exp (-t / 0.1));
        }
    return x;
}

static Buf saw (double seconds, const std::vector<double>& notes, double noteLen, int maxHarm, double rolloffHz, float level)
{
    Buf x ((size_t) (seconds * SR));
    std::vector<double> ph ((size_t) maxHarm, 0.0);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const double f = notes[(size_t) ((double) i / SR / noteLen) % notes.size()];
        double s = 0.0;
        for (int k = 1; k <= maxHarm && k * f < 0.45 * SR; ++k)
        {
            ph[(size_t) k - 1] += 2.0 * M_PI * k * f / SR;
            const double roll = k * f > rolloffHz ? rolloffHz / (k * f) : 1.0;
            s += std::sin (ph[(size_t) k - 1]) / k * roll * roll;
        }
        x[i] = (float) (s * level);
    }
    return x;
}

// Corre la señal por la misma cadena que usa el plugin mientras está en LISTEN
static ListenResult listenTo (const Buf& l, const Buf& r, ListenCollector& c)
{
    SpectrumAnalyzer an;
    an.prepare (SR);
    LoudnessMeter lm;
    lm.prepare (SR);
    c.prepare (SR, SpectrumAnalyzer::kBins);
    c.start();
    const int block = 512;
    for (size_t pos = 0; pos + block <= l.size() && c.isActive(); pos += block)
    {
        if (an.push (l.data() + pos, r.data() + pos, block))
            c.addFrame (an.bandPower(), an.binPower());
        for (int i = 0; i < block; ++i)
            if (lm.process (l[pos + (size_t) i], r[pos + (size_t) i]))
                c.addLoudnessBlock (lm.lastBlockEnergy());
        c.addSamples (l.data() + pos, r.data() + pos, block);
    }
    return analyseListen (c);
}

static ListenResult listenMono (const Buf& x, ListenCollector& c) { return listenTo (x, x, c); }

int main()
{
    //--------------------------------------------------------------------------
    std::printf ("1. Filtros\n");
    {
        Biquad f;
        f.set (Biquad::Type::Peak, SR, 1000.0, 2.0, -6.0);
        check (std::abs (f.magnitudeDb (1000.0, SR) + 6.0) < 0.01, "campana -6 dB en su centro");
        f.set (Biquad::Type::LowShelf, SR, 100.0, 0.7, 4.0);
        check (std::abs (f.magnitudeDb (20.0, SR) - 4.0) < 0.3 && std::abs (f.magnitudeDb (5000.0, SR)) < 0.1, "low shelf +4 dB");
        ChainSettings s;
        s.hpfOn = true;
        s.hpfFreq = 100.0f;
        check (std::abs (TrackChain::responseDb (s, 100.0, SR) + 3.0) < 0.2 && TrackChain::responseDb (s, 50.0, SR) < -22.0,
               "pasa altos 24 dB/oct (-3 dB en el corte, < -22 dB una octava abajo)");
    }

    //--------------------------------------------------------------------------
    std::printf ("2. Loudness (BS.1770)\n");
    {
        // EBU Tech 3341: seno de 1 kHz a -23 dBFS en ambos canales = -23 LUFS; en un solo canal, 3 dB menos
        for (int stereo = 1; stereo >= 0; --stereo)
        {
            LoudnessMeter m;
            m.prepare (SR);
            std::vector<double> blocks;
            const float amp = std::pow (10.0f, -23.0f / 20.0f);
            for (int i = 0; i < (int) (5 * SR); ++i)
            {
                const float v = amp * (float) std::sin (2 * M_PI * 997.0 * i / SR);
                if (m.process (v, stereo ? v : 0.0f))
                    blocks.push_back (m.lastBlockEnergy());
            }
            const float want = stereo ? -23.0f : -26.01f;
            const float integ = LoudnessMeter::integrated (blocks);
            check (std::abs (integ - want) < 0.1f, std::string (stereo ? "estéreo" : "un canal") + ": " + std::to_string (integ)
                                                       + " LUFS (esperado " + std::to_string (want) + ")");
            check (std::abs (m.momentary() - want) < 0.1f && std::abs (m.shortTerm() - want) < 0.1f, "momentáneo y corto plazo");
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("3. Analizador: ruido rosa plano por tercio de octava\n");
    {
        const auto x = pinkNoise (6.0, 0.5f);
        SpectrumAnalyzer an;
        an.prepare (SR);
        std::array<double, kNumBands> sum {};
        int frames = 0;
        for (size_t pos = 0; pos + 512 <= x.size(); pos += 512)
            if (an.push (x.data() + pos, x.data() + pos, 512))
            {
                for (int b = 0; b < kNumBands; ++b)
                    sum[(size_t) b] += an.bandPower()[(size_t) b];
                ++frames;
            }
        float lo = 1e9f, hi = -1e9f;
        for (int b = 4; b < 29; ++b)        // 50 Hz .. 12.5 kHz
        {
            const float db = toDb ((float) (sum[(size_t) b] / frames));
            lo = std::min (lo, db);
            hi = std::max (hi, db);
        }
        check (hi - lo < 2.5f, "variación entre bandas " + std::to_string (hi - lo) + " dB");
    }

    //--------------------------------------------------------------------------
    std::printf ("4. Reconocimiento del instrumento\n");
    {
        struct Case { const char* name; Buf l, r; Instrument want; };
        auto stereoPad = [] ()
        {
            Buf l = saw (10.0, { 220.0, 261.6, 329.6 }, 10.0, 30, 1200.0, 0.15f);
            Buf l2 = saw (10.0, { 222.0, 263.0, 331.0 }, 10.0, 30, 1200.0, 0.15f);
            Buf r = saw (10.0, { 218.5, 260.0, 328.0 }, 10.0, 30, 1200.0, 0.15f);
            Buf r2 = saw (10.0, { 164.8, 196.0, 246.9 }, 10.0, 30, 1200.0, 0.15f);
            for (size_t i = 0; i < l.size(); ++i)
            {
                l[i] += l2[i];
                r[i] += r2[i];
            }
            return std::pair<Buf, Buf> (l, r);
        };
        const auto pad = stereoPad();
        std::vector<Case> cases;
        auto k = kick (10.0);  cases.push_back ({ "Kick", k, k, Instrument::Kick });
        auto s = sub (10.0);   cases.push_back ({ "Sub", s, s, Instrument::Sub });
        auto h = hats (10.0);  cases.push_back ({ "Hats", h, h, Instrument::Hats });
        auto sn = snare (10.0); cases.push_back ({ "Snare", sn, sn, Instrument::Snare });
        auto ld = saw (10.0, { 440.0, 523.3, 659.3, 587.3 }, 0.5, 40, 4000.0, 0.3f);
        cases.push_back ({ "Lead", ld, ld, Instrument::Lead });
        auto mb = saw (10.0, { 110.0, 98.0, 123.5 }, 0.75, 60, 600.0, 0.4f);
        cases.push_back ({ "Mid Bass", mb, mb, Instrument::MidBass });
        cases.push_back ({ "Pad", pad.first, pad.second, Instrument::Pad });

        for (auto& c : cases)
        {
            ListenCollector col;
            const auto r = listenTo (c.l, c.r, col);
            const auto det = detectInstrument (r.features);
            const auto& f = r.features;
            std::printf ("      %-9s sub %.2f low %.2f lm %.2f mid %.2f hi %.2f  c %5.0f Hz  flat %.2f  ons %.1f  dec %4.1f  duty %.2f  w %.2f\n",
                         c.name, f.fracSub, f.fracLow, f.fracLowMid, f.fracMid, f.fracHigh, f.centroidHz, f.flatness, f.onsetRate,
                         f.decayDb, f.duty, f.width);
            check (det.instrument == c.want, std::string (c.name) + " -> " + instrumentName ((int) det.instrument)
                                                 + " (confianza " + std::to_string ((int) (det.confidence * 100)) + "%)");
        }
    }

    //--------------------------------------------------------------------------
    std::printf ("5. Recomendaciones: corrige una joroba y una resonancia\n");
    {
        // Ruido rosa con +7 dB en 400 Hz (ancho) y una resonancia de +14 dB en 3.2 kHz (angosta)
        auto x = pinkNoise (10.0, 0.4f, 3);
        Biquad bump, res;
        bump.set (Biquad::Type::Peak, SR, 400.0, 1.2, 7.0);
        res.set (Biquad::Type::Peak, SR, 3200.0, 12.0, 14.0);
        for (auto& v : x)
            v = res.process (bump.process (v));

        ListenCollector col;
        const auto r = listenMono (x, col);
        const auto sug = suggestSettings (r, Instrument::Other);
        for (const auto& n : sug.notes)
            std::printf ("      - %s\n", n.c_str());

        bool resonanceFound = false;
        for (int b = 4; b <= 5; ++b)
            if (std::abs (std::log2 (sug.settings.eq[(size_t) b].freq / 3200.0f)) < 0.1f && sug.settings.eq[(size_t) b].gainDb < -3.0f)
                resonanceFound = true;
        check (resonanceFound, "detecta la resonancia en 3.2 kHz");

        // Pista con forma de voz pero mucho barro en 300 Hz
        auto v = pinkNoise (10.0, 0.4f, 4);
        Biquad hp, mud, pres;
        hp.set (Biquad::Type::HighPass, SR, 150.0, 0.7);
        mud.set (Biquad::Type::Peak, SR, 320.0, 1.0, 9.0);
        pres.set (Biquad::Type::Peak, SR, 3000.0, 0.8, 2.0);
        for (auto& s : v)
            s = pres.process (mud.process (hp.process (s)));
        ListenCollector col2;
        const auto r2 = listenMono (v, col2);
        const auto sug2 = suggestSettings (r2, Instrument::Vocal);
        double at320 = TrackChain::responseDb (sug2.settings, 320.0, SR);
        check (at320 < -2.0, "voz con barro: corta en 320 Hz (" + std::to_string (at320) + " dB)");
        check (sug2.settings.hpfOn && sug2.settings.hpfFreq >= 70.0f && sug2.settings.hpfFreq <= 150.0f,
               "voz: pasa altos entre 70 y 150 Hz (" + std::to_string (sug2.settings.hpfFreq) + ")");
    }

    //--------------------------------------------------------------------------
    std::printf ("6. Compresor según lo escuchado\n");
    {
        auto x = snare (10.0);
        ListenCollector col;
        const auto r = listenMono (x, col);
        const auto sug = suggestSettings (r, Instrument::Snare);
        TrackChain chain;
        chain.prepare (SR);
        chain.setSettings (sug.settings);
        Buf l = x, rr = x;
        float maxGr = 0.0f;
        std::array<UnmaskInput, kUnmaskSlots> none {};
        for (size_t pos = 0; pos + 512 <= l.size(); pos += 512)
        {
            chain.process (l.data() + pos, rr.data() + pos, 512, none);
            maxGr = std::max (maxGr, chain.getGainReductionDb());
        }
        check (sug.settings.compOn && maxGr > 2.0f && maxGr < 9.0f,
               "reducción en los golpes " + std::to_string (maxGr) + " dB (objetivo ~4)");
    }

    //--------------------------------------------------------------------------
    std::printf ("7. Banda dinámica (sidechain por frecuencia)\n");
    {
        TrackChain chain;
        chain.prepare (SR);
        ChainSettings s;
        chain.setSettings (s);
        std::array<UnmaskInput, kUnmaskSlots> u {};
        u[0].on = true;
        u[0].freq = 60.0f;
        u[0].q = 1.0f;
        u[0].depthDb = 6.0f;
        Buf l (512, 0.1f), r (512, 0.1f);

        u[0].keyRefDb = -6.0f;
        u[0].keyDb = -6.0f;            // la otra pista suena fuerte
        for (int i = 0; i < 40; ++i)
            chain.process (l.data(), r.data(), 512, u);
        const float on = chain.getUnmaskDb (0);
        u[0].keyDb = -60.0f;           // se calla
        for (int i = 0; i < 80; ++i)
            chain.process (l.data(), r.data(), 512, u);
        const float off = chain.getUnmaskDb (0);
        check (std::abs (on + 6.0f) < 0.5f, "baja 6 dB cuando suena la otra pista (" + std::to_string (on) + ")");
        check (off > -0.5f, "vuelve a 0 cuando se calla (" + std::to_string (off) + ")");
    }

    //--------------------------------------------------------------------------
    std::printf ("8. Limitador del máster\n");
    {
        TrackChain chain;
        chain.prepare (SR);
        ChainSettings s;
        s.masterMode = true;
        s.limiterOn = true;
        s.limiterDriveDb = 12.0f;
        s.ceilingDb = -1.0f;
        chain.setSettings (s);
        auto x = pinkNoise (4.0, 0.8f, 8);
        Buf l = x, r = x;
        std::array<UnmaskInput, kUnmaskSlots> none {};
        for (size_t pos = 0; pos + 256 <= l.size(); pos += 256)
            chain.process (l.data() + pos, r.data() + pos, 256, none);
        float peak = 0.0f;
        for (float v : l) peak = std::max (peak, std::abs (v));
        check (20.0f * std::log10 (peak) <= -0.99f, "nunca pasa el techo de -1 dB (" + std::to_string (20.0f * std::log10 (peak)) + ")");
        check (chain.getLatencySamples() == (int) std::lround (0.0015 * SR), "latencia fija de 1.5 ms");

        // Sin limitador pero en modo máster: misma latencia, sin cambiar el sonido
        s.limiterOn = false;
        chain.setSettings (s);
        chain.reset();
        Buf imp (2048, 0.0f), imp2 (2048, 0.0f);
        imp[0] = 0.5f;
        imp2[0] = 0.5f;
        chain.process (imp.data(), imp2.data(), 2048, none);
        check (std::abs (imp[(size_t) chain.getLatencySamples()] - 0.5f) < 1e-4f, "con el limitador apagado solo retrasa");
    }

    //--------------------------------------------------------------------------
    std::printf ("9. Choques entre pistas y niveles\n");
    {
        // Tres pistas medidas como lo haría el HUB (una toma cada 50 ms ~ 2400 muestras)
        const double secs = 12.0;
        const auto K = kick (secs), S = sub (secs), H = hats (secs);
        std::vector<TrackCapture> tracks (3);
        tracks[0].name = "Kick"; tracks[0].instrument = Instrument::Kick;
        tracks[1].name = "Sub";  tracks[1].instrument = Instrument::Sub;
        tracks[2].name = "Hats"; tracks[2].instrument = Instrument::Hats;
        MixCapture mix;

        std::array<SpectrumAnalyzer, 4> an;
        std::array<LoudnessMeter, 4> lm;
        for (int i = 0; i < 4; ++i) { an[(size_t) i].prepare (SR); lm[(size_t) i].prepare (SR); }
        const Buf* src[3] = { &K, &S, &H };
        Buf m (K.size());
        for (size_t i = 0; i < m.size(); ++i)
            m[i] = K[i] + S[i] + H[i] * 0.2f;
        Buf hScaled = H;
        for (auto& v : hScaled) v *= 0.2f;
        src[2] = &hScaled;

        for (size_t pos = 0; pos + 2400 <= m.size(); pos += 2400)
        {
            for (int t = 0; t < 3; ++t)
            {
                an[(size_t) t].push (src[t]->data() + pos, src[t]->data() + pos, 2400);
                for (int i = 0; i < 2400; ++i)
                    lm[(size_t) t].process ((*src[t])[pos + (size_t) i], (*src[t])[pos + (size_t) i]);
                tracks[(size_t) t].bands.push_back (an[(size_t) t].bandPower());
                tracks[(size_t) t].loudness.push_back (lm[(size_t) t].momentary());
            }
            an[3].push (m.data() + pos, m.data() + pos, 2400);
            for (int i = 0; i < 2400; ++i)
                lm[3].process (m[pos + (size_t) i], m[pos + (size_t) i]);
            mix.bands.push_back (an[3].bandPower());
            mix.loudness.push_back (lm[3].momentary());
        }

        const auto conflicts = findConflicts (tracks, mix);
        bool kickSub = false, withHats = false;
        for (const auto& c : conflicts)
        {
            std::printf ("      %s vs %s  %.0f-%.0f Hz  score %.2f  cede: %s\n", tracks[(size_t) c.a].name.c_str(),
                         tracks[(size_t) c.b].name.c_str(), c.loHz, c.hiHz, c.score, tracks[(size_t) c.yielder].name.c_str());
            if (((c.a == 0 && c.b == 1) || (c.a == 1 && c.b == 0)) && c.centreHz > 35.0f && c.centreHz < 90.0f && c.yielder == 1)
                kickSub = true;
            if (c.a == 2 || c.b == 2)
                withHats = true;
        }
        check (kickSub, "Kick vs Sub en los graves, el Sub cede");
        check (! withHats, "los Hats no chocan con nadie");

        const auto profile = makeProfile (0, 1);     // Dubstep > Colour Bass
        const auto levels = adviseLevels (tracks, mix, profile);
        for (const auto& a : levels)
            std::printf ("      %-5s relativo %+.1f dB, objetivo %+.1f -> %+.1f\n", tracks[(size_t) a.track].name.c_str(),
                         a.relative, a.target, a.delta);
        check (levels[2].active && levels[2].relative < -10.0f, "los hats se miden bajos en la mezcla");
        check (levels[0].active && levels[1].active, "kick y sub medidos");
    }

    //--------------------------------------------------------------------------
    std::printf ("10. Reconocimiento del estilo de la mezcla\n");
    {
        int hits = 0, total = 0;
        for (int g = 0; g < numGenres(); ++g)
        {
            const double bpms[] = { 140.0, 174.0, 124.0, 145.0, 150.0, 110.0 };
            for (int st = 0; st < numStyles (g); ++st)
            {
                auto curve = makeProfile (g, st).tonal;
                std::mt19937 rng ((unsigned) (g * 10 + st));
                std::normal_distribution<float> n (0.0f, 0.5f);
                for (auto& v : curve) v += n (rng) - 20.0f;
                const auto matches = detectStyle (curve, bpms[g]);
                ++total;
                if (matches[0].genre == g)
                    ++hits;
            }
        }
        check (hits >= total * 3 / 4, "género correcto en " + std::to_string (hits) + " de " + std::to_string (total));
        std::printf ("      perfiles: %d géneros, ", numGenres());
        int styles = 0;
        for (int g = 0; g < numGenres(); ++g) styles += numStyles (g);
        std::printf ("%d estilos\n", styles);
        check (styles == 36, "36 estilos");
    }

    //--------------------------------------------------------------------------
    std::printf ("11. Asistente del máster\n");
    {
        // Una mezcla con la forma del estilo pero opaca (-6 dB sobre 4 kHz)
        const auto profile = makeProfile (2, 0);       // House > General (-7.5 LUFS)
        ListenResult fake;
        fake.valid = true;
        for (int b = 0; b < kNumBands; ++b)
            fake.bandDb[(size_t) b] = profile.tonal[(size_t) b] - 25.0f - (bandCentres()[(size_t) b] > 4000.0f ? 6.0f : 0.0f);
        fake.integratedLufs = -16.0f;
        for (int i = 0; i < 500; ++i)
            fake.detector.push_back (-14.0f + 4.0f * (float) std::sin (i * 0.3));
        const auto m = suggestMaster (fake, profile.tonal, profile.loudness, 0.2f, 0.0f);
        for (const auto& n : m.notes)
            std::printf ("      - %s\n", n.c_str());
        const double at10k = TrackChain::responseDb (m.settings, 10000.0, SR);
        check (at10k > 1.5 && at10k < 5.0, "mezcla opaca: sube los agudos (" + std::to_string (at10k) + " dB, la mitad del camino)");
        check (std::abs (TrackChain::responseDb (m.settings, 1000.0, SR)) < 1.0, "los medios casi no se tocan");
        check (m.settings.limiterOn && m.settings.limiterDriveDb > 3.0f, "empuja el limitador hacia el objetivo");

        // Con ruido real: el limitador corrige su empuje mientras suena hasta llegar al loudness
        auto x = pinkNoise (6.0, 0.25f, 12);
        auto settings = m.settings;
        settings.limiterDriveDb = 6.0f;
        float out = -99.0f, peak = 0.0f;
        for (int pass = 0; pass < 4; ++pass)
        {
            TrackChain chain;
            chain.prepare (SR);
            chain.setSettings (settings);
            Buf l = x, rr = x;
            std::array<UnmaskInput, kUnmaskSlots> none {};
            LoudnessMeter lm;
            lm.prepare (SR);
            std::vector<double> blocks;
            peak = 0.0f;
            for (size_t pos = 0; pos + 512 <= l.size(); pos += 512)
            {
                chain.process (l.data() + pos, rr.data() + pos, 512, none);
                for (int i = 0; i < 512; ++i)
                {
                    peak = std::max (peak, std::abs (l[pos + (size_t) i]));
                    if (lm.process (l[pos + (size_t) i], rr[pos + (size_t) i]))
                        blocks.push_back (lm.lastBlockEnergy());
                }
            }
            out = LoudnessMeter::integrated (blocks);
            settings.limiterDriveDb = refineLimiterDrive (settings.limiterDriveDb, out, profile.loudness);
        }
        std::printf ("      loudness final %.1f LUFS (objetivo %.1f), pico %.2f dB\n", out, profile.loudness, 20 * std::log10 (peak));
        check (std::abs (out - profile.loudness) < 1.0f, "loudness a menos de 1 dB del objetivo");
        check (20.0f * std::log10 (peak) <= -0.99f, "pico bajo el techo");
    }

    //--------------------------------------------------------------------------
    std::printf ("12. Registro entre instancias\n");
    {
        auto& reg = Registry::instance();
        auto* a = reg.claim (111);
        auto* b = reg.claim (222);
        check (a != nullptr && b != nullptr && a != b, "dos instancias, dos lugares");
        check (reg.claim (111) == a && reg.find (222) == b, "se reencuentran por su id");
        a->lastSeen.store (1000.0);
        b->lastSeen.store (1000.0);
        check (reg.liveSlots (111, 1500.0).size() == 1, "el HUB ve a las demás (no a sí mismo)");
        check (reg.liveSlots (0, 5000.0).empty(), "las que no responden se descartan");
        reg.release (a);
        check (reg.find (111) == nullptr, "al cerrar se libera");
        reg.release (b);
    }

    //--------------------------------------------------------------------------
    std::printf ("13. Estabilidad con ajustes extremos\n");
    {
        std::mt19937 g (21);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        bool ok = true;
        for (int trial = 0; trial < 60; ++trial)
        {
            TrackChain chain;
            const double sr = trial % 2 ? 44100.0 : 96000.0;
            chain.prepare (sr);
            ChainSettings s;
            s.hpfOn = u (g) > 0.5f;
            s.hpfFreq = 20.0f + u (g) * 800.0f;
            for (auto& e : s.eq)
                e = { 20.0f + u (g) * 19000.0f, (u (g) - 0.5f) * 30.0f, 0.1f + u (g) * 15.0f };
            s.amount = u (g) * 1.5f;
            s.compOn = u (g) > 0.3f;
            s.threshold = -60.0f + u (g) * 60.0f;
            s.ratio = 1.0f + u (g) * 19.0f;
            s.attackMs = u (g) * 100.0f;
            s.releaseMs = u (g) * 1000.0f;
            s.makeupDb = u (g) * 20.0f;
            s.warmth = u (g);
            s.masterMode = u (g) > 0.5f;
            s.widthOn = u (g) > 0.5f;
            s.monoBelowHz = 20.0f + u (g) * 400.0f;
            s.widthPct = u (g) * 200.0f;
            s.limiterOn = u (g) > 0.5f;
            s.limiterDriveDb = u (g) * 20.0f;
            s.ceilingDb = -12.0f + u (g) * 12.0f;
            s.bypass = u (g) > 0.9f;
            chain.setSettings (s);
            std::array<UnmaskInput, kUnmaskSlots> un {};
            un[0] = { true, 20.0f + u (g) * 10000.0f, 0.3f + u (g) * 8.0f, u (g) * 24.0f, -10.0f, -5.0f };
            auto x = pinkNoise (0.5, 2.0f * u (g), (unsigned) trial);
            Buf l = x, r = x;
            for (size_t pos = 0; pos + 333 <= l.size(); pos += 333)
                chain.process (l.data() + pos, r.data() + pos, 333, un);
            for (float v : l)
                if (! std::isfinite (v) || std::abs (v) > 100.0f)
                    ok = false;
        }
        check (ok, "sin NaN ni valores absurdos");
    }

    //--------------------------------------------------------------------------
    std::printf ("14. Tema de referencia\n");
    {
        const auto l = pinkNoise (30.0, 0.3f, 31), r = pinkNoise (30.0, 0.3f, 32);
        const auto ref = analyseReference (l.data(), r.data(), l.size(), SR);
        float lo = 1e9f, hi = -1e9f;
        for (int b = 4; b < 29; ++b)
        {
            lo = std::min (lo, ref.bandDb[(size_t) b]);
            hi = std::max (hi, ref.bandDb[(size_t) b]);
        }
        check (ref.valid && hi - lo < 2.5f, "espectro plano del ruido rosa (" + std::to_string (hi - lo) + " dB)");
        check (ref.width > 0.9f && ref.width < 1.1f, "canales independientes: ancho ~1 (" + std::to_string (ref.width) + ")");
        check (ref.integratedLufs < -10.0f && ref.integratedLufs > -40.0f, "loudness medido (" + std::to_string (ref.integratedLufs) + " LUFS)");
    }

    std::printf ("\nCalidad: el compresor y el limitador no deforman los graves\n");
    {
        auto bassDist = [] (ChainSettings s)
        {
            TrackChain c; c.prepare (SR); c.setSettings (s);
            std::array<UnmaskInput, kUnmaskSlots> none {};
            const int n = (int) (SR * 3);
            std::vector<float> l ((size_t) n), r ((size_t) n);
            for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = (float) (0.6 * std::sin (2 * M_PI * 40 * i / SR));
            for (int pos = 0; pos < n; pos += 256) c.process (l.data() + pos, r.data() + pos, std::min (256, n - pos), none);
            auto g = [&] (double f)
            {
                double re = 0, im = 0; const int from = (int) (SR * 1.5);
                for (int i = from; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2 * M_PI * (i - from) / (n - from - 1)); re += l[(size_t) i] * w * std::cos (2 * M_PI * f * i / SR); im += l[(size_t) i] * w * std::sin (2 * M_PI * f * i / SR); }
                return std::sqrt (re * re + im * im);
            };
            double h = 0; for (int k = 2; k <= 10; ++k) { const double v = g (40.0 * k); h += v * v; }
            return 20.0 * std::log10 (std::sqrt (h) / g (40.0) + 1e-20);
        };
        ChainSettings comp; comp.compOn = true; comp.threshold = -30; comp.ratio = 4; comp.attackMs = 1; comp.releaseMs = 30;
        const double dc = bassDist (comp);
        check (dc < -80.0, "compresor rapido en un bajo de 40 Hz: distorsion " + std::to_string (dc) + " dB");
        ChainSettings lim; lim.masterMode = true; lim.limiterOn = true; lim.limiterDriveDb = 6; lim.ceilingDb = -1;
        const double dl = bassDist (lim);
        check (dl < -80.0, "limitador +6 dB en un bajo de 40 Hz: distorsion " + std::to_string (dl) + " dB");
    }

    std::printf ("\n%s (%d fallas)\n", failures == 0 ? "TODO OK" : "HAY FALLAS", failures);
    return failures == 0 ? 0 : 1;
}
