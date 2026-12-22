#include "Synth.h"

#include <algorithm>
#include <cmath>

namespace mirror
{

namespace
{
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kTwoPi = 2.0f * kPi;

    inline float lerp (float a, float b, float t) noexcept { return a + (b - a) * t; }

    inline float noteHz (float note) noexcept { return 440.0f * std::exp2 ((note - 69.0f) / 12.0f); }

    inline float whiteNoise (std::uint32_t& s) noexcept
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (float) (s & 0xffffff) / (float) 0x800000 - 1.0f;   // -1..1
    }

    // Varianza del ruido uniforme -1..1 es 1/3: se compensa para tener varianza 1
    constexpr float kUniformToUnit = 1.7320508f;

    // Capacidad del buffer entre el vocoder y el remuestreador
    constexpr int kRingSize = 2 * Synth::kMaxFft + 64;

    // Paneo por balance: al centro ambos canales a 1 (un sonido mono queda igual al original)
    inline float panLeft (float pan) noexcept  { return std::min (1.0f, 1.0f - pan); }
    inline float panRight (float pan) noexcept { return std::min (1.0f, 1.0f + pan); }

    // Inclinación de brillo, limitada a +12 dB para que no se dispare
    inline float tiltGain (float freq, float exponent) noexcept
    {
        return exponent == 0.0f ? 1.0f : std::min (4.0f, std::pow (std::max (freq, 20.0f) / 1000.0f, exponent));
    }

    inline float hermite (float y0, float y1, float y2, float y3, float t) noexcept
    {
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    inline float wrapPhase (float p) noexcept
    {
        if (p > kPi || p < -kPi)
            p -= kTwoPi * std::floor ((p + kPi) / kTwoPi);
        return p;
    }
}

Synth::Synth()
{
    for (int size = 256; size <= kMaxFft; size *= 2)
        ffts.push_back (std::make_unique<Fft> (size));
}

const Fft* Synth::fftFor (int size) const noexcept
{
    for (const auto& f : ffts)
        if (f->size() == size)
            return f.get();
    return nullptr;
}

void Synth::prepare (double sampleRate)
{
    sr = sampleRate;

    const size_t osc = (size_t) (kMaxUnison * kMaxPartials);
    const size_t bins = (size_t) (kMaxFft / 2 + 1);

    for (auto& v : voices)
    {
        v.oscC.assign (osc, 1.0f);
        v.oscS.assign (osc, 0.0f);
        v.oscAmp.assign (osc, 0.0f);
        v.envFreq.assign ((size_t) kMaxPartials, 0.0f);
        v.envAmp.assign ((size_t) kMaxPartials, 0.0f);
        for (auto& layer : v.layers)
        {
            layer.phases.assign (bins, 0.0f);
            layer.acc.assign ((size_t) kMaxFft, 0.0f);
            layer.ring.assign ((size_t) kRingSize, 0.0f);
        }
        v.active = false;
    }

    specRe.assign ((size_t) kMaxFft, 0.0f);
    specIm.assign ((size_t) kMaxFft, 0.0f);
    synthWindow.assign ((size_t) kMaxFft, 0.0f);
    tiltTable.assign (bins, 1.0f);
    tmp.assign ((size_t) kBlock, 0.0f);
    tmp2.assign ((size_t) kBlock, 0.0f);
    vL.assign ((size_t) kMaxFft, 0.0f);
    vR.assign ((size_t) kMaxFft, 0.0f);
    cachedBright = 1e9f;
}

void Synth::setModel (const Model* m) noexcept
{
    model = m;
    for (auto& v : voices)
        v.active = false;
    heldCount = 0;
    cachedBright = 1e9f;

    if (model != nullptr && model->engine == Engine::Spectral)
    {
        const int n = model->fftSize;
        for (int i = 0; i < n; ++i)
            synthWindow[(size_t) i] = 0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) n);
    }
}

//==============================================================================
float Synth::targetLogRatioFor (int note) const noexcept
{
    if (model == nullptr)
        return 0.0f;

    const float played = (float) note + params.transpose;

    if (params.rootNote >= 0)
        return (played - (float) params.rootNote) / 12.0f;

    // Automática: afina exacto a la nota (corrige si el sample estaba algo desafinado)
    return std::log2 (noteHz (played) / (float) model->rootHz);
}

