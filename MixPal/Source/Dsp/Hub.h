#pragma once

#include "Assistant.h"

#include <cstdint>
#include <string>
#include <vector>

namespace mixpal
{

// Lo que el HUB juntó de una pista durante ANALYZE MIX (una toma cada 50 ms)
struct TrackCapture
{
    std::uint64_t id = 0;
    std::string name;
    Instrument instrument = Instrument::Other;
    std::vector<std::array<float, kNumBands>> bands;   // potencia por banda (lineal)
    std::vector<float> loudness;                        // LUFS momentáneo
};

struct MixCapture
{
    std::vector<std::array<float, kNumBands>> bands;   // del propio máster
    std::vector<float> loudness;
};

// Choque de frecuencias entre dos pistas
struct Conflict
{
    int a = 0, b = 0;           // índices en la lista de pistas
    int winner = 0, yielder = 0;
    float loHz = 0, hiHz = 0, centreHz = 0, score = 0;
};

std::vector<Conflict> findConflicts (const std::vector<TrackCapture>& tracks, const MixCapture& mix);

// Recomendación de nivel
struct LevelAdvice
{
    int track = 0;
    float relative = 0.0f;      // nivel actual respecto de la mezcla (dB)
    float target = 0.0f;        // según el estilo
    float delta = 0.0f;         // cuánto subir (+) o bajar (-)
    bool active = false;        // sonó lo suficiente para medirla
};

std::vector<LevelAdvice> adviseLevels (const std::vector<TrackCapture>& tracks, const MixCapture& mix, const Profile& profile);

// Balance tonal de la mezcla por regiones (para los consejos en texto)
struct TonalAdvice
{
    std::string region;
    float loHz = 0, hiHz = 0;
    float deviation = 0;        // dB sobre (+) o bajo (-) el objetivo
};

std::vector<TonalAdvice> adviseTonal (const std::array<float, kNumBands>& mixDb, const std::array<float, kNumBands>& targetDb);

// Lo que el HUB hace en el máster: EQ tonal, compresión suave, graves en mono y limitador
struct MasterSuggestion
{
    ChainSettings settings;
    std::vector<std::string> notes;
};

// Análisis de un tema de referencia (archivo completo)
struct ReferenceAnalysis
{
    bool valid = false;
    std::array<float, kNumBands> bandDb {};
    float integratedLufs = -120.0f;
    float width = 0.0f;         // lado / centro
};

ReferenceAnalysis analyseReference (const float* left, const float* right, size_t numSamples, double sampleRate);

// Ajuste fino del limitador mientras suena: corrige el empuje según el loudness medido a la salida
inline float refineLimiterDrive (float drive, float measuredLufs, float targetLufs)
{
    return std::clamp (drive + 0.9f * (targetLufs - measuredLufs), 0.0f, 18.0f);
}

MasterSuggestion suggestMaster (const ListenResult& mix, const std::array<float, kNumBands>& targetDb,
                                float targetLufs, float mixWidth, float referenceWidth);

} // namespace mixpal
