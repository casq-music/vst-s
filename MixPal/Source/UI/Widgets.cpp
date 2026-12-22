#include "Widgets.h"
#include "Theme.h"

namespace mixpal::ui
{

//==============================================================================
LabelledKnob::LabelledKnob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID,
                            const juce::String& titleText)
    : title (titleText),
      param (state.getParameter (paramID)),
      attachment (state, paramID, slider)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                                juce::MathConstants<float>::pi * 2.8f, true);
    slider.setMouseDragSensitivity (220);
    slider.setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));

    slider.onDragStart = [this] { dragging = true;  repaint(); };
    slider.onDragEnd   = [this] { dragging = false; repaint(); };
    slider.onValueChange = [this] { repaint(); };
    slider.addMouseListener (this, false);

    addAndMakeVisible (slider);
}

void LabelledKnob::paint (juce::Graphics& g)
{
    auto area = getLocalBounds();
    auto textArea = area.removeFromBottom (18);

    const bool showValue = hovering || dragging;
    juce::String label = title.toUpperCase();

    if (showValue && param != nullptr)
    {
        label = param->getCurrentValueAsText();
        const auto unit = param->getLabel();
        if (unit.isNotEmpty() && ! label.endsWith (unit) && ! label.endsWith ("ms") && ! label.endsWith (" s"))
            label << " " << unit;
    }

    g.setColour (showValue ? text : textDim);
    g.setFont (font (11.0f, true));
    g.drawText (label, textArea, juce::Justification::centred);
}

void LabelledKnob::resized()
{
    auto area = getLocalBounds();
    area.removeFromBottom (18);
    slider.setBounds (area);
}

void LabelledKnob::mouseEnter (const juce::MouseEvent&) { hovering = true;  repaint(); }
void LabelledKnob::mouseExit  (const juce::MouseEvent&) { hovering = false; repaint(); }

} // namespace mixpal::ui