void Synth::startVoice (Voice& v, int note, float velocity) noexcept
{
    const float vel = std::clamp (velocity, 0.0f, 1.0f);

    v.active = true;
    v.note = note;
    v.velGain = 1.0f - params.velocity + params.velocity * vel * vel;
    v.age = ++ageCounter;
    v.held = true;
    v.pedal = false;
    v.stage = Stage::Attack;
    v.env = 0.0f;
    v.stealing = false;
    v.stealGain = 1.0f;
    v.dir = 1;
    v.endFade = 1.0f;
    v.firstBlock = true;
    v.rng = 0x9e3779b9u ^ (std::uint32_t) (ageCounter * 2654435761u) ^ (std::uint32_t) note;

    const double dur = model->duration;
    v.pos = std::clamp ((double) params.start, 0.0, 0.999) * dur;

    v.targetLogRatio = targetLogRatioFor (note);
    v.logRatio = (params.glide > 0.0005f && lastNote >= 0) ? lastLogRatio : v.targetLogRatio;

    // Fases iniciales aleatorias (suena natural y evita picos)
    for (size_t i = 0; i < v.oscC.size(); ++i)
    {
        const float ph = (whiteNoise (v.rng) + 1.0f) * kPi;
        v.oscC[i] = std::cos (ph);
        v.oscS[i] = std::sin (ph);
        v.oscAmp[i] = 0.0f;
    }
    std::fill (v.svf.begin(), v.svf.end(), 0.0f);
    std::fill (v.noiseGain.begin(), v.noiseGain.end(), 0.0f);

    if (model->engine == Engine::Spectral)
    {
        const int n = model->fftSize;
        const int hop = n / 4;
        for (int u = 0; u < kMaxUnison; ++u)
        {
            auto& layer = v.layers[(size_t) u];
            std::fill (layer.acc.begin(), layer.acc.begin() + n, 0.0f);
            layer.ring[0] = 0.0f;           // una muestra de historia para la interpolación
            layer.ringStart = 0;
            layer.ringCount = 1;
            layer.readPos = 1.0;
            layer.dir = 1;
            layer.lastFrame = -1;
            layer.resetPhase = true;
            layer.preroll = 3;
            // El primer cuadro se centra un salto antes del inicio: así se reconstruye exacto desde el inicio
            const double ratio = layerRatio (v, u);
            layer.specPos = v.pos - (double) hop / model->sourceRate * params.speed / ratio;
        }
    }

    lastNote = note;
    lastLogRatio = v.targetLogRatio;
}

void Synth::noteOn (int note, float velocity) noexcept
{
    if (model == nullptr || velocity <= 0.0f)
    {
        noteOff (note);
        return;
    }

    if (heldCount < (int) heldStack.size())
        heldStack[(size_t) heldCount++] = note;

    const int poly = std::clamp (params.voices, 1, kMaxVoices);

    // Mono legato: si ya hay una nota apretada, solo se cambia la altura
    if (poly == 1)
    {
        for (auto& v : voices)
            if (v.active && v.held && ! v.stealing)
            {
                v.note = note;
                v.targetLogRatio = targetLogRatioFor (note);
                if (params.glide <= 0.0005f)
                    v.logRatio = v.targetLogRatio;
                lastNote = note;
                lastLogRatio = v.targetLogRatio;
                return;
            }
    }

    int activeCount = 0;
    Voice* free = nullptr;
    for (auto& v : voices)
    {
        if (v.active)
            ++activeCount;
        else if (free == nullptr)
            free = &v;
    }

    if (free != nullptr && activeCount < poly)
    {
        startVoice (*free, note, velocity);
        return;
    }

    // Robar: la que está soltándose más baja, o si no, la más antigua
    Voice* victim = nullptr;
    for (auto& v : voices)
        if (v.active && ! v.stealing && v.stage == Stage::Release && (victim == nullptr || v.env < victim->env))
            victim = &v;

    if (victim == nullptr)
        for (auto& v : voices)
            if (v.active && ! v.stealing && (victim == nullptr || v.age < victim->age))
                victim = &v;

    if (victim == nullptr)
        return;

    victim->stealing = true;
    victim->pendingNote = note;
    victim->pendingVel = velocity;
}

