#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <atomic>
#include <vector>

#include "PresetLibrary.h"

// Datos que la interfaz dibuja (copia segura entre hilos)
struct DisplayCurves
{
    std::vector<float> freq, corrL, corrR, devL, devR;
    float headroomDb = 0.0f;
    int latencySamples = 0;
    double sampleRate = 44100.0;
    juce::String presetName;
};

struct PresetInfo
{
    juce::String name, category, source, note;
    bool builtIn = true;
};

// Corrector de audífonos: aplica un FIR estéreo (fase lineal o mínima) calculado a partir
// de la desviación del audífono elegido. El diseño se hace fuera del hilo de audio.
class BalanceProcessor : public juce::AudioProcessor,
                         private juce::AudioProcessorValueTreeState::Listener,
                         private juce::AsyncUpdater
{
public:
    BalanceProcessor();
    ~BalanceProcessor() override;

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

    // ---- Presets (hilo de mensajes) ----
    juce::String getPresetName() const;
    void setPresetName (const juce::String& name);          // "" = sin correccion
    std::vector<PresetInfo> getPresetInfos() const;
    void reloadPresets();
    juce::String getPresetReport() const;

    // ---- Para la interfaz ----
    DisplayCurves getDisplayCopy() const;
    int getDisplayVersion() const noexcept { return displayVersion.load(); }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    void parameterChanged (const juce::String& parameterID, float newValue) override;
    void handleAsyncUpdate() override;
    void redesign();

    std::atomic<float>* bypassParam   = nullptr;
    std::atomic<float>* strengthParam = nullptr;
    std::atomic<float>* bassParam     = nullptr;
    std::atomic<float>* trebleParam   = nullptr;
    std::atomic<float>* boostParam    = nullptr;
    std::atomic<float>* safeParam     = nullptr;
    std::atomic<float>* phaseParam    = nullptr;
    std::atomic<float>* channelsParam = nullptr;

    juce::CriticalSection designLock;           // protege 'library' y el diseño (prepareToPlay puede venir de otro hilo)
    PresetLibrary library;

    juce::dsp::Convolution convolution;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::None> dryDelay { 1 << 17 };
    juce::AudioBuffer<float> dryBuffer;
    juce::SmoothedValue<float> wetMix;

    double currentSampleRate = 44100.0;
    bool prepared = false;
    std::atomic<int> dryDelaySamples { 0 };

    mutable juce::SpinLock displayLock;
    DisplayCurves display;
    std::atomic<int> displayVersion { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BalanceProcessor)
};
