#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <vector>

#include "Dsp/Chain.h"
#include "PresetManager.h"

// Apex: suite de mezcla y mastering con 21 módulos en una cadena que el usuario arma y reordena.
//
// Todos los parámetros de todos los módulos existen siempre (se pueden automatizar); la cadena
// (qué módulos y en qué orden) es una propiedad del estado, "chain", que también guardan los presets.
class ApexProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    ApexProcessor();
    ~ApexProcessor() override;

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

    juce::AudioProcessorValueTreeState apvts;
    casq::PresetManager presetManager;

    // ---- Cadena (hilo de mensajes) ----
    std::vector<int> getChain() const;                       // índices del registro, en orden
    void setChain (const std::vector<int>& modules);
    bool isBypassed (int moduleIndex) const;
    void toggleBypass (int moduleIndex);
    float getModuleMeter (int moduleIndex) { return chain.module (moduleIndex).getMeter(); }

    static juce::String paramId (int moduleIndex, int paramIndex);
    static juce::String bypassId (int moduleIndex);
    static juce::String mixId (int moduleIndex);

    // ---- Gráficos (se pueden apagar para ahorrar CPU) ----
    bool areVisualsOn() const;
    void setVisualsOn (bool on);
    bool isAnalyzerOn() const;
    void setAnalyzerOn (bool on);
    void setScopeModule (int moduleIndex) noexcept { scopeModule.store (moduleIndex); }   // -1 = ninguno
    int pullScope (float* interleavedLR, int maxFrames);
    bool getModuleResponse (int moduleIndex, const std::vector<double>& freqs, std::vector<double>& outDb);

    // ---- Match EQ ----
    void startMatchCapture (bool reference);
    void stopMatchCapture();
    int getMatchCaptureMode() const noexcept { return matchCaptureMode; }   // 0 nada, 1 referencia, 2 tu mezcla
    bool hasMatchCurve (bool reference) const;
    void clearMatchCurves();

    // ---- Medidores y analizador ----
    float getOutputPeakDb() const noexcept { return outPeakDb.load(); }
    float getLufs() const noexcept { return lufs.load(); }
    int pullAnalyzer (bool output, float* dest, int maxSamples);

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static std::vector<casq::FactoryPreset> makeFactoryPresets();

    void timerCallback() override;
    void syncFromState();                 // aplica "chain" y las curvas de Match EQ guardadas en el estado

    apex::Chain chain;
    std::vector<std::vector<std::atomic<float>*>> moduleParams;
    std::vector<std::atomic<float>*> bypassParams, mixParams;
    std::vector<std::vector<float>> paramScratch;

    std::array<std::atomic<int>, 32> order {};
    std::atomic<int> orderCount { 0 };

    std::atomic<float>* inParam = nullptr;
    std::atomic<float>* outParam = nullptr;
    std::atomic<float>* globalMixParam = nullptr;
    juce::SmoothedValue<float> inGain, outGain, globalMix;
    std::vector<float> globalDryBufL, globalDryBufR;
    std::atomic<int> chainLatency { 0 };

    apex::LoudnessMeter loudness;
    std::atomic<float> outPeakDb { -100.0f }, lufs { -70.0f };

    juce::AbstractFifo fifoIn { 32768 }, fifoOut { 32768 };
    std::vector<float> fifoInBuf, fifoOutBuf;
    std::vector<float> monoScratch;

    juce::AbstractFifo fifoScope { 16384 };
    std::vector<float> fifoScopeBuf;                 // L y R intercalados
    std::atomic<int> scopeModule { -1 };
    std::atomic<bool> visualsOn { true }, analyzerOn { true };

    juce::String lastChainText, lastMatchText;
    int matchCaptureMode = 0;
    bool prepared = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ApexProcessor)
};