void Synth::releaseVoice (Voice& v) noexcept
{
    if (v.stage != Stage::Idle && v.stage != Stage::Release)
        v.stage = Stage::Release;
}

void Synth::noteOff (int note) noexcept
{
    for (int i = 0; i < heldCount; ++i)
        if (heldStack[(size_t) i] == note)
        {
            for (int j = i; j + 1 < heldCount; ++j)
                heldStack[(size_t) j] = heldStack[(size_t) j + 1];
            --heldCount;
            break;
        }

    const int poly = std::clamp (params.voices, 1, kMaxVoices);

    for (auto& v : voices)
    {
        if (! v.active || v.note != note || ! v.held)
            continue;

        if (v.stealing)
        {
            if (v.pendingNote == note)
                v.pendingVel = 0.0f;
            continue;
        }

        // Mono: volver a la nota anterior que siga apretada
        if (poly == 1 && heldCount > 0)
        {
            const int back = heldStack[(size_t) heldCount - 1];
            v.note = back;
            v.targetLogRatio = targetLogRatioFor (back);
            if (params.glide <= 0.0005f)
                v.logRatio = v.targetLogRatio;
            continue;
        }

        v.held = false;
        if (pedalDown)
            v.pedal = true;
        else
            releaseVoice (v);
    }
}

void Synth::allNotesOff() noexcept
{
    heldCount = 0;
    for (auto& v : voices)
        if (v.active)
        {
            v.held = false;
            v.pedal = false;
            releaseVoice (v);
        }
}

void Synth::setSustainPedal (bool down) noexcept
{
    pedalDown = down;
    if (! down)
        for (auto& v : voices)
            if (v.active && v.pedal)
            {
                v.pedal = false;
                releaseVoice (v);
            }
}

//==============================================================================
float Synth::nextEnvelope (Voice& v) noexcept
{
    switch (v.stage)
    {
        case Stage::Attack:
        {
            v.env += 1.0f / (std::max (0.0005f, params.attack) * (float) sr);
            if (v.env >= 1.0f)
            {
                v.env = 1.0f;
                v.stage = Stage::Decay;
            }
            break;
        }
        case Stage::Decay:
        {
            const float coef = std::exp (-5.0f / (std::max (0.001f, params.decay) * (float) sr));
            v.env = params.sustain + (v.env - params.sustain) * coef;
            if (std::abs (v.env - params.sustain) < 1e-4f)
            {
                v.env = params.sustain;
                v.stage = Stage::Sustain;
            }
            break;
        }
        case Stage::Sustain:
            v.env += (params.sustain - v.env) * 0.001f;     // sigue cambios del knob suavemente
            break;
        case Stage::Release:
        {
            const float coef = std::exp (-5.0f / (std::max (0.002f, params.release) * (float) sr));
            v.env *= coef;
            if (v.env < 1e-4f)
            {
                v.env = 0.0f;
                v.stage = Stage::Idle;
            }
            break;
        }
        case Stage::Idle:
        default:
            break;
    }
    return v.env;
}

float Synth::layerRatio (const Voice& v, int layer) const noexcept
{
    const int U = std::clamp (params.unison, 1, kMaxUnison);
    const float spread = U > 1 ? ((float) layer / (float) (U - 1)) * 2.0f - 1.0f : 0.0f;
    return std::exp2 (v.logRatio + bend / 12.0f + spread * params.detune / 1200.0f);
}

double Synth::endSeconds() const noexcept
{
    const double dur = model->duration;
    const double s = std::clamp ((double) params.start, 0.0, 0.999) * dur;
    return std::clamp (std::max ((double) params.end * dur, s + 0.01), 0.0, dur);
}

