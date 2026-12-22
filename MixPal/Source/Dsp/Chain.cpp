#include "Chain.h"

namespace mixpal
{

namespace
{
    // Butterworth de 4º orden = dos etapas con estos Q
    constexpr double kHpfQ[2] = { 0.54119610, 1.30656296 };

    inline float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }
}

void TrackChain::prepare (double sampleRate)
{
    sr = sampleRate;
    dirty = true;
    lookahead = std::max (1, (int) std::lround (0.0015 * sr));
    delayL.assign ((size_t) lookahead + 1, 0.0f);
    delayR.assign ((size_t) lookahead + 1, 0.0f);
    targetRing.assign ((size_t) lookahead + 1, 1.0f);
    boxRing.assign ((size_t) lookahead + 1, 1.0f);
    limRelease = (float) std::exp (-1.0 / (0.08 * sr));
    lastMonoHz = -1.0f;
    reset();
}

void TrackChain::reset()
{
    for (auto& ch : hpf) for (auto& f : ch) f.reset();
    for (auto& ch : eq) for (auto& f : ch) f.reset();
    for (auto& ch : unmaskFilters) for (auto& f : ch) { f.setIdentity(); f.reset(); }
    unmaskGain.fill (0.0f);
    grDb = 0.0f;
    detEnv = 0.0f;
    for (auto& f : sideHpf) f.reset();
    std::fill (delayL.begin(), delayL.end(), 0.0f);
    std::fill (delayR.begin(), delayR.end(), 0.0f);
    std::fill (targetRing.begin(), targetRing.end(), 1.0f);
    std::fill (boxRing.begin(), boxRing.end(), 1.0f);
    boxSum = (double) boxRing.size();
    ringPos = 0;
    limGain = 1.0f;
    gainSmoothed = dbToGain (settings.gainDb + settings.trimDb);
}

void TrackChain::setSettings (const ChainSettings& s) noexcept
{
    const bool filtersChanged = s.hpfOn != settings.hpfOn || s.hpfFreq != settings.hpfFreq || s.amount != settings.amount
                                || ! (s.eq == settings.eq);
    settings = s;
    if (filtersChanged)
        dirty = true;
}

void TrackChain::updateFilters() noexcept
{
    dirty = false;
    for (int ch = 0; ch < 2; ++ch)
    {
        for (int st = 0; st < 2; ++st)
            hpf[(size_t) ch][(size_t) st].set (Biquad::Type::HighPass, sr, settings.hpfFreq, kHpfQ[st]);

        for (int b = 0; b < kEqBands; ++b)
        {
            const auto& band = settings.eq[(size_t) b];
            const float g = band.gainDb * settings.amount;
            if (std::abs (g) < 0.01f)
                eq[(size_t) ch][(size_t) b].setIdentity();
            else
                eq[(size_t) ch][(size_t) b].set (eqTypeFor (b), sr, band.freq, band.q, g);
        }
    }
}

double TrackChain::responseDb (const ChainSettings& s, double freq, double sampleRate)
{
    double db = 0.0;
    Biquad f;
    if (s.hpfOn)
        for (int st = 0; st < 2; ++st)
        {
            f.set (Biquad::Type::HighPass, sampleRate, s.hpfFreq, kHpfQ[st]);
            db += f.magnitudeDb (freq, sampleRate);
        }
    for (int b = 0; b < kEqBands; ++b)
    {
        const float g = s.eq[(size_t) b].gainDb * s.amount;
        if (std::abs (g) < 0.01f)
            continue;
        f.set (eqTypeFor (b), sampleRate, s.eq[(size_t) b].freq, s.eq[(size_t) b].q, g);
        db += f.magnitudeDb (freq, sampleRate);
    }
    return db;
}

