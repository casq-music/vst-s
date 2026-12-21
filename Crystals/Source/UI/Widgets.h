#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace crystals::ui
{

// Knob con su nombre debajo. Al pasar el mouse o moverlo, el nombre se cambia por el valor.
class LabelledKnob : public juce::Component
{
public:
    LabelledKnob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID,
                  const juce::String& title, const juce::String& unit, int decimals);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    juce::String valueText() const;

    juce::Slider slider;
    juce::String title, unit;
    int decimals = 1;
    bool hovering = false, dragging = false;

    juce::AudioProcessorValueTreeState::SliderAttachment attachment;
};

//==============================================================================
// Botón circular de nota (Do, Do#, Re...). El estado lo decide la ventana principal.
class NoteButton : public juce::Button
{
public:
    explicit NoteButton (const juce::String& noteLabel, bool isSharp);
    void paintButton (juce::Graphics&, bool isMouseOver, bool isButtonDown) override;

private:
    bool sharp = false;
};

//==============================================================================
// Barra con dos manijas para elegir la nota más grave y la más aguda que pueden sonar.
class RangeBar : public juce::Component
{
public:
    RangeBar (juce::RangedAudioParameter& lowParam, juce::RangedAudioParameter& highParam);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> barBounds() const;
    float noteToX (float note) const;
    int xToNote (float x) const;

    float lowNote = 36.0f, highNote = 96.0f;
    int draggedHandle = 0;      // 0 = ninguna, 1 = grave, 2 = aguda

    juce::ParameterAttachment lowAttachment, highAttachment;
};

} // namespace crystals::ui
