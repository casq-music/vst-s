#pragma once

#include "Fft.h"
#include "Model.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace mirror
{

enum class LoopMode : int { Off = 0, Forward, PingPong };

struct SynthParams
{
    // Reproducción
    float start = 0.0f;             // 0..1 del sample
    float end = 1.0f;               // 0..1: hasta dónde suena (sin loop)
    float speed = 1.0f;             // 0 = congelado, 1 = original, 4 = x4
    LoopMode loop = LoopMode::Off;
    float loopStart = 0.0f;         // 0..1
    float loopEnd = 1.0f;           // 0..1
    float transpose = 0.0f;         // semitonos (coarse + fine)
    bool flatPitch = false;         // aplana la melodía/vibrato original
    int rootNote = -1;              // -1 = automática (afina a la nota tocada)

    // Timbre
    float sines = 1.0f;             // nivel de la parte tonal
    float noise = 1.0f;             // nivel del ruido
    float bright = 0.0f;            // inclinación en dB/octava (0 = original)
    float formant = 0.0f;           // corrimiento de formantes en semitonos
    bool keepFormants = false;      // conserva el timbre al transponer (voces)
    float inharm = 0.0f;            // -1..1 estira/comprime los parciales

    // Amplitud
    float attack = 0.005f, decay = 0.3f, sustain = 1.0f, release = 0.2f;   // segundos / 0..1
    float velocity = 0.6f;          // sensibilidad 0..1

    // Voces
    int voices = 8;                 // polifonía
    int unison = 1;                 // capas por voz
    float detune = 12.0f;           // cents
    float width = 0.5f;             // 0..1
    float glide = 0.0f;             // segundos

    float gain = 1.0f;
};

// Sintetizador polifónico que recrea el sonido del Model.
// Todo se reserva en prepare(): el hilo de audio no reserva memoria.
class Synth
{
public:
    static constexpr int kMaxVoices = 16;
    static constexpr int kMaxUnison = 4;
    static constexpr int kMaxPartials = 160;
    static constexpr int kMaxBands = 40;
    static constexpr int kMaxFft = 16384;
    static constexpr int kBlock = 32;

    Synth();

    void prepare (double sampleRate);
    void setModel (const Model* model) noexcept;   // corta las voces
    const Model* getModel() const noexcept { return model; }
    void setParams (const SynthParams& p) noexcept { params = p; }

    void noteOn (int note, float velocity) noexcept;
    void noteOff (int note) noexcept;
    void allNotesOff() noexcept;
    void setPitchBend (float semitones) noexcept { bend = semitones; }
    void setSustainPedal (bool down) noexcept;

    // Escribe (no suma) n muestras estéreo
    void render (float* left, float* right, int numSamples) noexcept;

    // Posición (0..1) de cada voz que suena; devuelve cuántas
    int getPlayheads (float* positions, int maxCount) const noexcept;
    int getActiveVoiceCount() const noexcept;

private:
    enum class Stage { Idle, Attack, Decay, Sustain, Release };

    struct Voice
    {
        bool active = false;
        int note = 60;
        float velGain = 1.0f;
        std::uint64_t age = 0;
        bool held = false;          // tecla apretada
        bool pedal = false;         // sostenida por el pedal

        Stage stage = Stage::Idle;
        float env = 0.0f;

        // Robo de voz: fundido corto antes de la nota nueva
        bool stealing = false;
        float stealGain = 1.0f;
        int pendingNote = 0;
        float pendingVel = 0.0f;

        double pos = 0.0;           // segundos dentro del sample
        int dir = 1;
        float endFade = 1.0f;       // fundido al llegar al final (End)
        float logRatio = 0.0f;      // log2 de la transposición actual (con glide)
        float targetLogRatio = 0.0f;

        // Aditivo
        std::vector<float> oscC, oscS, oscAmp;      // [layer * kMaxPartials + k]
        std::vector<float> envFreq, envAmp;         // envolvente espectral del cuadro
        std::array<float, kMaxBands * 4> svf {};    // 2 estados x 2 ruidos por banda
        std::array<float, kMaxBands> noiseGain {};
        std::uint32_t rng = 1;
        bool firstBlock = true;

        // Espectral: cada capa de unison es un vocoder de fase (a la frecuencia del sample)
        // seguido de un remuestreador que da la altura. Así el nivel no cambia al transponer.
        struct Layer
        {
            std::vector<float> phases, acc, ring;
            int ringStart = 0, ringCount = 0;
            double readPos = 1.0;           // posición fraccional dentro del ring
            double specPos = 0.0;           // centro del próximo cuadro (segundos en el sample)
            int dir = 1;
            long lastFrame = -1;
            bool resetPhase = true;
            int preroll = 3;
        };
        std::array<Layer, kMaxUnison> layers;
    };

    void startVoice (Voice& v, int note, float velocity) noexcept;
    float targetLogRatioFor (int note) const noexcept;
    float layerRatio (const Voice& v, int layer) const noexcept;
    void renderVoice (Voice& v, float* left, float* right, int numSamples) noexcept;
    void renderAdditive (Voice& v, float* left, float* right, int numSamples) noexcept;
    void renderSpectral (Voice& v, float* left, float* right, int numSamples) noexcept;
    void synthSpectralFrame (Voice::Layer& layer, float ratio) noexcept;
    bool advancePosition (int& dir, double& pos, double delta) const noexcept;   // false = terminó
    double endSeconds() const noexcept;
    float nextEnvelope (Voice& v) noexcept;
    void releaseVoice (Voice& v) noexcept;

    const Fft* fftFor (int size) const noexcept;

    double sr = 44100.0;
    const Model* model = nullptr;
    SynthParams params;
    float bend = 0.0f;
    bool pedalDown = false;

    std::array<Voice, kMaxVoices> voices;
    std::uint64_t ageCounter = 0;
    int lastNote = -1;
    float lastLogRatio = 0.0f;

    std::array<int, 32> heldStack {};       // para el modo mono (legato)
    int heldCount = 0;

    std::vector<std::unique_ptr<Fft>> ffts;  // tamaños 256..16384
    std::vector<float> specRe, specIm, synthWindow, tiltTable;
    std::vector<float> tmp, tmp2, vL, vR;
    float cachedBright = 1e9f;
    int cachedTiltSize = 0;
    std::uint32_t rng = 0x1234567u;
};

} // namespace mirror
