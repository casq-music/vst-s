#include "Assistant.h"
#include "Loudness.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace mixpal
{

//==============================================================================
// ListenCollector
void ListenCollector::prepare (double sr, int bins)
{
    sampleRate = sr;
    numBins = bins;
    frames.assign ((size_t) kMaxFrames, {});
    binSum.assign ((size_t) bins, 0.0);
    detectorDb.assign ((size_t) kMaxDetector, -120.0f);
    blocks.assign ((size_t) kMaxBlocks, 0.0);
    detectorLen = std::max (1, (int) std::lround (0.01 * sr));
    active.store (false);
    done.store (false);
}

void ListenCollector::start (float targetSeconds) noexcept
{
    target = targetSeconds;
    frameCount = 0;
    binFrames = 0;
    std::fill (binSum.begin(), binSum.end(), 0.0);
    detectorCount = 0;
    blockCount = 0;
    midSum = sideSum = 0.0;
    samplePeak = 0.0f;
    detectorPos = 0;
    detectorPeak = 0.0f;
    activeSeconds.store (0.0f);
    done.store (false);
    active.store (true);
}

void ListenCollector::addFrame (const std::array<float, kNumBands>& bands, const std::vector<float>& bins) noexcept
{
    if (! active.load (std::memory_order_relaxed) || frameCount >= kMaxFrames)
        return;

    float total = 0.0f;
    for (float p : bands)
        total += p;
    frames[(size_t) frameCount++] = bands;

    if (toDb (total) > -70.0f)
    {
        const int n = std::min ((int) bins.size(), numBins);
        for (int j = 0; j < n; ++j)
            binSum[(size_t) j] += bins[(size_t) j];
        ++binFrames;
    }
}

void ListenCollector::addSamples (const float* left, const float* right, int numSamples) noexcept
{
    if (! active.load (std::memory_order_relaxed))
        return;

    float secondsWithSound = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float l = left[i], r = right[i];
        const float m = 0.5f * (l + r), s = 0.5f * (l - r);
        midSum += (double) m * m;
        sideSum += (double) s * s;
        const float a = std::max (std::abs (l), std::abs (r));
        samplePeak = std::max (samplePeak, a);
        detectorPeak = std::max (detectorPeak, a);

        if (++detectorPos >= detectorLen)
        {
            const float db = 20.0f * std::log10 (std::max (detectorPeak, 1e-7f));
            if (detectorCount < kMaxDetector)
                detectorDb[(size_t) detectorCount++] = db;
            if (db > -60.0f)
                secondsWithSound += 0.01f;
            detectorPos = 0;
            detectorPeak = 0.0f;
        }
    }

    const float t = activeSeconds.load (std::memory_order_relaxed) + secondsWithSound;
    activeSeconds.store (t, std::memory_order_relaxed);

    if (t >= target || detectorCount >= kMaxDetector || frameCount >= kMaxFrames)
    {
        active.store (false);
        done.store (true);
    }
}

void ListenCollector::addLoudnessBlock (double energy) noexcept
{
    if (active.load (std::memory_order_relaxed) && blockCount < kMaxBlocks)
        blocks[(size_t) blockCount++] = energy;
}

//==============================================================================
namespace
{
    float percentile (std::vector<float> v, float p)
    {
        if (v.empty())
            return -120.0f;
        const size_t idx = (size_t) std::clamp ((float) (v.size() - 1) * p, 0.0f, (float) (v.size() - 1));
        std::nth_element (v.begin(), v.begin() + (long) idx, v.end());
        return v[idx];
    }

    // 1 dentro del rango, cae suavemente afuera (scale = cuánto es "lejos")
    float inRange (float v, float lo, float hi, float scale)
    {
        const float d = std::max ({ lo - v, 0.0f, v - hi }) / scale;
        return std::exp (-2.0f * d * d);
    }