bool Synth::advancePosition (int& dir, double& pos, double delta) const noexcept
{
    const double dur = model->duration;
    const double endSec = endSeconds();
    pos += delta * dir;

    if (params.loop == LoopMode::Off)
        return pos < endSec;

    double a = std::clamp ((double) params.loopStart, 0.0, 1.0) * dur;
    double b = std::clamp ((double) params.loopEnd, 0.0, 1.0) * dur;
    if (b < a)
        std::swap (a, b);
    b = std::min (b, endSec);                 // el loop no pasa del End
    a = std::min (a, std::max (0.0, b - 0.01));
    b = std::max (b, a + 0.01);
    b = std::min (b, dur);
    const double len = b - a;
    if (len <= 0.0)
        return pos < dur;

    if (params.loop == LoopMode::Forward)
    {
        if (pos >= b)
            pos = a + std::fmod (pos - a, len);
    }
    else
    {
        if (dir > 0 && pos >= b)
        {
            pos = b - (pos - b);
            dir = -1;
        }
        else if (dir < 0 && pos <= a)
        {
            pos = a + (a - pos);
            dir = 1;
        }
        pos = std::clamp (pos, a, b);
    }
    return true;
}

//==============================================================================
void Synth::render (float* left, float* right, int numSamples) noexcept
{
    std::fill (left, left + numSamples, 0.0f);
    std::fill (right, right + numSamples, 0.0f);

    if (model == nullptr)
        return;

    for (auto& v : voices)
        if (v.active)
            renderVoice (v, left, right, numSamples);
}

void Synth::renderVoice (Voice& v, float* left, float* right, int numSamples) noexcept
{
    int done = 0;
    while (done < numSamples && v.active)
    {
        const int n = std::min (kBlock, numSamples - done);
        std::fill (vL.begin(), vL.begin() + n, 0.0f);
        std::fill (vR.begin(), vR.begin() + n, 0.0f);

        // Glide (aproximación exponencial)
        if (params.glide > 0.0005f)
        {
            const float a = std::exp (-(float) n / (params.glide * 0.25f * (float) sr));
            v.logRatio = v.targetLogRatio + (v.logRatio - v.targetLogRatio) * a;
        }
        else
        {
            v.logRatio = v.targetLogRatio;
        }

        bool alive = true;
        if (model->engine == Engine::Additive)
            renderAdditive (v, vL.data(), vR.data(), n);
        else
            renderSpectral (v, vL.data(), vR.data(), n);

        if (model->engine == Engine::Additive)
            alive = advancePosition (v.dir, v.pos, (double) params.speed * n / sr);
        else
            alive = v.layers[0].specPos < endSeconds() + (double) model->fftSize / model->sourceRate
                    || params.loop != LoopMode::Off;

        // Fundido corto (15 ms) al acercarse al End, para que no haga clic
        float fadeTarget = 1.0f;
        if (params.loop == LoopMode::Off && params.speed > 0.001f)
        {
            const double remaining = (endSeconds() - v.pos) / params.speed;
            fadeTarget = (float) std::clamp (remaining / 0.015, 0.0, 1.0);
        }
        const float fadeStep = (fadeTarget - v.endFade) / (float) n;

        const float out = params.gain * v.velGain;
        for (int i = 0; i < n; ++i)
        {
            v.endFade += fadeStep;
            float g = nextEnvelope (v) * out * v.endFade;
            if (v.stealing)
            {
                v.stealGain -= 1.0f / (0.004f * (float) sr);
                g *= std::max (0.0f, v.stealGain);
            }
            left[done + i] += vL[(size_t) i] * g;
            right[done + i] += vR[(size_t) i] * g;
        }

        done += n;

        if (v.stealing && v.stealGain <= 0.0f)
        {
            if (v.pendingVel > 0.0f)
                startVoice (v, v.pendingNote, v.pendingVel);
            else
                v.active = false;
            continue;
        }

        if (! alive || v.stage == Stage::Idle)
            v.active = false;
    }
}