void TrackChain::processLimiter (float& l, float& r) noexcept
{
    // Ganancia necesaria para esta muestra (aún no sale: la salida va retrasada "lookahead")
    const float ceiling = settings.limiterOn ? std::pow (10.0f, settings.ceilingDb / 20.0f) : 1.0e9f;
    const float peak = std::max (std::abs (l), std::abs (r));
    const float target = peak > ceiling ? ceiling / peak : 1.0f;

    const int n = (int) targetRing.size();
    targetRing[(size_t) ringPos] = target;

    // Mínimo de la ventana (lo que viene) y liberación suave
    float windowMin = 1.0f;
    for (float t : targetRing)
        windowMin = std::min (windowMin, t);
    limGain = std::min (windowMin, windowMin + (limGain - windowMin) * limRelease);

    // Promedio móvil: el ataque queda suave y la ganancia en el pico nunca supera la necesaria
    boxSum += (double) limGain - (double) boxRing[(size_t) ringPos];
    boxRing[(size_t) ringPos] = limGain;
    const float g = (float) (boxSum / n);

    // Escribe la muestra nueva y saca la de hace "lookahead" muestras
    delayL[(size_t) ringPos] = l;
    delayR[(size_t) ringPos] = r;
    ringPos = (ringPos + 1) % n;
    const float dl = delayL[(size_t) ringPos], dr = delayR[(size_t) ringPos];

    l = std::clamp (dl * g, -ceiling, ceiling);
    r = std::clamp (dr * g, -ceiling, ceiling);
    limitReductionPeak = std::max (limitReductionPeak, -20.0f * std::log10 (std::max (g, 1e-6f)));
}