    std::string fmtHz (float hz)
    {
        char buf[32];
        if (hz >= 1000.0f)
            std::snprintf (buf, sizeof (buf), "%.2g kHz", hz / 1000.0f);
        else
            std::snprintf (buf, sizeof (buf), "%.0f Hz", hz);
        std::string s (buf);
        if (hz >= 1000.0f && hz < 10000.0f)
        {
            std::snprintf (buf, sizeof (buf), "%.1f kHz", hz / 1000.0f);
            s = buf;
        }
        return s;
    }

    std::string fmtDb (float db)
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), "%+.1f dB", db);
        return buf;
    }

    const char* regionName (float hz)
    {
        if (hz < 60.0f)    return "sub";
        if (hz < 250.0f)   return "low end / body";
        if (hz < 500.0f)   return "mud";
        if (hz < 1500.0f)  return "boxiness / mids";
        if (hz < 5000.0f)  return "presence";
        if (hz < 10000.0f) return "brilliance";
        return "air";
    }
}

//==============================================================================
ListenResult analyseListen (const ListenCollector& c)
{
    ListenResult r;
    if (c.frameCount < 4)
        return r;

    // Cuadros con sonido: los que están a menos de 45 dB del más fuerte
    std::vector<float> totals ((size_t) c.frameCount);
    float maxTotal = 0.0f;
    for (int t = 0; t < c.frameCount; ++t)
    {
        float s = 0.0f;
        for (float p : c.frames[(size_t) t])
            s += p;
        totals[(size_t) t] = s;
        maxTotal = std::max (maxTotal, s);
    }
    if (toDb (maxTotal) < -80.0f)
        return r;

    std::array<double, kNumBands> sum {};
    int used = 0;
    for (int t = 0; t < c.frameCount; ++t)
        if (totals[(size_t) t] > maxTotal * 3.16e-5f)
        {
            for (int b = 0; b < kNumBands; ++b)
                sum[(size_t) b] += c.frames[(size_t) t][(size_t) b];
            ++used;
        }
    for (int b = 0; b < kNumBands; ++b)
        r.bandDb[(size_t) b] = toDb ((float) (sum[(size_t) b] / std::max (1, used)));

    // Espectro de los momentos fuertes (10% de cuadros con más energía)
    {
        std::vector<float> sorted (totals);
        std::sort (sorted.begin(), sorted.end());
        const float cut = sorted[(size_t) ((sorted.size() - 1) * 9 / 10)];
        std::array<double, kNumBands> loud {};
        int count = 0;
        for (int t = 0; t < c.frameCount; ++t)
            if (totals[(size_t) t] >= cut)
            {
                for (int b = 0; b < kNumBands; ++b)
                    loud[(size_t) b] += c.frames[(size_t) t][(size_t) b];
                ++count;
            }
        for (int b = 0; b < kNumBands; ++b)
            r.loudBandDb[(size_t) b] = toDb ((float) (loud[(size_t) b] / std::max (1, count)));
    }

    if (c.binFrames > 0)
    {
        r.fineDb.resize ((size_t) c.numBins);
        for (int j = 0; j < c.numBins; ++j)
            r.fineDb[(size_t) j] = toDb ((float) (c.binSum[(size_t) j] / c.binFrames));
    }
    r.binHz = c.sampleRate / (2.0 * (c.numBins - 1));

    std::vector<double> blocks (c.blocks.begin(), c.blocks.begin() + c.blockCount);
    r.integratedLufs = LoudnessMeter::integrated (blocks);
    r.samplePeakDb = 20.0f * std::log10 (std::max (c.samplePeak, 1e-7f));

    for (int i = 0; i < c.detectorCount; ++i)
        r.detector.push_back (c.detectorDb[(size_t) i]);

    r.features = computeFeatures (r, c);
    r.valid = true;
    return r;
}

