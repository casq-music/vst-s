#include "Widgets.h"
#include "Theme.h"

namespace crystals::ui
{

//==============================================================================
// LabelledKnob
//==============================================================================
LabelledKnob::LabelledKnob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID,
                            const juce::String& titleText, const juce::String& unitText, int numDecimals)
    : title (titleText), unit (unitText), decimals (numDecimals),
      attachment (state, paramID, slider)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.2f,
                                juce::MathConstants<float>::pi * 2.8f, true);
    slider.setMouseDragSensitivity (220);

    slider.onDragStart = [this] { dragging = true;  repaint(); };
    slider.onDragEnd   = [this] { dragging = false; repaint(); };
    slider.onValueChange = [this] { repaint(); };
    slider.addMouseListener (this, false);

    addAndMakeVisible (slider);
}

juce::String LabelledKnob::valueText() const
{
    const double v = slider.getValue();
    juce::String s;

    if (v > 0.0 && slider.getMinimum() < 0.0)
        s << "+";

    s << juce::String (v, decimals);

    if (unit.isNotEmpty())
        s << " " << unit;

    return s;
}

void LabelledKnob::paint (juce::Graphics& g)
{
    auto area = getLocalBounds();
    auto textArea = area.removeFromBottom (18);

    const bool showValue = hovering || dragging;

    g.setColour (showValue ? text : textDim);
    g.setFont (font (11.5f, true));
    g.drawText (showValue ? valueText() : title.toUpperCase(), textArea, juce::Justification::centred);
}

void LabelledKnob::resized()
{
    auto area = getLocalBounds();
    area.removeFromBottom (18);
    slider.setBounds (area);
}

void LabelledKnob::mouseEnter (const juce::MouseEvent&) { hovering = true;  repaint(); }
void LabelledKnob::mouseExit  (const juce::MouseEvent&) { hovering = false; repaint(); }

} // namespace crystals::ui
