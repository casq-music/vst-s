#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>

#include "CrystalsLink.h"

// Crystals Link: se carga como instrumento en una pista MIDI de Live (no suena).
// Toma las notas que recibe y se las pasa a Crystals por el canal elegido (1..8).
class CrystalsLinkProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    CrystalsLinkProcessor();
    ~CrystalsLinkProcessor() override { stopTimer(); }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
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

    int getChannel() const noexcept { return 1 + (int) channelParam->load(); }
    std::uint16_t getHeldMask() const noexcept { return heldMask.load(); }
    std::uint16_t getLatchedMask() const noexcept { return latchedMask.load(); }
    bool isCrystalsListening() const noexcept;
    bool isSharedMemoryOk() const noexcept { return casq::CrystalsLink::instance().channel (1) != nullptr; }

private:
    std::atomic<float>* channelParam = nullptr;
    std::array<bool, 128> held {};
    std::atomic<std::uint16_t> heldMask { 0 }, latchedMask { 0 };
    int lastChannel = -1;
    std::atomic<float>* glideParam = nullptr;
    casq::GlideSync glideSync;
    int glideSyncChannel = -1;
    void timerCallback() override;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrystalsLinkProcessor)
};
