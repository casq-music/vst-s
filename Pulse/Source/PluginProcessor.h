#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

#include "Dsp/DrumEngine.h"
#include "PresetManager.h"

// Pulse: caja de ritmos sintetizada. 8 voces (kick, snare, clap, hats, toms, perc) que se tocan
// con MIDI (notas General MIDI, como el Drum Rack de Live) o haciendo clic en los pads.
class PulseProcessor : public juce::AudioProcessor
{
public:
    PulseProcessor();
    ~PulseProcessor() override = default;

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
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    casq::PresetManager presetManager;

    // Desde la interfaz: tocar un pad (se dispara al inicio del próximo bloque de audio)
    void triggerFromUi (int voice, float velocity);

    // Brillo de cada pad (nivel reciente de la voz) y cuántas veces sonó (para el destello)
    float getVoiceLevel (int voice) const noexcept { return levels[(size_t) voice].load (std::memory_order_relaxed); }
    int getHitCount (int voice) const noexcept { return hits[(size_t) voice].load (std::memory_order_relaxed); }

    // Lee los controles de una voz tal como están ahora
    pulse::VoiceParams readVoiceParams (int voice) const;

    bool isMuted (int voice) const noexcept;    // apagada por mute, o por el solo de otra voz
    static juce::String paramId (int voice, const char* name) { return juce::String (pulse::voiceId (voice)) + "_" + name; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    static std::vector<casq::FactoryPreset> makeFactoryPresets();

    struct VoicePtrs { std::atomic<float>* tune; std::atomic<float>* attack; std::atomic<float>* decay; std::atomic<float>* tone; std::atomic<float>* snap;
                       std::atomic<float>* drive; std::atomic<float>* level; std::atomic<float>* pan;
                       std::atomic<float>* wave; std::atomic<float>* mute; std::atomic<float>* solo; };
    std::array<VoicePtrs, pulse::numVoices> voicePtrs {};
    std::atomic<float>* volumeParam = nullptr;
    std::atomic<float>* velSensParam = nullptr;

    pulse::DrumEngine engine;
    float velocityFor (int midiVelocity) const;

    std::array<std::atomic<float>, pulse::numVoices> uiTrigger {};   // > 0 = tocar con esa velocity
    std::array<std::atomic<float>, pulse::numVoices> levels {};
    std::array<std::atomic<int>, pulse::numVoices> hits {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseProcessor)
};
