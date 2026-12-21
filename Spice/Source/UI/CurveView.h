#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class SpiceProcessor;

namespace spice::ui
{

// Curva de transferencia del saturador (entrada -> salida), con el mismo estilo
// luminoso que Crystals. Un punto brillante marca el nivel actual de la entrada.
class CurveView : public juce::Component, private juce::Timer
{
public:
    explicit CurveView (SpiceProcessor& p);
    ~CurveView() override;

    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    float transfer (float x) const;

    SpiceProcessor& processor;
    std::atomic<float>* driveParam = nullptr;
    std::atomic<float>* outputParam = nullptr;
    std::atomic<float>* mixParam = nullptr;
    std::atomic<float>* typeParam = nullptr;
    float shownLevel = 0.0f;
};

} // namespace spice::ui
