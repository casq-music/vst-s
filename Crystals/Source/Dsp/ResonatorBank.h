#pragma once

// Motor DSP de Crystals. No depende de JUCE: es C++ estándar, así que se puede
// compilar y probar por separado (ver Crystals/tests/dsp_test.cpp).
//
// Idea: un "banco de resonadores". Por cada nota de la escala, y en cada octava
// dentro del rango elegido, hay un resonador afinado a esa nota. Cuando le entra
// audio (por ejemplo un bajo), cada resonador "suena" al ritmo de la nota que tiene
// asignada, y la suma de todos convierte el sonido en algo tonal y afinado a la escala.
//
// El TIPO de resonancia define la forma de onda de cada nota:
//   Glass  - un solo parcial (sonido puro, como una copa de vidrio)
//   Saw    - todos los armónicos (1/n): brillante, como una onda de sierra
//   Square - solo armónicos impares: hueco, como una onda cuadrada o un clarinete
//   Bell   - parciales inarmónicos (1, 2.76, 5.40, 8.93): metálico, como una campana
//   String - cuerda pulsada (Karplus-Strong): todos los armónicos, los agudos se apagan antes
//   Sub    - suma la octava de abajo: más peso en graves (colour bass)
//   Vowel  - armónicos filtrados por formantes de una "a": sonido de voz / coro

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace crystals
{

constexpr int kMinNote   = 24;                          // C1  (~32.7 Hz)
constexpr int kMaxNote   = 108;                         // C8  (~4186 Hz)
constexpr int kNumVoices = kMaxNote - kMinNote + 1;     // una voz por nota MIDI
constexpr int kMaxChannels = 2;
constexpr int kChunkSize = 64;                          // los coeficientes se recalculan cada 64 muestras (~1.3 ms: glide y drift sin escalones)
constexpr int kMaxPartials = 8;

enum class ResonanceType { glass = 0, saw, square, bell, string, sub, vowel, count };

inline const char* resonanceTypeName (int t)
{
    static const char* const names[] = { "Glass", "Saw", "Square", "Bell", "String", "Sub", "Vowel" };
    return names[t < 0 ? 0 : (t >= (int) ResonanceType::count ? (int) ResonanceType::count - 1 : t)];
}

struct BankParams
{
    std::uint16_t noteMask = 0;     // bit 0 = Do, bit 1 = Do#, ... bit 11 = Si
    int   lowNote  = 36;            // nota MIDI más grave que puede sonar
    int   highNote = 96;            // nota MIDI más aguda que puede sonar
    float decaySeconds = 0.8f;      // tiempo en que cada resonancia cae 60 dB
    float shiftSemitones = 0.0f;    // desplaza todo el banco (en semitonos, continuo)
    float drift  = 0.0f;            // 0..1  movimiento lento y aleatorio de la afinación
    float spread = 0.0f;            // 0..1  desafina L y R en sentidos opuestos (ancho estéreo)
    float tiltDbPerOctave = 0.0f;   // inclinación del volumen de las voces según su altura
    int   type = 0;                 // ResonanceType
    float glideSeconds = 0.0f;      // al cambiar de notas, las nuevas se deslizan desde las anteriores
};

class ResonatorBank
{
public:
    ResonatorBank();

    void prepare (double sampleRate);
    void reset();

    // Se llama una vez por bloque, desde el hilo de audio.
    void setParams (const BankParams& p) noexcept { target = p; }

    // Procesa 'numSamples' muestras. Escribe SOLO la señal resonada (sin la original).
    // 'in' y 'out' pueden ser el mismo búfer.
    void process (const float* const* in, float* const* out, int numChannels, int numSamples) noexcept;

    // --- Para dibujar el espectro (se pueden leer desde otro hilo) ---
    bool  isVoiceActive (int voice) const noexcept { return voiceActive[(std::size_t) voice].load (std::memory_order_relaxed) > 0.5f; }
    float getVoicePitch (int voice) const noexcept { return voicePitch [(std::size_t) voice].load (std::memory_order_relaxed); }
    float getVoiceLevel (int voice) const noexcept { return voiceLevel [(std::size_t) voice].load (std::memory_order_relaxed); }
    int   getCurrentType() const noexcept { return currentType; }

private:
    struct Partial { double ic1 = 0.0, ic2 = 0.0; };

    struct Comb                          // cuerda (Karplus-Strong) de un canal
    {
        std::vector<float> buf;
        int pos = 0;
        double lp = 0.0;
        double apX1 = 0.0, apY1 = 0.0;   // pasa todo de la fracción de retardo
        double hpX1 = 0.0, hpY1 = 0.0;   // quita DC dentro del lazo
    };

    struct Voice
    {
        std::array<std::array<Partial, kMaxPartials>, kMaxChannels> p {};
        std::array<Comb, kMaxChannels> comb;
        double gain = 0.0;                    // ganancia actual (sube/baja suavemente)
        double driftPhase1 = 0.0, driftPhase2 = 0.0;
        double driftRate1  = 0.1, driftRate2  = 0.03;
        double glideOffset = 0.0;             // semitonos que le faltan para llegar a su nota (glide)
    };

    struct PartialSpec { double ratio = 1.0, gain = 0.0, decayScale = 1.0; };

    void processChunk (const float* const* in, float* const* out, int numChannels, int start, int n) noexcept;
    int partialsFor (int type, double fundamental, std::array<PartialSpec, kMaxPartials>& out) const noexcept;
    void clearVoice (Voice& v) noexcept;

    double sampleRate = 44100.0;
    BankParams target;
    int currentType = 0;
    int typeFadeLeft = 0;

    // Valores suavizados (siguen a 'target' sin saltos)
    double curLogDecay = 0.0;
    double curShift = 0.0, curDrift = 0.0, curSpread = 0.0, curTilt = 0.0;
    bool   firstChunk = true;
    std::uint16_t prevMask = 0;
    void startGlide (int lowNote, int highNote) noexcept;

    std::array<Voice, kNumVoices> voices;
    std::array<double, kChunkSize> acc[kMaxChannels] {};

    std::array<std::atomic<float>, kNumVoices> voiceActive {};
    std::array<std::atomic<float>, kNumVoices> voicePitch {};
    std::array<std::atomic<float>, kNumVoices> voiceLevel {};
};

} // namespace crystals
