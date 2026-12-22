#pragma once

#include "Chain.h"
#include "Profiles.h"

#include <atomic>
#include <string>
#include <vector>

namespace mixpal
{

//==============================================================================
// Junta lo que se escucha durante LISTEN. El hilo de audio escribe (sin reservar memoria);
// cuando alcanza el tiempo objetivo marca "done" y el hilo de mensajes lo analiza.
class ListenCollector
{
public:
    static constexpr int kMaxFrames = 1200;
    static constexpr int kMaxDetector = 6000;       // 10 ms cada uno
    static constexpr int kMaxBlocks = 600;          // 100 ms cada uno

    void prepare (double sampleRate, int numBins);
    void start (float targetSeconds = 8.0f) noexcept;
    void cancel() noexcept { active.store (false); }

    bool isActive() const noexcept { return active.load(); }
    bool isDone() const noexcept { return done.load(); }
    void clearDone() noexcept { done.store (false); }
    float progress() const noexcept { return std::min (1.0f, activeSeconds.load() / target); }

    // Hilo de audio
    void addFrame (const std::array<float, kNumBands>& bands, const std::vector<float>& bins) noexcept;
    void addSamples (const float* left, const float* right, int numSamples) noexcept;
    void addLoudnessBlock (double energy) noexcept;

    // Lectura (hilo de mensajes, con done = true)
    double sampleRate = 48000.0;
    int numBins = 0;
    std::vector<std::array<float, kNumBands>> frames;   // potencia por banda de cada cuadro
    int frameCount = 0;
    std::vector<double> binSum;                         // espectro fino acumulado (cuadros con sonido)
    int binFrames = 0;
    std::vector<float> detectorDb;                      // pico cada 10 ms
    int detectorCount = 0;
    std::vector<double> blocks;                         // energía K cada 100 ms
    int blockCount = 0;
    double midSum = 0.0, sideSum = 0.0;
    float samplePeak = 0.0f;

private:
    std::atomic<bool> active { false }, done { false };
    std::atomic<float> activeSeconds { 0.0f };
    float target = 8.0f;                            // segundos con sonido que se escuchan
    int detectorLen = 480, detectorPos = 0;
    float detectorPeak = 0.0f;
};

//==============================================================================
// Rasgos del sonido (para reconocer el instrumento)
struct Features
{
    float fracSub = 0, fracLow = 0, fracLowMid = 0, fracMid = 0, fracHigh = 0;   // reparto de energía
    float centroidHz = 1000;
    float flatness = 0;         // 0 tonal .. 1 ruido
    float onsetRate = 0;        // ataques por segundo
    float decayDb = 0;          // cuánto cae 100 ms después de un ataque
    float duty = 0;             // fracción del tiempo con sonido
    float width = 0;            // lado / centro
};

struct Detection
{
    Instrument instrument = Instrument::Other;
    float confidence = 0.0f;    // 0..1
    std::array<float, kNumInstruments> scores {};
};

struct ListenResult
{
    bool valid = false;
    std::array<float, kNumBands> bandDb {};     // promedio en dB por banda
    std::array<float, kNumBands> loudBandDb {}; // promedio de los momentos más fuertes (golpes, picos)
    std::vector<float> fineDb;                  // espectro fino promedio (dB por bin)
    double binHz = 1.0;
    float integratedLufs = -120.0f;
    float samplePeakDb = -120.0f;
    std::vector<float> detector;                // niveles de 10 ms con sonido (dB)
    Features features;
};

ListenResult analyseListen (const ListenCollector& c);
Features computeFeatures (const ListenResult& r, const ListenCollector& c);
Detection detectInstrument (const Features& f);

//==============================================================================
struct Suggestion
{
    ChainSettings settings;
    std::vector<std::string> notes;     // qué hizo y por qué (para mostrar)
};

Suggestion suggestSettings (const ListenResult& r, Instrument instrument);

// Ajusta estantes (bandas 0 y 6) y hasta 3 campanas (1..3) a una diferencia en dB por banda
// (las bandas con diferencia 0 se ignoran)
void fitEqToDifference (const std::array<float, kNumBands>& d, ChainSettings& s, int maxPeaks);

// Cambio de nivel aproximado que produce la EQ sobre este espectro (dB)
float predictedEqLevelChange (const ListenResult& r, const ChainSettings& s, bool loudMoments = false);

//==============================================================================
// Reconocimiento del género/estilo de la mezcla
struct StyleMatch
{
    int genre = 0, style = 0;
    float score = 0.0f;     // 0..1
};

std::vector<StyleMatch> detectStyle (const std::array<float, kNumBands>& mixDb, double bpm);

// Distancia (dB RMS) entre dos curvas tonales, ignorando el nivel absoluto
float tonalDistance (const std::array<float, kNumBands>& a, const std::array<float, kNumBands>& b);

// Alinea "b" al nivel de "a" (misma media entre 40 Hz y 12.5 kHz)
std::array<float, kNumBands> alignTo (const std::array<float, kNumBands>& a, const std::array<float, kNumBands>& b);

} // namespace mixpal
