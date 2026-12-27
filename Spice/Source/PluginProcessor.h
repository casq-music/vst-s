#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <memory>

#include "Dsp/Shapers.h"
#include "PresetManager.h"

// Spice: saturación con 6 curvas, oversampling 8x + ADAA (aliasing muy bajo), mezcla en paralelo y tono.
//
//   entrada -> [x4] -> drive -> curva -> mezcla con la señal limpia -> salida -> [/4] -> quitar DC -> tono
class SpiceProcessor : public juce::AudioProcessor
{
public:
    SpiceProcessor();
    ~SpiceProcessor() override = default;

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

    // Nivel de pico de la entrada, para dibujar en la curva dónde está trabajando el audio
    float getInputLevel() const noexcept { return inputLevel.load (std::memory_order_relaxed); }

    static constexpr double lowShelfHz  = 120.0;
    static constexpr double highShelfHz = 4500.0;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static std::vector<casq::FactoryPreset> makeFactoryPresets();

    std::atomic<float>* driveParam  = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* mixParam    = nullptr;
    std::atomic<float>* typeParam   = nullptr;
    std::atomic<float>* lowParam    = nullptr;
    std::atomic<float>* highParam   = nullptr;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;

    // Suavizadores (a la frecuencia sobremuestreada)
    juce::SmoothedValue<float> driveGain, outputGain, mixAmount;
    std::array<float, 2> adaaPrev {}, dryPrev {};
    // Suavizadores del tono (a la frecuencia normal, en dB)
    juce::SmoothedValue<float> lowDb, highDb;

    // Cambio de curva sin clics: se mezclan la vieja y la nueva durante ~20 ms
    spice::Curve currentCurve = spice::Curve::soft, previousCurve = spice::Curve::soft;
    int curveFadeLeft = 0, curveFadeLength = 1;

    std::array<spice::Shelf, 2> lowShelf, highShelf;
    std::array<spice::DcBlocker, 2> dcBlock;

    double baseSampleRate = 44100.0;
    std::atomic<float> inputLevel { 0.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpiceProcessor)
};