Features computeFeatures (const ListenResult& r, const ListenCollector& c)
{
    Features f;

    // Reparto de energía y centroide (en octavas)
    double total = 0.0, sub = 0, low = 0, lowMid = 0, mid = 0, high = 0, logCentroid = 0.0;
    for (int b = 0; b < kNumBands; ++b)
    {
        const double p = fromDb (r.bandDb[(size_t) b]);
        const float hz = bandCentres()[(size_t) b];
        total += p;
        logCentroid += p * std::log2 (hz);
        if (hz < 60.0f) sub += p;
        else if (hz < 250.0f) low += p;
        else if (hz < 1000.0f) lowMid += p;
        else if (hz < 4000.0f) mid += p;
        else high += p;
    }
    if (total > 0.0)
    {
        f.fracSub = (float) (sub / total);
        f.fracLow = (float) (low / total);
        f.fracLowMid = (float) (lowMid / total);
        f.fracMid = (float) (mid / total);
        f.fracHigh = (float) (high / total);
        f.centroidHz = std::exp2 ((float) (logCentroid / total));
    }

    // Planitud espectral (100 Hz - 10 kHz) del espectro fino promedio
    if (! r.fineDb.empty())
    {
        double logSum = 0.0, linSum = 0.0;
        int n = 0;
        for (size_t j = 0; j < r.fineDb.size(); ++j)
        {
            const double hz = j * r.binHz;
            if (hz < 100.0 || hz > 10000.0)
                continue;
            const double p = std::max (1e-20, (double) fromDb (r.fineDb[j]));
            logSum += std::log (p);
            linSum += p;
            ++n;
        }
        if (n > 0 && linSum > 0.0)
            f.flatness = (float) (std::exp (logSum / n) / (linSum / n));
    }

    // Ataques y caída a partir del detector de 10 ms
    const auto& d = r.detector;
    if (d.size() > 20)
    {
        const float peak = *std::max_element (d.begin(), d.end());
        int onsets = 0, withSound = 0;
        double decaySum = 0.0;
        int decayCount = 0;
        for (size_t i = 0; i < d.size(); ++i)
        {
            if (d[i] > peak - 30.0f)
                ++withSound;
            if (i < 3)
                continue;
            const float before = std::min ({ d[i - 1], d[i - 2], d[i - 3] });
            const bool rise = d[i] - before > 9.0f && d[i] > peak - 24.0f;
            if (rise)
            {
                // Avanzar hasta el máximo del ataque
                size_t k = i;
                while (k + 1 < d.size() && d[k + 1] > d[k] && k < i + 5)
                    ++k;
                ++onsets;
                if (k + 10 < d.size())
                {
                    decaySum += d[k] - d[k + 10];
                    ++decayCount;
                }
                i = k + 5;     // no contar el mismo golpe dos veces
            }
        }
        const float seconds = (float) d.size() * 0.01f;
        f.onsetRate = (float) onsets / std::max (0.5f, seconds);
        f.decayDb = decayCount > 0 ? (float) (decaySum / decayCount) : 0.0f;
        f.duty = (float) withSound / (float) d.size();
    }

    f.width = (float) (c.midSum > 0.0 ? std::sqrt (c.sideSum / c.midSum) : 0.0);
    return f;
}