//==============================================================================
void Synth::renderAdditive (Voice& v, float* left, float* right, int n) noexcept
{
    const Model& m = *model;
    const int P = std::min (m.numPartials, kMaxPartials);
    const int B = std::min (m.numBands, kMaxBands);

    // Cuadro actual (interpolado)
    const double fp = std::clamp (m.frameAt (v.pos), 0.0, (double) (m.numFrames - 1));
    const int i0 = (int) fp;
    const int i1 = std::min (i0 + 1, m.numFrames - 1);
    const float fr = (float) (fp - i0);

    const float* f0a = m.partFreq.data() + (size_t) i0 * (size_t) m.numPartials;
    const float* f1a = m.partFreq.data() + (size_t) i1 * (size_t) m.numPartials;
    const float* a0a = m.partAmp.data() + (size_t) i0 * (size_t) m.numPartials;
    const float* a1a = m.partAmp.data() + (size_t) i1 * (size_t) m.numPartials;

    const float f0Now = lerp (m.f0[(size_t) i0], m.f0[(size_t) i1], fr);
    const float flatK = (params.flatPitch && m.pitched && f0Now > 1.0f) ? (float) m.rootHz / f0Now : 1.0f;
    const float root = (float) m.rootHz;
    const float stretch = 1.0f + 0.15f * params.inharm;
    const float formantRatio = std::exp2 (params.formant / 12.0f);
    const bool useEnvelope = params.keepFormants || std::abs (params.formant) > 0.01f;
    const float tiltExp = params.bright / 6.0206f;

    // Envolvente espectral del cuadro: (frecuencia, amplitud) de cada parcial
    for (int k = 0; k < P; ++k)
    {
        v.envFreq[(size_t) k] = lerp (f0a[k], f1a[k], fr);
        v.envAmp[(size_t) k] = lerp (a0a[k], a1a[k], fr);
    }

    auto envelopeAt = [&] (float f) -> float
    {
        if (P == 0)
            return 0.0f;
        if (f <= v.envFreq[0])
            return v.envAmp[0];
        if (f >= v.envFreq[(size_t) P - 1])
            return f > v.envFreq[(size_t) P - 1] * 1.25f ? 0.0f : v.envAmp[(size_t) P - 1];

        int lo = 0, hi = P - 1;
        while (hi - lo > 1)
        {
            const int mid = (lo + hi) / 2;
            if (v.envFreq[(size_t) mid] <= f) lo = mid; else hi = mid;
        }
        const float fa = v.envFreq[(size_t) lo], fb = v.envFreq[(size_t) hi];
        const float t = fb > fa ? (std::log (f / fa) / std::log (fb / fa)) : 0.0f;
        return lerp (v.envAmp[(size_t) lo], v.envAmp[(size_t) hi], std::clamp (t, 0.0f, 1.0f));
    };

    const int U = std::clamp (params.unison, 1, kMaxUnison);
    const float layerNorm = 1.0f / std::sqrt ((float) U);
    const float baseRatio = std::exp2 (v.logRatio + bend / 12.0f);
    const float invN = 1.0f / (float) n;

    // ---- Parciales
    if (params.sines > 0.0001f)
    {
        for (int u = 0; u < U; ++u)
        {
            const float spread = U > 1 ? ((float) u / (float) (U - 1)) * 2.0f - 1.0f : 0.0f;
            const float ratio = baseRatio * std::exp2 (spread * params.detune / 1200.0f);
            const float pan = spread * params.width;
            const float gl = panLeft (pan) * layerNorm * params.sines;
            const float gr = panRight (pan) * layerNorm * params.sines;

            std::fill (tmp.begin(), tmp.begin() + n, 0.0f);

            for (int k = 0; k < P; ++k)
            {
                float fSrc = v.envFreq[(size_t) k] * flatK;
                if (stretch != 1.0f && fSrc > 0.0f)
                    fSrc = root * std::pow (fSrc / root, stretch);

                const float fOut = fSrc * ratio;
                float a = useEnvelope ? envelopeAt ((params.keepFormants ? fOut : fSrc) / formantRatio)
                                      : v.envAmp[(size_t) k];

                if (fOut >= 0.49f * (float) sr || fOut <= 0.0f)
                    a = 0.0f;
                else if (fOut > 0.45f * (float) sr)
                    a *= (0.49f * (float) sr - fOut) / (0.04f * (float) sr);

                if (a > 0.0f)
                    a *= tiltGain (fOut, tiltExp);

                const size_t idx = (size_t) (u * kMaxPartials + k);
                const float aStart = v.firstBlock ? a : v.oscAmp[idx];
                v.oscAmp[idx] = a;

                if (aStart <= 0.0f && a <= 0.0f)
                    continue;

                const float w = kTwoPi * fOut / (float) sr;
                const float cw = std::cos (w), sw = std::sin (w);
                float c = v.oscC[idx], s = v.oscS[idx];
                const float da = (a - aStart) * invN;
                float amp = aStart;

                for (int i = 0; i < n; ++i)
                {
                    tmp[(size_t) i] += s * amp;
                    amp += da;
                    const float nc = c * cw - s * sw;
                    s = c * sw + s * cw;
                    c = nc;
                }

                const float g = 1.5f - 0.5f * (c * c + s * s);     // mantiene el oscilador estable
                v.oscC[idx] = c * g;
                v.oscS[idx] = s * g;
            }

            for (int i = 0; i < n; ++i)
            {
                left[i] += tmp[(size_t) i] * gl;
                right[i] += tmp[(size_t) i] * gr;
            }
        }
    }

    // ---- Ruido filtrado en bandas
    if (params.noise > 0.0001f && B > 0)
    {
        const float* p0 = m.noisePower.data() + (size_t) i0 * (size_t) m.numBands;
        const float* p1 = m.noisePower.data() + (size_t) i1 * (size_t) m.numBands;

        const float shift = (params.keepFormants ? 1.0f : baseRatio) * formantRatio;
        const float theta = params.width * kPi * 0.25f;
        const float ca = std::cos (theta), sa = std::sin (theta);
        const bool stereo = sa > 0.001f;

        std::fill (tmp.begin(), tmp.begin() + n, 0.0f);
        std::fill (tmp2.begin(), tmp2.begin() + n, 0.0f);

        // Ruido blanco compartido por todas las bandas (dos fuentes independientes para el estéreo)
        float nA[kBlock], nB[kBlock];
        for (int i = 0; i < n; ++i)
        {
            nA[i] = whiteNoise (v.rng) * kUniformToUnit;
            nB[i] = stereo ? whiteNoise (v.rng) * kUniformToUnit : 0.0f;
        }

        for (int b = 0; b < B; ++b)
        {
            const float lo = m.bandLo[(size_t) b] * shift;
            const float hi = m.bandHi[(size_t) b] * shift;
            const float fc = std::sqrt (lo * hi);
            const float bw = hi - lo;
            const float power = lerp (p0[b], p1[b], fr);

            float target = 0.0f;
            if (fc < 0.45f * (float) sr && power > 0.0f)
            {
                // Ganancia para que la banda tenga la potencia medida (ancho de banda equivalente = pi/2 * BW)
                target = std::sqrt (power * (float) sr / (kPi * bw)) * params.noise;
                target *= tiltGain (fc, tiltExp);
            }

            const float gStart = v.firstBlock ? target : v.noiseGain[(size_t) b];
            v.noiseGain[(size_t) b] = target;
            if (gStart <= 0.0f && target <= 0.0f)
                continue;

            const float g = std::tan (kPi * std::min (fc, 0.45f * (float) sr) / (float) sr);
            const float k = std::clamp (bw / fc, 0.05f, 4.0f);
            const float a1 = 1.0f / (1.0f + g * (g + k));
            const float a2 = g * a1;
            const float a3 = g * a2;

            float* st = v.svf.data() + (size_t) b * 4;
            const float dg = (target - gStart) * invN;
            float gain = gStart;

            for (int i = 0; i < n; ++i)
            {
                // SVF (TPT) pasa banda, ganancia 1 en el centro
                {
                    const float v3 = nA[i] - st[1];
                    const float v1 = a1 * st[0] + a2 * v3;
                    const float v2 = st[1] + a2 * st[0] + a3 * v3;
                    st[0] = 2.0f * v1 - st[0];
                    st[1] = 2.0f * v2 - st[1];
                    tmp[(size_t) i] += v1 * k * gain;
                }
                if (stereo)
                {
                    const float v3 = nB[i] - st[3];
                    const float v1 = a1 * st[2] + a2 * v3;
                    const float v2 = st[3] + a2 * st[2] + a3 * v3;
                    st[2] = 2.0f * v1 - st[2];
                    st[3] = 2.0f * v2 - st[3];
                    tmp2[(size_t) i] += v1 * k * gain;
                }
                gain += dg;
            }
        }

        for (int i = 0; i < n; ++i)
        {
            left[i] += ca * tmp[(size_t) i] + sa * tmp2[(size_t) i];
            right[i] += ca * tmp[(size_t) i] - sa * tmp2[(size_t) i];
        }
    }

    v.firstBlock = false;
}

