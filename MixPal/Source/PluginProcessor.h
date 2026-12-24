#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "Dsp/Assistant.h"
#include "Dsp/Chain.h"
#include "Dsp/Hub.h"
#include "Dsp/Loudness.h"
#include "Dsp/Profiles.h"
#include "Dsp/Registry.h"
#include "Dsp/Spectrum.h"

// MixPal: un solo plugin con dos modos.
//  - TRACK (en cada pista): escucha la pista, reconoce qué es y recomienda EQ, compresión y nivel.
//    No cambia el audio salvo que actives PREVIEW (para probar cómo quedaría).
//  - HUB (en el máster): ve a todas las pistas, recomienda niveles y arreglos de choques,
//    compara con el estilo o tus referencias, y procesa el máster (EQ tonal, pegamento, ancho, limitador).
class MixPalProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    enum class Mode { Track = 0, Hub = 1 };

    MixPalProcessor();
    ~MixPalProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;
    void updateTrackProperties (const TrackProperties& properties) override;

    juce::AudioProcessorValueTreeState apvts;

    // ---- Interfaz común
    Mode getMode() const noexcept { return (Mode) (int) modeParam->load(); }
    mixpal::ChainSettings currentSettings() const;
    double getSampleRateSafe() const noexcept { return currentRate; }
    juce::String getTrackName() const;
    juce::Colour getTrackColour() const { return trackColour; }

    // Curvas del analizador (dB, 160 puntos): entrada y salida
    void getDisplay (std::array<float, mixpal::SpectrumAnalyzer::kDisplayPoints>& in,
                     std::array<float, mixpal::SpectrumAnalyzer::kDisplayPoints>& out) const;
    float getGainReduction() const noexcept { return chain.getGainReductionDb(); }
    float getLimiterReduction() const noexcept { return chain.getLimiterReductionDb(); }
    float getShortTermLufs() const noexcept { return outShortTerm.load(); }
    float getIntegratedLufs() const noexcept { return outIntegrated.load(); }

    // ---- Modo TRACK
    // Con PROCESS (PREVIEW) encendido, MixPal ya está "entrenado": no cambia ningún ajuste por su cuenta
    bool isLocked() const noexcept { return activeParam != nullptr && activeParam->load() > 0.5f; }

    void startListening();
    bool isListening() const noexcept { return collector.isActive(); }
    float listenProgress() const noexcept { return collector.progress(); }
    mixpal::Instrument effectiveInstrument() const;
    mixpal::Detection getDetection() const { return detection; }
    bool hasDetection() const noexcept { return detected; }
    const std::vector<std::string>& getNotes() const { return notes; }
    const std::array<float, mixpal::kNumBands>& getMeasuredBands() const { return measuredBands; }
    bool hasMeasurement() const noexcept { return measured; }
    std::vector<std::string> getHubAdvice() const;
    float getHubLevelDelta() const;
    void tryHubLevel();                     // pone el nivel sugerido en el PREVIEW
    int getUnmaskCount() const;
    float getUnmaskAmount (int k) const noexcept { return chain.getUnmaskDb (k); }
    juce::String getHubStyleName() const;

    // ---- Modo HUB
    void startMixAnalysis();
    void stopMixAnalysis();
    bool isAnalysingMix() const noexcept { return mixAnalysing; }
    float mixAnalysisProgress() const noexcept;
    int getLiveTrackCount() const;

    struct TrackRow
    {
        std::uint64_t id = 0;
        juce::String name;
        juce::Colour colour;
        mixpal::Instrument instrument = mixpal::Instrument::Other;
        float liveLufs = -120.0f;
        bool previewOn = false;
        mixpal::LevelAdvice level;
    };
    struct ConflictRow
    {
        juce::String winner, yielder;
        float loHz = 0, hiHz = 0, score = 0;
    };
    struct HubReport
    {
        bool valid = false;
        std::vector<TrackRow> tracks;
        std::vector<ConflictRow> conflicts;
        std::vector<mixpal::TonalAdvice> tonal;
        std::vector<mixpal::StyleMatch> styles;
        std::vector<std::string> masterNotes;
        std::array<float, mixpal::kNumBands> mixBands {};
        float mixLufs = -120.0f;
    };
    const HubReport& getReport() const { return report; }
    std::vector<TrackRow> getLiveTracks() const;
    void setTrackPreview (std::uint64_t trackId, bool on);   // desde el HUB
    void setAllPreviews (bool on);

    // Objetivo de comparación (estilo o referencia) en dB por banda
    std::array<float, mixpal::kNumBands> targetCurve() const;
    float targetLoudness() const;
    juce::String targetName() const;

    // Referencias (hasta 3)
    struct Reference { juce::String name; mixpal::ReferenceAnalysis data; };
    void loadReference (const juce::File& file);
    const std::array<Reference, 3>& getReferences() const { return references; }
    bool isLoadingReference() const noexcept { return loadingReference.load(); }
    juce::String getAudioWildcard() const { return formats.getWildcardForAllFormats(); }

    void applyStyleSuggestion (int genre, int style);

    // Estilo usado: el preferido (elegido por ti) o el escuchado (detectado en ANALYZE MIX)
    void usePreferredStyle();
    void useHeardStyle();
    bool isUsingHeardStyle() const noexcept { return usingHeard; }
    bool hasHeardStyle() const noexcept { return report.valid && ! report.styles.empty(); }
    juce::String preferredStyleName() const;
    juce::String heardStyleName() const;
    bool isMatchingLoudness() const noexcept { return loudnessMatching; }

    static juce::StringArray instrumentChoices();

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void timerCallback() override;
    void setParam (const juce::String& id, float value);
    void applySettingsToParams (const mixpal::ChainSettings& s);
    void finishListening();
    void finishMixAnalysis();
    void buildRecommendations (bool applyMaster);
    juce::String currentTargetKey() const;
    void captureHubFrame();
    void publishAdvice();
    void updateLatency();

    // Parámetros
    std::atomic<float>* modeParam = nullptr;
    std::atomic<float>* instrumentParam = nullptr;
    std::atomic<float>* genreParam = nullptr;
    std::atomic<float>* styleParam = nullptr;
    std::atomic<float>* activeParam = nullptr;
    std::atomic<float>* inTrimParam = nullptr;
    std::atomic<float>* dryWetParam = nullptr;
    std::atomic<float>* outTrimParam = nullptr;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inTrimGain { 1.0f }, outTrimGain { 1.0f };
    juce::SmoothedValue<float> wetAmount { 1.0f };
    std::vector<float> dryDelayL, dryDelayR;
    int dryDelayPos = 0;
    std::atomic<float>* compareParam = nullptr;

    double currentRate = 48000.0;
    std::uint64_t instanceId = 0;
    mixpal::Slot* slot = nullptr;
    juce::String trackName;
    juce::Colour trackColour { juce::Colours::transparentBlack };

    // Audio
    mixpal::TrackChain chain;
    mixpal::SpectrumAnalyzer inAnalyzer, outAnalyzer;
    mixpal::LoudnessMeter inMeter, outMeter;
    mixpal::KeyBands keyBands;
    mixpal::ListenCollector collector;
    juce::AudioBuffer<float> dryCopy;
    std::array<std::atomic<float>, mixpal::SpectrumAnalyzer::kDisplayPoints> dispIn {}, dispOut {};
    std::atomic<float> outShortTerm { -120.0f }, outIntegrated { -120.0f };
    std::vector<double> outBlocks;              // para el integrado del máster (anillo de 3 min)
    std::atomic<int> outBlockCount { 0 };
    int outBlockWrite = 0;

    // Banda dinámica: lo que el audio necesita saber (copiado desde el hilo de mensajes)
    struct UnmaskState
    {
        std::atomic<std::uint64_t> sourceId { 0 };
        std::atomic<float> freq { 100.0f }, q { 1.0f };
    };
    std::array<UnmaskState, mixpal::kUnmaskSlots> unmaskState;
    std::array<mixpal::Slot*, mixpal::kUnmaskSlots> unmaskSourceCache {};

    // Igualación de nivel tras el asistente (TRACK)
    std::atomic<float> trimDb { 0.0f };
    std::atomic<bool> matching { false };
    double matchIn = 0.0, matchOut = 0.0;
    std::atomic<float> matchSeconds { 0.0f };

    // Resultado del asistente (TRACK)
    bool detected = false, measured = false;
    mixpal::Detection detection;
    std::vector<std::string> notes;
    std::array<float, mixpal::kNumBands> measuredBands {};
    int seenAdviceVersion = -1;

    // HUB
    bool mixAnalysing = false;
    double mixStartMs = 0.0;
    std::vector<mixpal::TrackCapture> captures;
    mixpal::MixCapture mixCapture;
    HubReport report;
    bool analysisAvailable = false;
    int preferredGenre = 0, preferredStyle = 1;
    int appliedGenre = -1, appliedStyle = -1;
    bool usingHeard = false;
    void trackManualStyleChanges();
    std::array<float, mixpal::kNumBands> analysedMixBands {};
    mixpal::ListenResult mixListen;
    float mixWidth = 0.0f;
    juce::String recommendationKey;
    std::array<Reference, 3> references;
    std::atomic<bool> loadingReference { false };
    juce::ThreadPool pool { 1 };
    juce::AudioFormatManager formats;
    bool loudnessMatching = false;
    double loudnessMatchStart = 0.0, lastLoudnessFix = 0.0;
    int lastLatency = -1;

    JUCE_DECLARE_WEAK_REFERENCEABLE (MixPalProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixPalProcessor)
};
