#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include "Dsp/SampleDoctor.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include "Dsp/Analyzer.h"
#include "Dsp/Model.h"
#include "Dsp/Synth.h"
#include "PresetManager.h"

// Mirror: carga un sample, lo analiza y lo recrea como sintetizador tocable.
//
//  - El análisis corre en un hilo aparte; cuando termina, el modelo nuevo se pasa al hilo de audio
//    sin reservar ni liberar memoria allí.
//  - El sample del usuario se guarda dentro del proyecto de Live (FLAC), así el set se abre igual
//    aunque el archivo original se mueva o se borre.
//  - La propiedad "source" del estado dice de dónde sale el sonido: "factory:<nombre>" o la ruta del archivo.
class MirrorProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    MirrorProcessor();
    ~MirrorProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- Lo que usa la interfaz
    juce::AudioProcessorValueTreeState apvts;
    casq::PresetManager presetManager;

    // Carga un archivo de audio indicando qué tipo de sonido es (hilo de mensajes)
    bool loadFile (const juce::File& file, mirror::SourceType type, juce::String& error);

    // REC: graba lo que entra por el sidechain (empieza con el primer sonido, máximo 30 s)
    enum { kRecIdle = 0, kRecArmed, kRecRecording, kRecDone };
    void toggleRecording();
    int getRecordState() const noexcept { return recordState.load(); }
    double getRecordedSeconds() const noexcept { return recordLength.load() / currentRate; }
    bool isSidechainConnected() const;
    bool isInputArriving() const;
    bool takeFinishedRecording();                       // true si hay una grabación lista para cargar
    void loadRecording (mirror::SourceType type);
    juce::String getAudioWildcard() const { return formats.getWildcardForAllFormats() + ";*.aifc"; }
    bool canLoad (const juce::String& path) const;

    // Solucionador de problemas de samples: revisa el archivo y explica qué tiene (y si se puede abrir)
    mirror::doctor::Report checkFile (const juce::File& file, mirror::doctor::Decoded* decoded = nullptr) const;
    // Guarda una copia arreglada en WAV 24-bit junto al original ("<nombre> fixed.wav")
    bool saveFixedCopy (const juce::File& file, juce::File& saved, juce::String& error);
    bool wasLastLoadFixed() const noexcept { return fixedByDoctor; }

    std::shared_ptr<const mirror::Model> getDisplayModel() const { return displayModel; }
    int getModelVersion() const noexcept { return modelVersion.load(); }
    bool isAnalysing() const noexcept { return analysing.load(); }
    juce::String getSourceName() const;
    juce::String getStatus() const { return status; }

    int getPlayheads (float* out, int maxCount) const noexcept;

    static juce::StringArray getTypeNames();
    static juce::StringArray getQualityNames();
    static juce::StringArray getRootNames();
    static juce::String noteName (int midiNote);       // convención de Ableton: C3 = 60
    static int rootIndexToNote (int index) noexcept { return index <= 0 ? -1 : 11 + index; }

    static const juce::Identifier sourceProperty;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static std::vector<casq::FactoryPreset> makeFactoryPresets();

    void timerCallback() override;
    bool resolveSource (const juce::String& key, std::vector<float>& audio, double& rate, juce::String& error);
    bool readAudioFile (const juce::File& file, std::vector<float>& audio, double& rate, juce::String& error);
    void startAnalysis();
    void applyTypeDefaults (mirror::SourceType type);
    void setParam (const juce::String& id, float value);
    mirror::SynthParams readParams() const noexcept;
    void handleMidi (const juce::MidiMessage& m);

    juce::AudioFormatManager formats;

    void loadAudio (std::vector<float> audio, double rate, const juce::String& key, mirror::SourceType type);
    double currentRate = 44100.0;
    std::vector<float> recordBuffer, pendingRecording;
    std::atomic<int> recordState { kRecIdle }, recordLength { 0 }, inputSeenCounter { 1 << 20 };
    std::atomic<float> inputPeak { 0.0f };

    // ---- Fuente (hilo de mensajes)
    std::vector<float> sourceAudio;
    double sourceRate = 44100.0;
    juce::String loadedKey;
    std::vector<float> embeddedAudio;           // viene del proyecto guardado
    double embeddedRate = 44100.0;
    juce::String embeddedKey;
    int analysedType = -1, analysedQuality = -1;
    int lastTypeSeen = -1, lastQualitySeen = -1;
    juce::uint32 settingsChangedAt = 0;
    bool defaultsAfterAnalysis = false;         // tipo "Auto": aplicar ajustes cuando se sepa el tipo
    juce::String status;
    std::string lastReport;
    bool fixedByDoctor = false;

    // ---- Análisis en segundo plano
    juce::ThreadPool pool { 1 };
    std::shared_ptr<std::atomic<bool>> currentCancel;
    juce::SpinLock resultLock;
    std::shared_ptr<mirror::Model> finishedModel;
    std::atomic<bool> analysing { false };
    std::shared_ptr<const mirror::Model> displayModel;
    std::atomic<int> modelVersion { 0 };

    // ---- Entrega al hilo de audio
    juce::SpinLock swapLock;
    std::shared_ptr<const mirror::Model> pendingModel, audioModel, retiredModel;

    mirror::Synth synth;
    juce::AudioBuffer<float> renderBuffer;

    std::array<std::atomic<float>, mirror::Synth::kMaxVoices> playheads;
    std::atomic<int> numPlayheads { 0 };

    // Parámetros
    std::atomic<float>* typeParam = nullptr;
    std::atomic<float>* qualityParam = nullptr;
    std::atomic<float>* rootParam = nullptr;
    std::atomic<float>* startParam = nullptr;
    std::atomic<float>* endParam = nullptr;
    std::atomic<float>* speedParam = nullptr;
    std::atomic<float>* loopParam = nullptr;
    std::atomic<float>* loopStartParam = nullptr;
    std::atomic<float>* loopEndParam = nullptr;
    std::atomic<float>* coarseParam = nullptr;
    std::atomic<float>* fineParam = nullptr;
    std::atomic<float>* flatParam = nullptr;
    std::atomic<float>* sinesParam = nullptr;
    std::atomic<float>* noiseParam = nullptr;
    std::atomic<float>* brightParam = nullptr;
    std::atomic<float>* formantParam = nullptr;
    std::atomic<float>* keepParam = nullptr;
    std::atomic<float>* inharmParam = nullptr;
    std::atomic<float>* attackParam = nullptr;
    std::atomic<float>* decayParam = nullptr;
    std::atomic<float>* sustainParam = nullptr;
    std::atomic<float>* releaseParam = nullptr;
    std::atomic<float>* velocityParam = nullptr;
    std::atomic<float>* voicesParam = nullptr;
    std::atomic<float>* unisonParam = nullptr;
    std::atomic<float>* detuneParam = nullptr;
    std::atomic<float>* widthParam = nullptr;
    std::atomic<float>* glideParam = nullptr;
    std::atomic<float>* outParam = nullptr;

    juce::SmoothedValue<float> outGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MirrorProcessor)
};