//==============================================================================
void Synth::renderSpectral (Voice& v, float* left, float* right, int n) noexcept
{
    const Model& m = *model;
    const int U = std::clamp (params.unison, 1, kMaxUnison);
    const float layerNorm = 1.0f / std::sqrt ((float) U);

    for (int u = 0; u < U; ++u)
    {
        auto& layer = v.layers[(size_t) u];
        const float ratio = layerRatio (v, u);
        const float spread = U > 1 ? ((float) u / (float) (U - 1)) * 2.0f - 1.0f : 0.0f;
        const float pan = spread * params.width;
        const float gl = panLeft (pan) * layerNorm;
        const float gr = panRight (pan) * layerNorm;
        const double step = (double) ratio * m.sourceRate / sr;

        for (int i = 0; i < n; ++i)
        {
            const int idx = (int) layer.readPos;
            int guard = 0;
            while (layer.ringCount < idx + 3 && guard++ < 64)
                synthSpectralFrame (layer, ratio);
            if (layer.ringCount < idx + 3)
                break;

            const float t = (float) (layer.readPos - idx);
            auto at = [&] (int k) { return layer.ring[(size_t) ((layer.ringStart + k) % kRingSize)]; };
            const float y = t == 0.0f ? at (idx) : hermite (at (idx - 1), at (idx), at (idx + 1), at (idx + 2), t);

            left[i] += y * gl;
            right[i] += y * gr;

            layer.readPos += step;
            const int drop = std::min ((int) layer.readPos - 1, layer.ringCount - 1);
            if (drop > 0)
            {
                layer.ringStart = (layer.ringStart + drop) % kRingSize;
                layer.ringCount -= drop;
                layer.readPos -= drop;
            }
        }
    }

    v.pos = std::clamp (v.layers[0].specPos, 0.0, m.duration);
}

