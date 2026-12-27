#pragma once

#include "Filters.h"

#include <array>
#include <atomic>
#include <vector>

namespace mixpal
{

constexpr int kEqBands = 7;          // 0 = low shelf, 1..5 = campana, 6 = high shelf
constexpr int kUnmaskSlots = 2;

inline Biquad::Type eqTypeFor (int band)
{
    return band == 0 ? Biquad::Type::LowShelf : (band == kEqBands - 1 ? Biquad::Type::HighShelf : Biquad::Type::Peak);
}

struct EqBand
{
    float freq = 1000.0f, gainDb = 0.0f, q = 1.0f;
    bool operator== (const EqBand& o) const { return freq == o.freq && gainDb == o.gainDb && q == o.q; }
};

// Todo lo que el asistente decide (y el usuario puede retocar) para una pista
struct ChainSettings
{
    bool hpfOn = false;
    float hpfFreq = 30.0f;

    std::array<EqBand, kEqBands> eq {};
    float amount = 1.0f;            // 0..1.5: cuánto se aplica la EQ sugerida

    bool compOn = false;
    float threshold = -18.0f, ratio = 2.0f, attackMs = 10.0f, releaseMs = 120.0f, makeupDb = 0.0f;

    float warmth = 0.0f;            // 0..1 saturación suave

    // Solo en el máster (HUB)
    bool masterMode = false;        // siempre pasa por el retardo del limitador (latencia fija)
    bool widthOn = false;
    float monoBelowHz = 120.0f;     // graves en mono bajo esta frecuencia
    float widthPct = 100.0f;        // ancho del lado (100 = igual)
    bool limiterOn = false;
    float limiterDriveDb = 0.0f;    // ganancia hacia el limitador
    float ceilingDb = -1.0f;
    float trimDb = 0.0f;            // igualación de nivel tras el asistente
    float gainDb = 0.0f;            // nivel de la pista (lo ajusta el HUB)
    bool bypass = false;
};

// Banda dinámica que se abre cuando suena otra pista (choque de frecuencias)
struct UnmaskInput
{
    bool on = false;
    float freq = 100.0f, q = 1.0f, depthDb = 6.0f;
    float keyDb = -120.0f, keyRefDb = -120.0f;     // envolvente de la otra pista en esa zona
};

class TrackChain
{
public:
    void prepare (double sampleRate);
    void reset();
    void process (float* left, float* right, int numSamples, const std::array<UnmaskInput, kUnmaskSlots>& unmask) noexcept;
    void setSettings (const ChainSettings& s) noexcept;

    float getGainReductionDb() const noexcept { return grMeter.load (std::memory_order_relaxed); }
    float getLimiterReductionDb() const noexcept { return limMeter.load (std::memory_order_relaxed); }
    int getLatencySamples() const noexcept { return lookahead; }
    float getUnmaskDb (int slot) const noexcept { return unmaskMeter[(size_t) slot].load (std::memory_order_relaxed); }

    // Respuesta de la EQ (con HPF y amount) para dibujar
    static double responseDb (const ChainSettings& s, double freq, double sampleRate);

private:
    void updateFilters() noexcept;

    double sr = 48000.0;
    ChainSettings settings;
    bool dirty = true;

    std::array<std::array<Biquad, 2>, 2> hpf;                  // [canal][etapa] 24 dB/oct
    std::array<std::array<Biquad, kEqBands>, 2> eq;
    std::array<std::array<Biquad, kUnmaskSlots>, 2> unmaskFilters;
    std::array<float, kUnmaskSlots> unmaskGain {};             // dB actuales (<= 0)

    float grDb = 0.0f, detEnv = 0.0f;
    SlidingMax detHold, limHold;                               // hold de medio ciclo de la nota más grave
    std::array<IirOversampler2x<kWarmthCoefs>, 2> warmthOs;    // warmth a 2x (sin aliasing, sin latencia)
    float warmthFade = 0.0f, warmthFadeStep = 0.004f;
    float detHoldHz = -1.0f;
    int limHoldLeft = 0, limHoldLen = 1200;

    float gainSmoothed = 1.0f;
    std::atomic<float> grMeter { 0.0f }, limMeter { 0.0f };

    // Ancho: pasa altos del lado
    std::array<Biquad, 2> sideHpf;
    float lastMonoHz = -1.0f;

    // Limitador con lookahead (latencia fija para que no cambie al activarlo)
    int lookahead = 0;
    std::vector<float> delayL, delayR, boxRing;
    SlidingMax windowMin;
    int ringPos = 0;
    double boxSum = 0.0;
    float limGain = 1.0f, limRelease = 0.0f;
    float limitReductionPeak = 0.0f;
    void processLimiter (float& l, float& r) noexcept;
    std::array<std::atomic<float>, kUnmaskSlots> unmaskMeter {};
};

} // namespace mixpal
