#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "CrystalsLink.h"

#include <array>
#include <atomic>
#include <cstdint>

#include "Dsp/ResonatorBank.h"
#include "Scales.h"
#include "PresetManager.h"

// El procesador conecta el motor DSP (ResonatorBank) con JUCE: declara los
// parámetros, recibe el audio y el MIDI, y mezcla la señal original con la resonada.
class CrystalsProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    CrystalsProcessor();
    ~CrystalsProcessor() override { stopTimer(); }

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
    double getTailLengthSeconds() const override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // ---- Lo que usa la interfaz ----
    juce::AudioProcessorValueTreeState apvts;
    casq::PresetManager presetManager;

    const crystals::ResonatorBank& getBank() const noexcept { return bank; }

    // Notas que están sonando ahora (según escala, notas manuales o MIDI)
    std::uint16_t getEffectiveMask() const noexcept;
    bool isMidiModeOn() const noexcept { return midiParam->load() > 0.5f; }
    bool isLinkSending() const noexcept;     // hay un Crystals Link activo en el canal elegido

    // Pasa a la escala "Custom" con exactamente estas notas
    void setCustomMask (std::uint16_t mask);

    static juce::StringArray getRootNames();
    static juce::StringArray getScaleNames();

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static std::vector<casq::FactoryPreset> makeFactoryPresets();

    std::uint16_t getScaleMask() const noexcept;
    void handleMidi (const juce::MidiBuffer& midi);

    std::atomic<float>* depthParam  = nullptr;
    std::atomic<float>* decayParam  = nullptr;
    std::atomic<float>* spreadParam = nullptr;
    std::atomic<float>* shiftParam  = nullptr;
    std::atomic<float>* driftParam  = nullptr;
    std::atomic<float>* tiltParam   = nullptr;
    std::atomic<float>* lowParam    = nullptr;
    std::atomic<float>* highParam   = nullptr;
    std::atomic<float>* outParam    = nullptr;
    std::atomic<float>* rootParam   = nullptr;
    std::atomic<float>* scaleParam  = nullptr;
    std::atomic<float>* typeParam   = nullptr;
    std::atomic<float>* midiParam   = nullptr;
    std::atomic<float>* linkParam   = nullptr;
    std::uint32_t lastLinkSequence = 0;
    std::atomic<float>* glideParam  = nullptr;
    casq::GlideSync glideSync;
    int glideSyncChannel = -1;
    void timerCallback() override;
    std::array<std::atomic<float>*, 12> noteParams {};

    crystals::ResonatorBank bank;
    juce::AudioBuffer<float> wetBuffer;

    juce::SmoothedValue<float> depthSmoothed, outGainSmoothed, makeupSmoothed;

    std::array<bool, 128> heldNotes {};
    std::atomic<std::uint16_t> latchedMask { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrystalsProcessor)
};
