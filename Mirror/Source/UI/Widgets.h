#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

namespace mirror::ui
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

//==============================================================================
// Dibujo de la envolvente ADSR (se actualiza con los knobs)
class EnvelopeView : public juce::Component
{
public:
    explicit EnvelopeView (juce::AudioProcessorValueTreeState& state);
    void paint (juce::Graphics&) override;
    bool refresh();         // true si cambió algo

private:
    juce::AudioProcessorValueTreeState& apvts;
    float a = 0.0f, d = 0.0f, s = 0.0f, r = 0.0f;
};

} // namespace mirror::ui