void TrackChain::process (float* left, float* right, int numSamples,
                          const std::array<UnmaskInput, kUnmaskSlots>& unmask) noexcept
{
    if (dirty)
        updateFilters();

    const float targetGain = dbToGain (settings.gainDb + settings.trimDb);
    const float gainStep = (targetGain - gainSmoothed) / (float) std::max (1, numSamples);

    if (settings.bypass)
    {
        // Solo el nivel (para que el balance del HUB siga valiendo)
        const bool keepLimiter = settings.limiterOn;
        settings.limiterOn = false;          // en bypass solo se mantiene el retardo
        limitReductionPeak = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            gainSmoothed += gainStep;
            float l = left[i] * gainSmoothed, r = right[i] * gainSmoothed;
            if (settings.masterMode)
                processLimiter (l, r);
            left[i] = l;
            right[i] = r;
        }
        settings.limiterOn = keepLimiter;
        grMeter.store (0.0f, std::memory_order_relaxed);
        limMeter.store (0.0f, std::memory_order_relaxed);
        return;
    }

    // ---- Bandas dinámicas (se calculan una vez por bloque con la envolvente de la otra pista)
    const float blockSeconds = (float) numSamples / (float) sr;
    for (int k = 0; k < kUnmaskSlots; ++k)
    {
        const auto& u = unmask[(size_t) k];
        float target = 0.0f;
        if (u.on && u.keyRefDb > -90.0f)
        {
            // Actividad 0..1 de la otra pista en esa zona (relativa a su propio máximo reciente)
            const float activity = std::clamp ((u.keyDb - (u.keyRefDb - 18.0f)) / 12.0f, 0.0f, 1.0f);
            target = -u.depthDb * activity;
        }
        // Baja rápido (5 ms) y vuelve suave (120 ms)
        const float tc = target < unmaskGain[(size_t) k] ? 0.005f : 0.12f;
        const float a = 1.0f - std::exp (-blockSeconds / tc);
        unmaskGain[(size_t) k] += (target - unmaskGain[(size_t) k]) * a;
        unmaskMeter[(size_t) k].store (unmaskGain[(size_t) k], std::memory_order_relaxed);

        for (int ch = 0; ch < 2; ++ch)
        {
            if (! u.on || unmaskGain[(size_t) k] > -0.01f)
                unmaskFilters[(size_t) ch][(size_t) k].setIdentity();
            else
            {
                // Mantiene el estado interno para no producir clics
                auto& f = unmaskFilters[(size_t) ch][(size_t) k];
                const double z1 = f.z1, z2 = f.z2;
                f.set (Biquad::Type::Peak, sr, u.freq, u.q, unmaskGain[(size_t) k]);
                f.z1 = z1;
                f.z2 = z2;
            }
        }
    }

    // ---- Compresor (estéreo enlazado, rodilla suave de 6 dB)
    const float attackCoef = std::exp (-1.0f / (std::max (0.1f, settings.attackMs) * 0.001f * (float) sr));
    const float releaseCoef = std::exp (-1.0f / (std::max (5.0f, settings.releaseMs) * 0.001f * (float) sr));
    const float ratio = std::max (1.0f, settings.ratio);
    const float knee = 6.0f;
    const float detRelease = std::exp (-1.0f / (0.01f * (float) sr));
    const float makeup = dbToGain (settings.compOn ? settings.makeupDb : 0.0f);
    float grPeak = 0.0f;

    const float w = std::clamp (settings.warmth, 0.0f, 1.0f);
    const float drive = 1.0f + 3.0f * w;

    if (settings.widthOn && settings.monoBelowHz != lastMonoHz)
    {
        lastMonoHz = settings.monoBelowHz;
        for (int st = 0; st < 2; ++st)
            sideHpf[(size_t) st].set (Biquad::Type::HighPass, sr, settings.monoBelowHz, kHpfQ[st]);
    }
    const float sideGain = std::clamp (settings.widthPct, 0.0f, 200.0f) * 0.01f;
    const float limDrive = dbToGain (settings.limiterDriveDb);
    limitReductionPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        float l = left[i], r = right[i];

        if (settings.hpfOn)
            for (int st = 0; st < 2; ++st)
            {
                l = hpf[0][(size_t) st].process (l);
                r = hpf[1][(size_t) st].process (r);
            }

        for (int b = 0; b < kEqBands; ++b)
        {
            l = eq[0][(size_t) b].process (l);
            r = eq[1][(size_t) b].process (r);
        }

        for (int k = 0; k < kUnmaskSlots; ++k)
        {
            l = unmaskFilters[0][(size_t) k].process (l);
            r = unmaskFilters[1][(size_t) k].process (r);
        }

        if (settings.compOn)
        {
            // Detector de picos con caída de 10 ms (sigue el nivel del golpe, no muestras sueltas)
            detEnv = std::max (std::max (std::abs (l), std::abs (r)), detEnv * detRelease);
            const float x = detEnv;
            const float xDb = 20.0f * std::log10 (std::max (x, 1e-9f));
            const float over = xDb - settings.threshold;
            float target = 0.0f;
            if (over > knee * 0.5f)
                target = over * (1.0f - 1.0f / ratio);
            else if (over > -knee * 0.5f)
                target = (1.0f - 1.0f / ratio) * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);

            grDb = target > grDb ? target + (grDb - target) * attackCoef : target + (grDb - target) * releaseCoef;
            const float g = dbToGain (-grDb) * makeup;
            l *= g;
            r *= g;
            grPeak = std::max (grPeak, grDb);
        }

        if (w > 0.001f)
        {
            l = (1.0f - w) * l + w * std::tanh (drive * l) / drive;
            r = (1.0f - w) * r + w * std::tanh (drive * r) / drive;
        }

        if (settings.widthOn)
        {
            const float m = 0.5f * (l + r);
            float sd = 0.5f * (l - r);
            for (int st = 0; st < 2; ++st)
                sd = sideHpf[(size_t) st].process (sd);
            sd *= sideGain;
            l = m + sd;
            r = m - sd;
        }

        gainSmoothed += gainStep;
        l *= gainSmoothed;
        r *= gainSmoothed;

        if (settings.limiterOn)
        {
            l *= limDrive;
            r *= limDrive;
        }
        if (settings.limiterOn || settings.masterMode)
            processLimiter (l, r);

        left[i] = l;
        right[i] = r;
    }

    grMeter.store (grPeak, std::memory_order_relaxed);
    limMeter.store (limitReductionPeak, std::memory_order_relaxed);
}

} // namespace mixpal