Detection detectInstrument (const Features& f)
{
    using I = Instrument;
    Detection det;
    auto& s = det.scores;

    const float lowAll = f.fracSub + f.fracLow;
    const float midAll = f.fracLowMid + f.fracMid;
    const float logC = std::log2 (std::max (20.0f, f.centroidHz));
    auto centre = [&] (float lo, float hi) { return inRange (logC, std::log2 (lo), std::log2 (hi), 1.0f); };
    const bool percussive = f.onsetRate > 0.4f && f.decayDb > 7.0f;
    const float perc = inRange (f.decayDb, 8.0f, 60.0f, 4.0f) * inRange (f.onsetRate, 0.4f, 12.0f, 0.4f);
    const float sustained = 1.0f - 0.85f * perc;

    auto mean = [] (std::initializer_list<float> v) { return std::accumulate (v.begin(), v.end(), 0.0f) / (float) v.size(); };

    s[(size_t) I::Kick] = mean ({ inRange (lowAll, 0.6f, 1.0f, 0.15f), centre (30, 260), perc, inRange (f.fracHigh, 0.0f, 0.2f, 0.1f),
                                  inRange (f.fracSub, 0.1f, 1.0f, 0.1f) });
    s[(size_t) I::Snare] = mean ({ inRange (f.fracLow + midAll, 0.6f, 1.0f, 0.15f), centre (200, 3500), perc,
                                   inRange (f.flatness, 0.12f, 1.0f, 0.1f), inRange (f.fracSub, 0.0f, 0.1f, 0.08f),
                                   inRange (f.fracHigh, 0.05f, 0.5f, 0.1f) });
    s[(size_t) I::Hats] = mean ({ inRange (f.fracHigh, 0.5f, 1.0f, 0.15f), centre (4000, 16000), perc,
                                  inRange (f.fracSub + f.fracLow, 0.0f, 0.1f, 0.1f) });
    s[(size_t) I::Drums] = mean ({ perc, inRange (lowAll, 0.15f, 0.65f, 0.15f), inRange (f.fracHigh, 0.08f, 0.6f, 0.08f),
                                   inRange (f.onsetRate, 1.5f, 20.0f, 1.0f) });
    s[(size_t) I::Sub] = mean ({ inRange (lowAll, 0.85f, 1.0f, 0.1f), centre (20, 120), sustained,
                                 inRange (f.flatness, 0.0f, 0.25f, 0.1f) });
    s[(size_t) I::MidBass] = mean ({ inRange (f.fracLow + f.fracLowMid, 0.45f, 1.0f, 0.15f), centre (90, 800), sustained,
                                     inRange (f.fracSub, 0.0f, 0.4f, 0.15f), inRange (f.fracHigh, 0.0f, 0.25f, 0.1f),
                                     inRange (f.width, 0.0f, 0.35f, 0.2f), inRange (f.fracLow, 0.25f, 1.0f, 0.1f) });
    s[(size_t) I::Lead] = mean ({ inRange (midAll, 0.6f, 1.0f, 0.15f), centre (600, 4000), sustained,
                                  inRange (f.fracSub, 0.0f, 0.08f, 0.06f), inRange (f.flatness, 0.0f, 0.25f, 0.1f),
                                  inRange (f.width, 0.0f, 0.45f, 0.2f), inRange (f.fracLow, 0.0f, 0.25f, 0.1f) });
    s[(size_t) I::Pad] = mean ({ centre (250, 2500), sustained, inRange (f.duty, 0.6f, 1.0f, 0.15f),
                                 inRange (f.width, 0.25f, 2.0f, 0.15f), inRange (f.fracSub, 0.0f, 0.1f, 0.08f) });
    s[(size_t) I::Vocal] = mean ({ centre (500, 3000), inRange (midAll, 0.6f, 1.0f, 0.15f), inRange (f.flatness, 0.06f, 0.4f, 0.08f),
                                   inRange (f.fracSub, 0.0f, 0.05f, 0.05f), inRange (f.width, 0.0f, 0.3f, 0.15f),
                                   inRange (f.duty, 0.3f, 0.95f, 0.15f) });
    s[(size_t) I::FX] = mean ({ inRange (f.duty, 0.0f, 0.5f, 0.2f), inRange (f.flatness, 0.35f, 1.0f, 0.15f), sustained });
    s[(size_t) I::Other] = 0.45f;

    if (! percussive)
        for (auto i : { I::Kick, I::Snare, I::Hats, I::Drums })
            s[(size_t) i] *= 0.8f;

    int best = 0, second = -1;
    for (int i = 1; i < kNumInstruments; ++i)
        if (s[(size_t) i] > s[(size_t) best])
            best = i;
    for (int i = 0; i < kNumInstruments; ++i)
        if (i != best && (second < 0 || s[(size_t) i] > s[(size_t) second]))
            second = i;

    det.instrument = (Instrument) best;
    const float margin = s[(size_t) best] - s[(size_t) second];
    det.confidence = std::clamp (0.5f * s[(size_t) best] + 2.5f * margin, 0.0f, 1.0f);
    return det;
}

