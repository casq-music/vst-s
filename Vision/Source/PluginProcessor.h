#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Dsp/Loudness.h"
#include "PresetManager.h"

#include <atomic>
#include <vector>

// Vision: analizador de audio. El audio pasa sin cambios; el hilo de audio solo copia las muestras
// a un búfer circular (para la interfaz) y mide loudness EBU R128 y true peak (siempre, aunque la
// ventana esté cerrada, para que el integrado cuente toda la canción).
class VisionProcessor : public juce::AudioProcessor
{
public:
    VisionProcessor();
    ~VisionProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Vision"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==============================================================================
    // Búfer de muestras para la interfaz (un escritor, un lector; si el lector se atrasa, salta)
    static constexpr int kRingSize = 1 << 18;              // ~5,4 s a 48 kHz
    const float* ringLeft() const noexcept { return ringL.data(); }
    const float* ringRight() const noexcept { return ringR.data(); }
    uint64_t samplesWritten() const noexcept { return written.load (std::memory_order_acquire); }
    double getCurrentSampleRate() const noexcept { return rate.load(); }

    // Loudness (escrito por el hilo de audio)
    struct LoudnessValues
    {
        std::atomic<float> momentary { -120.0f }, shortTerm { -120.0f }, integrated { -120.0f },
                           range { 0.0f }, truePeakMax { -120.0f };
        std::atomic<float> recentTp[2] { { 0.0f }, { 0.0f } };    // lineal, el editor lo toma y lo pone en 0
        std::atomic<int> resets { 0 };
    } loudness;

    void requestLoudnessReset() noexcept { resetRequested.store (true); }

    static const juce::StringArray& moduleNames();         // los 9 módulos, en orden
    static juce::String moduleParamID (int index);          // "show0".."show8"

    juce::AudioProcessorValueTreeState apvts;
    casq::PresetManager presetManager;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static std::vector<casq::FactoryPreset> makeFactoryPresets();

    std::vector<float> ringL, ringR;
    std::atomic<uint64_t> written { 0 };
    std::atomic<double> rate { 48000.0 };

    vision::LoudnessMeter meter;
    std::atomic<bool> resetRequested { false };
    bool wasPlaying = false;
    std::atomic<float>* autoResetParam = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VisionProcessor)
};
