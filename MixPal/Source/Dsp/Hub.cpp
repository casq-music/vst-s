#include "Hub.h"
#include "Loudness.h"
#include "Spectrum.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mixpal
{

namespace
{
    std::string fmt (const char* f, double a, double b = 0.0, double c = 0.0)
    {
        char buf[200];
        std::snprintf (buf, sizeof (buf), f, a, b, c);
        return buf;
    }
}

//==============================================================================
std::vector<Conflict> findConflicts (const std::vector<TrackCapture>& tracks, const MixCapture& mix)
{
    std::vector<Conflict> out;
    const size_t frames = mix.bands.size();
    if (frames < 10 || tracks.size() < 2)
        return out;

    // Nivel de referencia de cada banda de la mezcla (para saber qué momentos importan)
    std::array<float, kNumBands> mixMax {};
    for (const auto& f : mix.bands)
        for (int b = 0; b < kNumBands; ++b)
            mixMax[(size_t) b] = std::max (mixMax[(size_t) b], f[(size_t) b]);

    for (size_t i = 0; i < tracks.size(); ++i)
    {
        for (size_t j = i + 1; j < tracks.size(); ++j)
        {
            const auto& A = tracks[i];
            const auto& B = tracks[j];
            const size_t n = std::min ({ frames, A.bands.size(), B.bands.size() });
            if (n < 10)
                continue;

            // Bandas importantes dentro de cada sonido (a menos de 20 dB de su banda más fuerte)
            std::array<float, kNumBands> avgA {}, avgB {};
            for (size_t t = 0; t < n; ++t)
                for (int bb = 0; bb < kNumBands; ++bb)
                {
                    avgA[(size_t) bb] += A.bands[t][(size_t) bb];
                    avgB[(size_t) bb] += B.bands[t][(size_t) bb];
                }
            const float peakA = *std::max_element (avgA.begin(), avgA.end());
            const float peakB = *std::max_element (avgB.begin(), avgB.end());

            // Puntaje por banda: cuando suena la que menos aparece, ¿está la otra también?
            // (ambas son una parte importante de la mezcla en esa banda al mismo tiempo)
            std::array<float, kNumBands> score {};
            for (int b = 3; b < kNumBands - 1; ++b)       // 40 Hz .. 16 kHz
            {
                if (avgA[(size_t) b] < peakA * 0.01f || avgB[(size_t) b] < peakB * 0.01f)
                    continue;
                int countA = 0, countB = 0, both = 0;
                for (size_t t = 0; t < n; ++t)
                {
                    const float m = mix.bands[t][(size_t) b];
                    if (m < mixMax[(size_t) b] * 0.003f || m <= 0.0f)        // más de 25 dB bajo el máximo: no importa
                        continue;
                    const bool sa = A.bands[t][(size_t) b] / m > 0.15f;
                    const bool sb = B.bands[t][(size_t) b] / m > 0.15f;
                    countA += sa ? 1 : 0;
                    countB += sb ? 1 : 0;
                    both += (sa && sb) ? 1 : 0;
                }
                const int rarer = std::min (countA, countB);
                if (rarer >= std::max<int> (3, (int) (n / 20)))
                    score[(size_t) b] = (float) both / (float) rarer;
            }

            // Zonas contiguas con puntaje alto
            int b = 0;
            std::vector<Conflict> pairConflicts;
            while (b < kNumBands)
            {
                if (score[(size_t) b] < 0.4f)
                {
                    ++b;
                    continue;
                }
                int e = b;
                float sum = 0.0f;
                while (e < kNumBands && score[(size_t) e] >= 0.4f)
                    sum += score[(size_t) e++];

                Conflict c;
                c.a = (int) i;
                c.b = (int) j;
                c.loHz = bandLow (b);
                c.hiHz = bandHigh (e - 1);
                c.centreHz = std::sqrt (c.loHz * c.hiHz);
                c.score = sum / (float) (e - b) * std::min (1.0f, 0.5f + 0.17f * (float) (e - b));

                // ¿Quién cede? El que no está en su zona principal; si empatan, el de menor prioridad
                const bool homeA = inHomeRange (A.instrument, c.centreHz);
                const bool homeB = inHomeRange (B.instrument, c.centreHz);
                bool aWins;
                if (homeA != homeB)
                    aWins = homeA;
                else
                    aWins = priority (A.instrument) >= priority (B.instrument);
                c.winner = aWins ? c.a : c.b;
                c.yielder = aWins ? c.b : c.a;
                pairConflicts.push_back (c);
                b = e;
            }

            std::sort (pairConflicts.begin(), pairConflicts.end(), [] (auto& x, auto& y) { return x.score > y.score; });
            for (size_t k = 0; k < std::min<size_t> (2, pairConflicts.size()); ++k)
                out.push_back (pairConflicts[k]);
        }
    }

    std::sort (out.begin(), out.end(), [] (auto& x, auto& y) { return x.score > y.score; });
    if (out.size() > 12)
        out.resize (12);
    return out;
}

//==============================================================================
std::vector<LevelAdvice> adviseLevels (const std::vector<TrackCapture>& tracks, const MixCapture& mix, const Profile& profile)
{
    std::vector<LevelAdvice> out;
    for (size_t i = 0; i < tracks.size(); ++i)
    {
        const auto& t = tracks[i];
        LevelAdvice a;
        a.track = (int) i;
        a.target = profile.relLevel[(size_t) t.instrument];

        double trackSum = 0.0, mixSum = 0.0;
        int count = 0;
        const size_t n = std::min (t.loudness.size(), mix.loudness.size());
        for (size_t k = 0; k < n; ++k)
        {
            const float tl = t.loudness[k], ml = mix.loudness[k];
            if (tl < -60.0f || ml < -60.0f || tl < ml - 35.0f)
                continue;          // la pista no está sonando en este momento
            trackSum += std::pow (10.0, tl / 10.0);
            mixSum += std::pow (10.0, ml / 10.0);
            ++count;
        }

        if (count >= 10 && mixSum > 0.0)
        {
            a.active = true;
            a.relative = (float) (10.0 * std::log10 (trackSum / mixSum));
            a.delta = std::clamp (a.target - a.relative, -12.0f, 12.0f);
            if (std::abs (a.delta) < 1.0f)
                a.delta = 0.0f;
        }
        out.push_back (a);
    }
    return out;
}

//==============================================================================
std::vector<TonalAdvice> adviseTonal (const std::array<float, kNumBands>& mixDb, const std::array<float, kNumBands>& targetDb)
{
    struct Region { const char* name; float lo, hi; };
    static const Region regions[] = {
        { "Sub",        20.0f,    60.0f },
        { "Low end",    60.0f,    250.0f },
        { "Low-mids",   250.0f,   500.0f },
        { "Mids",       500.0f,   2000.0f },
        { "Presence",   2000.0f,  6000.0f },
        { "Brilliance", 6000.0f,  10000.0f },
        { "Air",        10000.0f, 16000.0f },
    };

    const auto t = alignTo (mixDb, targetDb);
    std::vector<TonalAdvice> out;
    for (const auto& r : regions)
    {
        double sum = 0.0;
        int n = 0;
        for (int b = 0; b < kNumBands; ++b)
        {
            const float hz = bandCentres()[(size_t) b];
            if (hz >= r.lo && hz <= r.hi)
            {
                sum += mixDb[(size_t) b] - t[(size_t) b];
                ++n;
            }
        }
        out.push_back ({ r.name, r.lo, r.hi, n > 0 ? (float) (sum / n) : 0.0f });
    }
    return out;
}

//==============================================================================
MasterSuggestion suggestMaster (const ListenResult& mix, const std::array<float, kNumBands>& targetDb,
                                float targetLufs, float mixWidth, float referenceWidth)
{
    MasterSuggestion out;
    auto& s = out.settings;
    s.masterMode = true;
    s.hpfOn = true;
    s.hpfFreq = 20.0f;

    // ---- EQ tonal: la mitad del camino hacia el objetivo (correcciones amplias y suaves)
    const auto t = alignTo (mix.bandDb, targetDb);
    std::array<float, kNumBands> d {};
    const float maxM = *std::max_element (mix.bandDb.begin(), mix.bandDb.end());
    for (int b = 0; b < kNumBands; ++b)
    {
        const float hz = bandCentres()[(size_t) b];
        if (hz < 30.0f || hz > 16000.0f || mix.bandDb[(size_t) b] < maxM - 45.0f)
            continue;
        d[(size_t) b] = std::clamp ((t[(size_t) b] - mix.bandDb[(size_t) b]) * 0.5f, -4.0f, 4.0f);
    }
    auto sm = d;
    for (int b = 1; b + 1 < kNumBands; ++b)
        sm[(size_t) b] = (d[(size_t) b - 1] + 2.0f * d[(size_t) b] + d[(size_t) b + 1]) * 0.25f;
    fitEqToDifference (sm, s, 3);
    for (int b : { 0, 1, 2, 3, 6 })
    {
        const auto& e = s.eq[(size_t) b];
        if (std::abs (e.gainDb) >= 0.1f)
            out.notes.push_back (std::string ("Tonal EQ: ")
                                 + (b == 0 ? "Low shelf " : b == 6 ? "High shelf " : (e.gainDb < 0 ? "Cut " : "Boost "))
                                 + (e.freq >= 1000.0f ? fmt ("%.1f kHz", e.freq / 1000.0f) : fmt ("%.0f Hz", e.freq))
                                 + fmt (" %+.1f dB", e.gainDb));
    }

    // ---- Compresión de pegamento (~1.5 dB)
    s.compOn = true;
    s.ratio = 2.0f;
    s.attackMs = 30.0f;
    s.releaseMs = 150.0f;
    if (! mix.detector.empty())
    {
        const float eqShift = predictedEqLevelChange (mix, s);
        std::vector<float> loud;
        const float peak = *std::max_element (mix.detector.begin(), mix.detector.end());
        for (float v : mix.detector)
            if (v > peak - 30.0f)
                loud.push_back (v + eqShift);
        std::sort (loud.begin(), loud.end());
        const float l90 = loud[(size_t) ((loud.size() - 1) * 9 / 10)];
        s.threshold = std::clamp (l90 - 1.5f * 2.0f, -40.0f, -1.0f);
        s.makeupDb = 0.5f;
    }
    out.notes.push_back (fmt ("Glue compressor 2:1, 30 ms / 150 ms, threshold %.1f dB (~1.5 dB)", s.threshold));

    // ---- Graves en mono y ancho
    s.widthOn = true;
    s.monoBelowHz = 120.0f;
    s.widthPct = 100.0f;
    if (referenceWidth > 0.0f && mixWidth > 0.0f)
    {
        const float ratio = referenceWidth / mixWidth;
        if (ratio > 1.15f)
            s.widthPct = std::min (130.0f, 100.0f * ratio);
        else if (ratio < 0.85f)
            s.widthPct = std::max (80.0f, 100.0f * ratio);
    }
    out.notes.push_back (fmt ("Bass in mono below %.0f Hz, stereo width %.0f%%", s.monoBelowHz, s.widthPct));

    // ---- Limitador hasta el loudness del estilo / referencia
    s.limiterOn = true;
    s.ceilingDb = -1.0f;
    const float eqShift = predictedEqLevelChange (mix, s);
    const float current = mix.integratedLufs + eqShift + s.makeupDb;
    s.limiterDriveDb = std::clamp (targetLufs - current, 0.0f, 15.0f);
    out.notes.push_back (fmt ("Limiter: +%.1f dB into a -1.0 dB ceiling, aiming for %.1f LUFS", s.limiterDriveDb, targetLufs));

    s.amount = 1.0f;
    return out;
}

//==============================================================================
ReferenceAnalysis analyseReference (const float* left, const float* right, size_t numSamples, double sampleRate)
{
    ReferenceAnalysis out;
    if (numSamples < (size_t) (sampleRate * 2.0))
        return out;

    SpectrumAnalyzer an;
    an.prepare (sampleRate);
    LoudnessMeter lm;
    lm.prepare (sampleRate);
    std::vector<std::array<float, kNumBands>> frames;
    std::vector<double> blocks;
    double mid = 0.0, side = 0.0;

    const size_t block = 1024;
    for (size_t pos = 0; pos + block <= numSamples; pos += block)
    {
        if (an.push (left + pos, right + pos, (int) block))
            frames.push_back (an.bandPower());
        for (size_t i = 0; i < block; ++i)
        {
            const float l = left[pos + i], r = right[pos + i];
            if (lm.process (l, r))
                blocks.push_back (lm.lastBlockEnergy());
            mid += 0.25 * (double) (l + r) * (l + r);
            side += 0.25 * (double) (l - r) * (l - r);
        }
    }
    if (frames.empty())
        return out;

    // Solo las partes con sonido (a menos de 20 dB del cuadro más fuerte): intro y silencios no cuentan
    float maxTotal = 0.0f;
    std::vector<float> totals;
    for (const auto& f : frames)
    {
        float t = 0.0f;
        for (float p : f) t += p;
        totals.push_back (t);
        maxTotal = std::max (maxTotal, t);
    }
    std::array<double, kNumBands> sum {};
    int used = 0;
    for (size_t k = 0; k < frames.size(); ++k)
        if (totals[k] > maxTotal * 0.01f)
        {
            for (int b = 0; b < kNumBands; ++b)
                sum[(size_t) b] += frames[k][(size_t) b];
            ++used;
        }
    for (int b = 0; b < kNumBands; ++b)
        out.bandDb[(size_t) b] = toDb ((float) (sum[(size_t) b] / std::max (1, used)));

    out.integratedLufs = LoudnessMeter::integrated (blocks);
    out.width = mid > 0.0 ? (float) std::sqrt (side / mid) : 0.0f;
    out.valid = true;
    return out;
}

} // namespace mixpal