//==============================================================================
float predictedEqLevelChange (const ListenResult& r, const ChainSettings& s, bool loudMoments)
{
    double before = 0.0, after = 0.0;
    for (int b = 0; b < kNumBands; ++b)
    {
        const double p = fromDb (loudMoments ? r.loudBandDb[(size_t) b] : r.bandDb[(size_t) b]);
        before += p;
        after += p * std::pow (10.0, TrackChain::responseDb (s, bandCentres()[(size_t) b], 48000.0) / 10.0);
    }
    return before > 0.0 ? (float) (10.0 * std::log10 (std::max (after, 1e-20) / before)) : 0.0f;
}

void fitEqToDifference (const std::array<float, kNumBands>& d, ChainSettings& s, int maxPeaks)
{
    const double sr = 48000.0;
    auto residual = d;
    auto subtract = [&] (Biquad::Type type, float freq, float q, float gain)
    {
        Biquad f;
        f.set (type, sr, freq, q, gain);
        for (int b = 0; b < kNumBands; ++b)
            residual[(size_t) b] -= (float) f.magnitudeDb (bandCentres()[(size_t) b], sr);
    };
    auto meanOver = [&] (float lo, float hi, int& count, int& positive)
    {
        double sum = 0.0;
        count = positive = 0;
        for (int b = 0; b < kNumBands; ++b)
        {
            const float hz = bandCentres()[(size_t) b];
            if (hz < lo || hz > hi || d[(size_t) b] == 0.0f)
                continue;
            sum += residual[(size_t) b];
            ++count;
            if (residual[(size_t) b] > 0.0f)
                ++positive;
        }
        return count > 0 ? (float) (sum / count) : 0.0f;
    };

    for (auto& band : s.eq)
        band = { 1000.0f, 0.0f, 1.0f };

    {
        int count = 0, positive = 0;
        const float lowMean = meanOver (20.0f, 120.0f, count, positive);
        if (count >= 2 && std::abs (lowMean) > 1.0f && (positive == 0 || positive == count))
        {
            s.eq[0] = { 100.0f, std::clamp (lowMean, -5.0f, 4.0f), 0.7f };
            subtract (Biquad::Type::LowShelf, 100.0f, 0.7f, s.eq[0].gainDb);
        }
        const float highMean = meanOver (6300.0f, 16000.0f, count, positive);
        if (count >= 2 && std::abs (highMean) > 1.0f && (positive == 0 || positive == count))
        {
            s.eq[6] = { 8000.0f, std::clamp (highMean, -5.0f, 4.0f), 0.7f };
            subtract (Biquad::Type::HighShelf, 8000.0f, 0.7f, s.eq[6].gainDb);
        }
    }

    for (int band = 1; band <= std::min (maxPeaks, 3); ++band)
    {
        int bestB = -1;
        float bestV = 1.0f;
        for (int b = 0; b < kNumBands; ++b)
        {
            const float hz = bandCentres()[(size_t) b];
            if (hz < 40.0f || hz > 14000.0f || d[(size_t) b] == 0.0f)
                continue;
            if (std::abs (residual[(size_t) b]) > bestV)
            {
                bestV = std::abs (residual[(size_t) b]);
                bestB = b;
            }
        }
        if (bestB < 0)
            break;

        const float peak = residual[(size_t) bestB];
        int lo = bestB, hi = bestB;
        while (lo > 0 && residual[(size_t) lo - 1] * peak > 0.0f && std::abs (residual[(size_t) lo - 1]) > 0.5f * std::abs (peak))
            --lo;
        while (hi + 1 < kNumBands && residual[(size_t) hi + 1] * peak > 0.0f && std::abs (residual[(size_t) hi + 1]) > 0.5f * std::abs (peak))
            ++hi;
        const float widthOct = std::max (0.67f, (float) (hi - lo + 1) / 3.0f);
        const float q = (float) std::clamp (qForBandwidth (widthOct), 0.5, 3.0);
        const float freq = std::sqrt (bandCentres()[(size_t) lo] * bandCentres()[(size_t) hi]);
        const float gain = std::clamp (peak * 0.9f, -6.0f, 4.0f);

        s.eq[(size_t) band] = { freq, gain, q };
        subtract (Biquad::Type::Peak, freq, q, gain);
    }

}