void Synth::synthSpectralFrame (Voice::Layer& layer, float ratio) noexcept
{
    const Model& m = *model;
    const int size = m.fftSize;
    const int hop = size / 4;
    const int bins = m.numBins;
    const Fft* fft = fftFor (size);
    if (fft == nullptr)
        return;

    // ---- Cuadro de origen
    const double fi = m.frameAt (layer.specPos);
    const long nearest = (long) std::lround (fi);
    const long f0i = (long) std::floor (fi);
    const float frac = (float) (fi - (double) f0i);
    auto frameOk = [&] (long f) { return f >= 0 && f < m.numFrames; };

    // ¿Cruzamos un ataque? -> se reinician las fases para mantenerlo nítido
    if (frameOk (nearest))
    {
        if (layer.lastFrame >= 0 && nearest != layer.lastFrame)
        {
            const long a = std::min (layer.lastFrame, nearest) + 1, b = std::max (layer.lastFrame, nearest);
            for (long f = a; f <= b; ++f)
                if (frameOk (f) && m.transient[(size_t) f])
                {
                    layer.resetPhase = true;
                    break;
                }
        }
        layer.lastFrame = nearest;
    }

    // ---- Brillo por bin (se calcula una vez por cambio del knob)
    if (params.bright != cachedBright || cachedTiltSize != size)
    {
        cachedBright = params.bright;
        cachedTiltSize = size;
        const float e = params.bright / 6.0206f;
        for (int j = 0; j < bins; ++j)
            tiltTable[(size_t) j] = tiltGain ((float) j * (float) m.sourceRate / (float) size, e);
    }
    const float tiltShift = params.bright == 0.0f ? 1.0f : std::pow (ratio, params.bright / 6.0206f);

    std::fill (specRe.begin(), specRe.begin() + size, 0.0f);
    std::fill (specIm.begin(), specIm.begin() + size, 0.0f);

    // Solo hasta donde, ya transpuesto, quede bajo Nyquist (sin aliasing al remuestrear)
    const double binHz = m.sourceRate / size;
    const int jMax = std::min (bins - 1, (int) (0.5 * sr / ratio / binHz));
    const float hopTime = (float) hop / (float) m.sourceRate;

    const bool haveA = frameOk (f0i), haveB = frameOk (f0i + 1);
    const long near = std::clamp (nearest, 0L, (long) m.numFrames - 1);
    const float* magA = haveA ? m.mag.data() + (size_t) f0i * bins : nullptr;
    const float* magB = haveB ? m.mag.data() + (size_t) (f0i + 1) * bins : nullptr;
    const float* fq = m.instFreq.data() + (size_t) near * bins;
    const float* op = m.phase.data() + (size_t) near * bins;
    const std::uint8_t* pk = m.peak.data() + (size_t) near * bins;
    float* ph = layer.phases.data();

    for (int j = 0; j <= jMax; ++j)
    {
        float mag = lerp (magA != nullptr ? magA[j] : 0.0f, magB != nullptr ? magB[j] : 0.0f, frac);
        if (mag <= 0.0f)
            continue;

        const bool tonal = pk[j] != 0;
        mag *= (tonal ? params.sines : params.noise) * std::min (4.0f, tiltTable[(size_t) j] * tiltShift);

        if (layer.resetPhase)
        {
            ph[j] = op[j];
        }
        else if (m.diffuse && ! tonal)
        {
            // Fase aleatoria: los cuadros se suman sin correlación, x2 compensa la pérdida (Hann, salto N/4)
            ph[j] = (whiteNoise (rng) + 1.0f) * kPi;
            mag *= 2.0f;
        }
        else
        {
            ph[j] = wrapPhase (ph[j] + kTwoPi * fq[j] * hopTime);
        }

        specRe[(size_t) j] = mag * std::cos (ph[j]);
        specIm[(size_t) j] = mag * std::sin (ph[j]);
    }
    layer.resetPhase = false;

    // ---- Espectro simétrico -> tiempo
    specIm[0] = 0.0f;
    specIm[(size_t) size / 2] = 0.0f;
    for (int j = 1; j < size / 2; ++j)
    {
        specRe[(size_t) (size - j)] = specRe[(size_t) j];
        specIm[(size_t) (size - j)] = -specIm[(size_t) j];
    }
    fft->inverse (specRe.data(), specIm.data());

    // Ventana de síntesis y solapamiento (Hann^2 con salto N/4 suma 1.5)
    const float norm = 1.0f / 1.5f;
    for (int i = 0; i < size; ++i)
        layer.acc[(size_t) i] += specRe[(size_t) ((i + size / 2) % size)] * synthWindow[(size_t) i] * norm;

    // Avanzar en el sample: en el dominio del sample, el tiempo corre a speed / ratio
    advancePosition (layer.dir, layer.specPos, (double) hop / m.sourceRate * params.speed / ratio);

    // Entregar "hop" muestras listas al remuestreador
    if (layer.preroll > 0)
    {
        --layer.preroll;
    }
    else
    {
        for (int i = 0; i < hop; ++i)
            layer.ring[(size_t) ((layer.ringStart + layer.ringCount + i) % kRingSize)] = layer.acc[(size_t) i];
        layer.ringCount += hop;
    }

    std::copy (layer.acc.begin() + hop, layer.acc.begin() + size, layer.acc.begin());
    std::fill (layer.acc.begin() + (size - hop), layer.acc.begin() + size, 0.0f);
}

//==============================================================================
int Synth::getPlayheads (float* positions, int maxCount) const noexcept
{
    if (model == nullptr || model->duration <= 0.0)
        return 0;

    int count = 0;
    for (const auto& v : voices)
        if (v.active && count < maxCount)
            positions[count++] = (float) std::clamp (v.pos / model->duration, 0.0, 1.0);
    return count;
}

int Synth::getActiveVoiceCount() const noexcept
{
    int c = 0;
    for (const auto& v : voices)
        if (v.active)
            ++c;
    return c;
}

} // namespace mirror
