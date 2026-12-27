#include "ResonatorBank.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace crystals
{

namespace
{
    constexpr double kPi = 3.14159265358979323846;

    // Cuánto debe amortiguarse un filtro para que su resonancia caiga 60 dB en 'decay' segundos.
    // ln(1000) / pi = 2.1987
    inline double dampingFor (double freqHz, double decaySeconds) noexcept
    {
        const double k = 2.198735 / (freqHz * decaySeconds);
        return std::min (1.99, std::max (2.0e-5, k));
    }

    inline double smoothCoef (double seconds, double sampleRate, int n) noexcept
    {
        return 1.0 - std::exp (-(double) n / (sampleRate * seconds));
    }

    // Peso de los formantes de una vocal "a" (picos cerca de 700 Hz, 1220 Hz y 2600 Hz)
    inline double vowelWeight (double f) noexcept
    {
        auto peak = [f] (double centre, double amp)
        {
            const double d = std::log2 (std::max (f, 1.0) / centre);
            return amp * std::exp (-d * d / 0.12);
        };
        return 0.12 + peak (700.0, 1.0) + peak (1220.0, 0.7) + peak (2600.0, 0.3);
    }

    // La cuerda (Karplus-Strong) usa un pasabajos de un polo en el lazo (los agudos se apagan antes).
    // Su corte es ~5.3 kHz (como siempre) pero nunca menos de 12 veces la nota: en las notas agudas
    // un corte fijo se comía la fundamental y la cuerda casi no sonaba.
    inline double combDampFor (double f0, double sampleRate) noexcept
    {
        const double fc = std::min (0.45 * sampleRate, std::max (5300.0, 12.0 * f0));
        return 1.0 - std::exp (-2.0 * kPi * fc / sampleRate);
    }
}

ResonatorBank::ResonatorBank()
{
    // Cada voz recibe velocidades de "drift" distintas (determinista, sin azar real),
    // para que las notas se muevan de forma independiente y orgánica.
    std::uint32_t seed = 0x1234abcdu;
    auto rnd = [&seed]() noexcept
    {
        seed = seed * 1664525u + 1013904223u;
        return (double) (seed >> 8) / 16777216.0;
    };

    for (auto& v : voices)
    {
        v.driftRate1  = 0.05 + 0.25 * rnd();
        v.driftRate2  = 0.02 + 0.11 * rnd();
        v.driftPhase1 = rnd();
        v.driftPhase2 = rnd();
    }

    prepare (44100.0);
}

void ResonatorBank::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 1000.0 ? newSampleRate : 44100.0;

    // Memoria de las cuerdas: alcanza para la nota más grave con Shift en -12 (~16 Hz)
    const std::size_t combSize = (std::size_t) (sampleRate / 14.0) + 8;
    for (auto& v : voices)
        for (auto& c : v.comb)
            c.buf.assign (combSize, 0.0f);

    reset();
}

void ResonatorBank::clearVoice (Voice& v) noexcept
{
    v.gain = 0.0;
    for (auto& ch : v.p)
        for (auto& p : ch)
            p.ic1 = p.ic2 = 0.0;
    for (auto& c : v.comb)
    {
        std::fill (c.buf.begin(), c.buf.end(), 0.0f);
        c.pos = 0;
        c.lp = 0.0;
        c.apX1 = c.apY1 = 0.0;
        c.hpX1 = c.hpY1 = 0.0;
    }
}

void ResonatorBank::reset()
{
    for (auto& v : voices)
        clearVoice (v);

    for (int i = 0; i < kNumVoices; ++i)
    {
        voiceActive[(std::size_t) i].store (0.0f);
        voiceLevel [(std::size_t) i].store (0.0f);
        voicePitch [(std::size_t) i].store ((float) (kMinNote + i));
    }

    currentType = std::clamp (target.type, 0, (int) ResonanceType::count - 1);
    typeFadeLeft = 0;
    firstChunk = true;
}