Suggestion suggestSettings (const ListenResult& r, Instrument inst)
{
    Suggestion out;
    auto& s = out.settings;

    const auto& m = r.bandDb;
    const float maxM = *std::max_element (m.begin(), m.end());

    // ---- Pasa altos
    const auto hr = hpfRange (inst);
    {
        float lowest = bandCentres()[0];
        for (int b = 0; b < kNumBands; ++b)
            if (m[(size_t) b] > maxM - 35.0f)
            {
                lowest = bandCentres()[(size_t) b];
                break;
            }
        s.hpfOn = hr.on;
        s.hpfFreq = std::clamp (lowest * 0.7f, hr.minHz, hr.maxHz);
        if (s.hpfFreq > 35.0f)
            out.notes.push_back ("High-pass at " + fmtHz (s.hpfFreq) + " (24 dB/oct): removes rumble the "
                                 + std::string (instrumentName ((int) inst)) + " doesn't need");
        else
            out.notes.push_back ("Sub-sonic high-pass at " + fmtHz (s.hpfFreq));
    }

    // ---- Diferencia con la forma típica del instrumento
    std::array<float, kNumBands> d {};
    if (hasTonalTarget (inst))
    {
        const auto t = instrumentShape (inst);
        std::vector<float> offs;
        for (int b = 0; b < kNumBands; ++b)
            if (m[(size_t) b] > maxM - 30.0f && t[(size_t) b] > -18.0f && bandCentres()[(size_t) b] > s.hpfFreq)
                offs.push_back (m[(size_t) b] - t[(size_t) b]);
        if (! offs.empty())
        {
            // Mediana: una joroba grande no debe mover la referencia
            const double off = percentile (offs, 0.5f);
            for (int b = 0; b < kNumBands; ++b)
            {
                const float hz = bandCentres()[(size_t) b];
                if (hz <= s.hpfFreq * 1.2f || m[(size_t) b] < maxM - 30.0f)
                    continue;
                float diff = (t[(size_t) b] + (float) off) - m[(size_t) b];
                if (t[(size_t) b] <= -18.0f)
                    diff = std::clamp (diff, -6.0f, 0.0f);   // energía donde no debería: solo cortar
                d[(size_t) b] = std::clamp (diff * 0.7f, -6.0f, 4.0f);
            }
        }

        // Suavizar (3 bandas)
        auto sm = d;
        for (int b = 1; b + 1 < kNumBands; ++b)
            sm[(size_t) b] = 0.2f * d[(size_t) b - 1] + 0.6f * d[(size_t) b] + 0.2f * d[(size_t) b + 1];
        d = sm;
    }

    fitEqToDifference (d, s, 3);

    for (int band : { 0, 1, 2, 3, 6 })
    {
        const auto& e = s.eq[(size_t) band];
        if (std::abs (e.gainDb) < 0.05f)
            continue;
        std::string what = band == 0 ? "Low shelf " : band == 6 ? "High shelf " : (e.gainDb < 0 ? "Cut " : "Boost ");
        char qb[24] = "";
        if (band != 0 && band != 6)
            std::snprintf (qb, sizeof (qb), " (Q %.1f)", e.q);
        out.notes.push_back (what + fmtHz (e.freq) + " " + fmtDb (e.gainDb) + qb + " - " + regionName (e.freq));
    }

    // ---- Resonancias (solo en sonidos ruidosos o percusivos: en notas sostenidas serían los armónicos)
    const bool lookForResonances = inst == Instrument::Snare || inst == Instrument::Hats || inst == Instrument::Drums
                                   || inst == Instrument::FX || (r.features.flatness > 0.15f && inst != Instrument::Sub);
    if (lookForResonances && ! r.fineDb.empty())
    {
        const auto& fd = r.fineDb;
        const int n = (int) fd.size();
        const float fineMax = *std::max_element (fd.begin(), fd.end());
        std::vector<float> base ((size_t) n, 0.0f);
        // Línea base: promedio en dB en +-1/3 de octava
        std::vector<double> prefix ((size_t) n + 1, 0.0);
        for (int j = 0; j < n; ++j)
            prefix[(size_t) j + 1] = prefix[(size_t) j] + fd[(size_t) j];
        for (int j = 1; j < n; ++j)
        {
            const int a = std::max (1, (int) (j / 1.26f)), b = std::min (n - 1, (int) (j * 1.26f));
            base[(size_t) j] = (float) ((prefix[(size_t) b + 1] - prefix[(size_t) a]) / (b - a + 1));
        }

        struct Res { float hz, excess, q; };
        std::vector<Res> found;
        for (int j = 2; j + 2 < n; ++j)
        {
            const float hz = (float) (j * r.binHz);
            if (hz < 150.0f || hz > 10000.0f)
                continue;
            const float e = fd[(size_t) j] - base[(size_t) j];
            // Una resonancia sobresale, pero no es el componente principal del sonido (p. ej. el cuerpo de la caja)
            if (e < 5.0f || fd[(size_t) j] < fd[(size_t) j - 1] || fd[(size_t) j] < fd[(size_t) j + 1]
                || fd[(size_t) j] < maxM - 40.0f || fd[(size_t) j] > fineMax - 6.0f)
                continue;
            // Ancho a -3 dB
            int a = j, b = j;
            while (a > 1 && fd[(size_t) a] > fd[(size_t) j] - 3.0f) --a;
            while (b + 1 < n && fd[(size_t) b] > fd[(size_t) j] - 3.0f) ++b;
            const float bw = std::max (1.0f, (float) (b - a)) * (float) r.binHz;
            if (bw > hz / 3.0f)
                continue;      // demasiado ancha: no es una resonancia
            found.push_back ({ hz, e, std::clamp (hz / bw, 4.0f, 12.0f) });
        }
        std::sort (found.begin(), found.end(), [] (const Res& x, const Res& y) { return x.excess > y.excess; });

        int slot = 4;
        for (const auto& res : found)
        {
            if (slot > 5)
                break;
            bool near = false;
            for (int k = 4; k < slot; ++k)
                if (std::abs (std::log2 (s.eq[(size_t) k].freq / res.hz)) < 0.25f)
                    near = true;
            if (near)
                continue;
            const float g = -std::clamp (res.excess * 0.6f, 2.0f, 8.0f);
            s.eq[(size_t) slot] = { res.hz, g, res.q };
            out.notes.push_back ("Resonance at " + fmtHz (res.hz) + ": narrow cut " + fmtDb (g));
            ++slot;
        }
    }

    s.amount = 1.0f;

    // ---- Compresor
    const auto ct = compTarget (inst);
    s.compOn = ct.on;
    s.ratio = ct.ratio;
    s.attackMs = ct.attackMs;
    s.releaseMs = ct.releaseMs;
    if (ct.on && ! r.detector.empty())
    {
        // Cuánto cambia la EQ el nivel de los golpes/picos (con el espectro de esos momentos)
        const float eqShift = predictedEqLevelChange (r, s, true);
        const float peak = *std::max_element (r.detector.begin(), r.detector.end()) + eqShift;
        // Simula el compresor (con su ataque y relajación) sobre lo escuchado y busca el umbral
        // con el que los golpes/picos reciben la reducción objetivo
        std::vector<float> shifted;
        for (float v : r.detector)
            shifted.push_back (v + eqShift);
        auto simulate = [&] (float thr, float& meanGr)
        {
            const float aC = std::exp (-10.0f / std::max (0.5f, ct.attackMs));
            const float rC = std::exp (-10.0f / std::max (5.0f, ct.releaseMs));
            float g = 0.0f;
            std::vector<float> grs;
            double sum = 0.0;
            for (float v : shifted)
            {
                const float over = v - thr;
                const float target = over > 0.0f ? over * (1.0f - 1.0f / ct.ratio) : 0.0f;
                // en 10 ms el ataque alcanza una parte del objetivo
                g = target > g ? target + (g - target) * aC : target + (g - target) * rC;
                if (v > peak - 40.0f)
                {
                    grs.push_back (g);
                    sum += g;
                }
            }
            meanGr = grs.empty() ? 0.0f : (float) (sum / grs.size());
            return percentile (grs, 0.95f);
        };
        float lo = -60.0f, hi = 0.0f, meanGr = 0.0f;
        for (int it = 0; it < 30; ++it)
        {
            const float mid = 0.5f * (lo + hi);
            if (simulate (mid, meanGr) > ct.grDb) lo = mid; else hi = mid;
        }
        s.threshold = std::clamp (0.5f * (lo + hi), -50.0f, -1.0f);
        simulate (s.threshold, meanGr);
        s.makeupDb = std::min (12.0f, 0.8f * meanGr);

        char buf[160];
        std::snprintf (buf, sizeof (buf), "Compressor %.1f:1, attack %.0f ms, release %.0f ms, threshold %.1f dB (~%.0f dB on peaks)",
                       ct.ratio, ct.attackMs, ct.releaseMs, s.threshold, ct.grDb);
        out.notes.push_back (buf);
    }

    s.warmth = warmthDefault (inst);
    if (s.warmth > 0.0f)
        out.notes.push_back ("A touch of saturation (" + std::to_string ((int) std::lround (s.warmth * 100)) + "%) for warmth and density");

    return out;
}

