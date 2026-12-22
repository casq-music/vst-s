#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

namespace mixpal::ui
{

// Knob con su nombre debajo. Al pasar el mouse o moverlo, el nombre se cambia por el valor.
class LabelledKnob : public juce::Component
{
public:
    LabelledKnob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID, const juce::String& title);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    juce::Slider slider;
    juce::String title;
    juce::RangedAudioParameter* param = nullptr;
    bool hovering = false, dragging = false;

    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
};

} // namespace mixpal::ui