int ResonatorBank::partialsFor (int type, double f0, std::array<PartialSpec, kMaxPartials>& out) const noexcept
{
    int n = 0;
    auto add = [&] (double ratio, double gain, double decayScale)
    {
        if (n < kMaxPartials) out[(std::size_t) n++] = { ratio, gain, decayScale };
    };

    switch ((ResonanceType) type)
    {
        case ResonanceType::saw:
            for (int k = 1; k <= 6; ++k) add (k, 1.0 / k, 1.0 / (1.0 + 0.25 * (k - 1)));
            break;
        case ResonanceType::square:
            for (int k = 1; k <= 9; k += 2) add (k, 1.0 / k, 1.0 / (1.0 + 0.15 * (k - 1)));
            break;
        case ResonanceType::bell:
            add (1.0, 1.0, 1.0); add (2.756, 0.6, 0.8); add (5.404, 0.45, 0.6); add (8.933, 0.3, 0.45); add (13.34, 0.2, 0.35);
            break;
        case ResonanceType::sub:
            add (0.5, 0.8, 1.2); add (1.0, 1.0, 1.0); add (2.0, 0.35, 0.8);
            break;
        case ResonanceType::vowel:
            for (int k = 1; k <= 8; ++k) add (k, vowelWeight (f0 * k) / std::sqrt ((double) k), 1.0 / (1.0 + 0.1 * (k - 1)));
            break;
        case ResonanceType::string:
            return 0;                                         // la cuerda usa su propio resonador
        case ResonanceType::glass:
        case ResonanceType::count:
        default:
            add (1.0, 1.0, 1.0);
            break;
    }

    // Misma energía total que un solo parcial, para que todos los tipos suenen a un volumen parecido
    double e = 0.0;
    for (int k = 0; k < n; ++k) e += out[(std::size_t) k].gain * out[(std::size_t) k].gain;
    const double norm = e > 0.0 ? 1.0 / std::sqrt (e) : 1.0;
    for (int k = 0; k < n; ++k) out[(std::size_t) k].gain *= norm;
    return n;
}

void ResonatorBank::process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept
{
    numChannels = std::min (numChannels, kMaxChannels);

    int pos = 0;
    while (pos < numSamples)
    {
        const int n = std::min (kChunkSize, numSamples - pos);
        processChunk (in, out, numChannels, pos, n);
        pos += n;
    }
}

// Al cambiar las notas: cada nota nueva parte desde la nota anterior más cercana y se desliza a la suya
void ResonatorBank::startGlide (int lowNote, int highNote) noexcept
{
    const std::uint16_t newMask = target.noteMask;
    const bool glide = target.glideSeconds > 0.0005f && prevMask != 0;

    for (int vi = 0; vi < kNumVoices; ++vi)
    {
        const int note = kMinNote + vi;
        const bool nowWanted = ((newMask >> (note % 12)) & 1) != 0 && note >= lowNote && note <= highNote;
        const bool wasWanted = ((prevMask >> (note % 12)) & 1) != 0 && note >= lowNote && note <= highNote;
        auto& v = voices[(std::size_t) vi];

        if (! nowWanted || wasWanted)
            continue;

        v.glideOffset = 0.0;
        if (! glide)
            continue;

        int best = 999;
        for (int d = 1; d <= 12 && best == 999; ++d)
            for (int sgn : { -1, 1 })
            {
                const int other = note + sgn * d;
                if (other >= lowNote && other <= highNote && ((prevMask >> (((other % 12) + 12) % 12)) & 1) != 0)
                {
                    best = sgn * d;
                    break;
                }
            }
        if (best != 999)
            v.glideOffset = (double) best;
    }
    prevMask = newMask;
}

