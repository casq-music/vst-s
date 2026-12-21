#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class CrystalsProcessor;

namespace crystals::ui
{

// La "cortina" de líneas luminosas: una línea por cada resonador activo, ubicada según
// su nota (de grave a agudo, de izquierda a derecha). Brilla más cuanto más suena.
class SpectrumView : public juce::Component, private juce::Timer
{
public:
    explicit SpectrumView (const CrystalsProcessor& p);
    ~SpectrumView() override;

    void paint (juce::Graphics&) override;

private:
    void timerCallback() override { repaint(); }
    static float noteToX (float note, juce::Rectangle<float> area);

    const CrystalsProcessor& processor;
    std::atomic<float>* lowParam = nullptr;
    std::atomic<float>* highParam = nullptr;
};

} // namespace crystals::ui