//==============================================================================
std::array<float, kNumBands> alignTo (const std::array<float, kNumBands>& a, const std::array<float, kNumBands>& b)
{
    double da = 0.0;
    int n = 0;
    for (int i = 0; i < kNumBands; ++i)
    {
        const float hz = bandCentres()[(size_t) i];
        if (hz < 40.0f || hz > 12500.0f)
            continue;
        da += a[(size_t) i] - b[(size_t) i];
        ++n;
    }
    const float off = n > 0 ? (float) (da / n) : 0.0f;
    auto out = b;
    for (auto& v : out)
        v += off;
    return out;
}

float tonalDistance (const std::array<float, kNumBands>& a, const std::array<float, kNumBands>& b)
{
    const auto bb = alignTo (a, b);
    double sum = 0.0;
    int n = 0;
    for (int i = 0; i < kNumBands; ++i)
    {
        const float hz = bandCentres()[(size_t) i];
        if (hz < 40.0f || hz > 12500.0f)
            continue;
        const double d = a[(size_t) i] - bb[(size_t) i];
        sum += d * d;
        ++n;
    }
    return n > 0 ? (float) std::sqrt (sum / n) : 0.0f;
}

std::vector<StyleMatch> detectStyle (const std::array<float, kNumBands>& mixDb, double bpm)
{
    // Tempos típicos de cada género (y su mitad, por si el proyecto está a medio tempo)
    struct TempoRange { float lo, hi; };
    static const TempoRange tempos[] = { { 138, 152 }, { 160, 180 }, { 115, 132 }, { 125, 165 }, { 130, 170 }, { 85, 135 } };

    std::vector<StyleMatch> out;
    for (int g = 0; g < numGenres(); ++g)
    {
        float tempoScore = 0.5f;
        if (bpm > 40.0 && g < (int) (sizeof (tempos) / sizeof (tempos[0])))
        {
            const auto& t = tempos[g];
            const float b = (float) bpm;
            tempoScore = std::max ({ inRange (b, t.lo, t.hi, 6.0f), inRange (b * 2.0f, t.lo, t.hi, 6.0f) * 0.9f,
                                     inRange (b * 0.5f, t.lo, t.hi, 6.0f) * 0.9f });
        }

        for (int s = 0; s < numStyles (g); ++s)
        {
            const auto p = makeProfile (g, s);
            const float dist = tonalDistance (mixDb, p.tonal);
            const float tonalScore = std::exp (-0.5f * (dist / 2.5f) * (dist / 2.5f));
            out.push_back ({ g, s, tonalScore * (0.35f + 0.65f * tempoScore) });
        }
    }
    std::sort (out.begin(), out.end(), [] (const StyleMatch& a, const StyleMatch& b) { return a.score > b.score; });
    return out;
}

} // namespace mixpal