void ResonatorBank::processChunk (const float* const* in, float* const* out, int numChannels, int start, int n) noexcept
{
    // ---------------------------------------------------------------- 1. Suavizar parámetros
    const double decayClamped = std::min (8.0, std::max (0.02, (double) target.decaySeconds));
    const double logDecayTarget = std::log (decayClamped);

    if (firstChunk)
    {
        curLogDecay = logDecayTarget;
        curShift  = target.shiftSemitones;
        curDrift  = target.drift;
        curSpread = target.spread;
        curTilt   = target.tiltDbPerOctave;
        firstChunk = false;
    }
    else
    {
        const double c = smoothCoef (0.030, sampleRate, n);   // ~30 ms
        curLogDecay += (logDecayTarget - curLogDecay) * c;
        curShift    += ((double) target.shiftSemitones  - curShift)  * c;
        curDrift    += ((double) target.drift           - curDrift)  * c;
        curSpread   += ((double) target.spread          - curSpread) * c;
        curTilt     += ((double) target.tiltDbPerOctave - curTilt)   * c;
    }

    // Cambio de tipo: este bloque termina el tipo viejo con un fundido de salida;
    // el siguiente arranca el nuevo desde cero (las voces suben solas, sin clic).
    const int requestedType = std::clamp (target.type, 0, (int) ResonanceType::count - 1);
    const bool switching = requestedType != currentType;
    const int type = currentType;

    const double decay = std::exp (curLogDecay);
    const double chunkSeconds = (double) n / sampleRate;
    const double nyquistLimit = 0.45 * sampleRate;
    const double levelRelease = std::exp (-chunkSeconds / 0.25);
    const double invN = 1.0 / (double) n;

    const int lowNote  = std::min (target.lowNote, target.highNote);
    const int highNote = std::max (target.lowNote, target.highNote);

    if (target.noteMask != prevMask)
        startGlide (lowNote, highNote);
    // El glide avanza de forma exponencial: llega (~98%) en el tiempo elegido
    const double glideCoef = target.glideSeconds > 0.0005f
                                 ? std::exp (-chunkSeconds / (0.25 * (double) target.glideSeconds)) : 0.0;

    for (int c = 0; c < numChannels; ++c)
        std::fill_n (acc[c].begin(), n, 0.0);

    std::array<double, kChunkSize> vbuf {};
    std::array<PartialSpec, kMaxPartials> specs {};

    // ---------------------------------------------------------------- 2. Voz por voz
    for (int vi = 0; vi < kNumVoices; ++vi)
    {
        Voice& v = voices[(std::size_t) vi];
        const int note = kMinNote + vi;
        const int pitchClass = note % 12;

        const bool wanted = ((target.noteMask >> pitchClass) & 1) != 0
                            && note >= lowNote && note <= highNote;

        // Movimiento lento de afinación (suma de dos oscilaciones lentas)
        v.driftPhase1 += v.driftRate1 * chunkSeconds;
        v.driftPhase2 += v.driftRate2 * chunkSeconds;
        v.driftPhase1 -= std::floor (v.driftPhase1);
        v.driftPhase2 -= std::floor (v.driftPhase2);

        const double wobble = 0.65 * std::sin (2.0 * kPi * v.driftPhase1)
                            + 0.35 * std::sin (2.0 * kPi * v.driftPhase2);
        const double driftSemis = curDrift * 0.30 * wobble;            // hasta +-30 centésimas

        v.glideOffset *= glideCoef;
        if (std::abs (v.glideOffset) < 1.0e-4)
            v.glideOffset = 0.0;
        const double centrePitch = (double) note + curShift + driftSemis + v.glideOffset;
        const double centreFreq  = 440.0 * std::exp2 ((centrePitch - 69.0) / 12.0);

        const bool audible = wanted && centreFreq < nyquistLimit && centreFreq > 8.0;

        // Peso por inclinación (tilt) según la altura de la nota
        double targetGain = 0.0;
        if (audible)
        {
            const double db = std::min (24.0, std::max (-24.0, curTilt * std::log2 (centreFreq / 1000.0)));
            targetGain = std::pow (10.0, db / 20.0);
        }

        // Voz apagada del todo: no gastar CPU y dejarla limpia para cuando vuelva
        if (targetGain <= 0.0 && v.gain < 1.0e-6)
        {
            v.gain = 0.0;
            for (auto& ch : v.p)
                for (auto& pt : ch)
                    pt.ic1 = pt.ic2 = 0.0;
            if (v.comb[0].lp != 0.0 || v.comb[1].lp != 0.0)      // la cuerda solo se limpia si tenía algo
                clearVoice (v);

            voiceActive[(std::size_t) vi].store (0.0f, std::memory_order_relaxed);
            const float prev = voiceLevel[(std::size_t) vi].load (std::memory_order_relaxed);
            voiceLevel[(std::size_t) vi].store ((float) (prev * levelRelease), std::memory_order_relaxed);
            continue;
        }

        const double g0 = v.gain;
        const double g1 = targetGain;
        const double gStep = (g1 - g0) * invN;
        const int np = partialsFor (type, centreFreq, specs);

        double energy = 0.0;

        for (int c = 0; c < numChannels; ++c)
        {
            // Desafinación opuesta en L y R (solo si hay dos canales)
            const double spreadSemis = (numChannels > 1 ? (c == 0 ? -1.0 : 1.0) : 0.0) * curSpread * 0.20;
            const double freq = 440.0 * std::exp2 ((centrePitch + spreadSemis - 69.0) / 12.0);
            const float* x = in[c] + start;

            std::fill_n (vbuf.begin(), n, 0.0);

            if (type == (int) ResonanceType::string)
            {
                // ---- Cuerda: línea de retardo de un periodo, con pérdida por periodo según el decay.
                // Afinación exacta en todas las notas: el retardo total del lazo (línea entera + pasa todo
                // de Thiran para la fracción + retardo de fase del pasabajos) se calcula a la frecuencia de
                // la nota. Antes se usaba el retardo del pasabajos en graves y las notas agudas quedaban
                // hasta ~85 centésimas abajo. El decay también se corrige por lo que atenúa el pasabajos.
                Comb& cb = v.comb[(std::size_t) c];
                const int size = (int) cb.buf.size();
                const double f = std::min (freq, nyquistLimit);
                const double w = 2.0 * kPi * f / sampleRate;
                const double damp = combDampFor (f, sampleRate);
                const double b = 1.0 - damp;
                const double lpDelay = std::atan2 (b * std::sin (w), 1.0 - b * std::cos (w)) / w;
                const double lpMag = damp / std::sqrt (1.0 - 2.0 * b * std::cos (w) + b * b);
                // Pasa altos suave dentro del lazo (f/8): sin él, la "nota 0 Hz" del lazo (DC) quedaba
                // sonando mucho más que la nota. Su adelanto de fase también entra en la afinación.
                const double R = std::exp (-2.0 * kPi * std::max (5.0, f / 8.0) / sampleRate);
                const std::complex<double> zi = std::polar (1.0, -w);
                const std::complex<double> hpH = (1.0 - zi) / (1.0 - R * zi);
                const double hpDelay = -std::arg (hpH) / w;
                const double loopMag = lpMag * std::abs (hpH);
                const double rest = sampleRate / f - lpDelay - hpDelay;       // línea + pasa todo
                const int di = std::clamp ((int) std::floor (rest - 0.5), 1, size - 3);
                const double frac = std::clamp (rest - di, 0.05, 1.95);      // ~[0.5, 1.5): pasa todo estable
                const double th = 0.5 * w * (1.0 - frac);
                const double eta = std::sin (th) / std::sin (w - th);          // retardo de fase exacto a la frecuencia
                const double fb = std::min (0.99999, std::pow (10.0, -3.0 / (f * decay)) / loopMag);
                const double inGain = 1.0 - fb * loopMag;                      // ganancia 1 en la nota
                double lp = cb.lp, apX1 = cb.apX1, apY1 = cb.apY1, hpX1 = cb.hpX1, hpY1 = cb.hpY1;
                int pos = cb.pos;

                for (int i = 0; i < n; ++i)
                {
                    int r0 = pos - di;     if (r0 < 0) r0 += size;
                    const double xd = cb.buf[(std::size_t) r0];
                    const double yd = eta * xd + apX1 - eta * apY1;
                    apX1 = xd; apY1 = yd;
                    lp += damp * (yd - lp);
                    const double hp = lp - hpX1 + R * hpY1;
                    hpX1 = lp; hpY1 = hp;
                    const double y = inGain * (double) x[i] + fb * hp;
                    cb.buf[(std::size_t) pos] = (float) y;
                    pos = pos + 1 == size ? 0 : pos + 1;
                    vbuf[(std::size_t) i] = y;
                }
                cb.lp = lp;
                cb.apX1 = apX1; cb.apY1 = apY1;
                cb.hpX1 = hpX1; cb.hpY1 = hpY1;
                cb.pos = pos;
            }
            else
            {
                // ---- Parciales: un pasabanda TPT por parcial (estable al modular)
                for (int k = 0; k < np; ++k)
                {
                    Partial& s = v.p[(std::size_t) c][(std::size_t) k];
                    const PartialSpec& ps = specs[(std::size_t) k];
                    const double pf = freq * ps.ratio;
                    if (pf >= nyquistLimit || pf < 8.0 || ps.gain <= 0.0)
                    {
                        s.ic1 = s.ic2 = 0.0;
                        continue;
                    }

                    const double g = std::tan (kPi * pf / sampleRate);
                    const double kd = dampingFor (pf, decay * ps.decayScale);
                    const double a1 = 1.0 / (1.0 + g * (g + kd));
                    const double a2 = g * a1;
                    const double a3 = g * a2;
                    const double out = kd * ps.gain;          // pasabanda con ganancia 'gain' en su centro
                    double ic1 = s.ic1, ic2 = s.ic2;

                    for (int i = 0; i < n; ++i)
                    {
                        const double v3 = (double) x[i] - ic2;
                        const double v1 = a1 * ic1 + a2 * v3;
                        const double v2 = ic2 + a2 * ic1 + a3 * v3;
                        ic1 = 2.0 * v1 - ic1;
                        ic2 = 2.0 * v2 - ic2;
                        vbuf[(std::size_t) i] += out * v1;
                    }
                    s.ic1 = ic1;
                    s.ic2 = ic2;
                }
            }

            double gain = g0;
            double* a = acc[c].data();
            for (int i = 0; i < n; ++i)
            {
                const double y = gain * vbuf[(std::size_t) i];
                a[i] += y;
                energy += y * y;
                gain += gStep;
            }
        }

        v.gain = (g1 < 1.0e-9) ? 0.0 : g1;

        // Datos para el dibujo del espectro
        const float rms = (float) std::sqrt (energy * invN / (double) numChannels);
        const float prev = voiceLevel[(std::size_t) vi].load (std::memory_order_relaxed);
        voiceLevel [(std::size_t) vi].store (std::max (rms, (float) (prev * levelRelease)), std::memory_order_relaxed);
        voicePitch [(std::size_t) vi].store ((float) centrePitch, std::memory_order_relaxed);
        voiceActive[(std::size_t) vi].store (targetGain > 0.0 ? 1.0f : 0.0f, std::memory_order_relaxed);
    }

    // ---------------------------------------------------------------- 3. Cambio de tipo (fundido de ~10 ms)
    if (switching)
    {
        const int total = std::max (1, (int) (0.010 * sampleRate));
        if (typeFadeLeft <= 0)
            typeFadeLeft = total;

        for (int c = 0; c < numChannels; ++c)
            for (int i = 0; i < n; ++i)
                acc[c][(std::size_t) i] *= std::max (0.0, (double) (typeFadeLeft - i - 1) / (double) total);

        typeFadeLeft -= n;
        if (typeFadeLeft <= 0)
        {
            typeFadeLeft = 0;
            currentType = requestedType;
            for (auto& v : voices)
                clearVoice (v);
        }
    }
    else
        typeFadeLeft = 0;

    // ---------------------------------------------------------------- 4. Salida
    bool healthy = true;

    for (int c = 0; c < numChannels; ++c)
    {
        float* o = out[c] + start;
        const double* a = acc[c].data();

        for (int i = 0; i < n; ++i)
            o[i] = (float) a[i];

        const double last = a[n - 1];
        if (! (last > -1.0e6 && last < 1.0e6))     // también detecta NaN
            healthy = false;
    }

    if (! healthy)
    {
        // Seguro anti-desastres: si algo se descontrolara, silencio y reinicio limpio.
        for (int c = 0; c < numChannels; ++c)
            std::fill_n (out[c] + start, n, 0.0f);

        reset();
    }
}

} // namespace crystals
