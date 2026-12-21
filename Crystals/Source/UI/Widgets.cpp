#include "Widgets.h"
#include "Theme.h"
#include "Dsp/ResonatorBank.h"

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

//==============================================================================
// NoteButton
//==============================================================================
NoteButton::NoteButton (const juce::String& noteLabel, bool isSharp)
    : juce::Button (noteLabel), sharp (isSharp)
{
    setClickingTogglesState (false);
}

void NoteButton::paintButton (juce::Graphics& g, bool isMouseOver, bool isButtonDown)
{
    const auto r = getLocalBounds().toFloat().reduced (7.0f);
    const float d = juce::jmin (r.getWidth(), r.getHeight()) * (sharp ? 0.86f : 1.0f);
    auto c = juce::Rectangle<float> (d, d).withCentre (r.getCentre());

    if (isButtonDown)
        c = c.reduced (1.0f);

    const bool on = getToggleState();

    if (on)
    {
        g.setColour (cyan.withAlpha (0.10f));
        g.fillEllipse (c.expanded (7.0f));
        g.setColour (cyan.withAlpha (0.18f));
        g.fillEllipse (c.expanded (3.5f));

        g.setGradientFill (juce::ColourGradient (accentAt (0.0f).brighter (0.25f), c.getX(), c.getY(),
                                                 accentAt (0.75f), c.getRight(), c.getBottom(), false));
    }
    else
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff262938), c.getX(), c.getY(),
                                                 juce::Colour (0xff12131b), c.getRight(), c.getBottom(), false));
    }

    g.fillEllipse (c);

    g.setColour (on ? juce::Colours::white.withAlpha (0.55f)
                    : (isMouseOver ? textDim : outline));
    g.drawEllipse (c.reduced (0.5f), 1.2f);

    g.setColour (on ? juce::Colour (0xff0a0b14) : textDim);
    g.setFont (font (sharp ? 11.5f : 13.5f, true));
    g.drawText (getName(), c.toNearestInt(), juce::Justification::centred);
}

//==============================================================================
// RangeBar
//==============================================================================
RangeBar::RangeBar (juce::RangedAudioParameter& lowParam, juce::RangedAudioParameter& highParam)
    : lowAttachment (lowParam,   [this] (float v) { lowNote  = v; repaint(); }),
      highAttachment (highParam, [this] (float v) { highNote = v; repaint(); })
{
    lowAttachment.sendInitialUpdate();
    highAttachment.sendInitialUpdate();
}

juce::Rectangle<float> RangeBar::barBounds() const
{
    auto b = getLocalBounds().toFloat();
    b.removeFromTop (20.0f);
    return b.withSizeKeepingCentre (b.getWidth() - 16.0f, 6.0f);
}

float RangeBar::noteToX (float note) const
{
    const auto bar = barBounds();
    const float t = (note - (float) crystals::kMinNote) / (float) (crystals::kMaxNote - crystals::kMinNote);
    return bar.getX() + juce::jlimit (0.0f, 1.0f, t) * bar.getWidth();
}

int RangeBar::xToNote (float x) const
{
    const auto bar = barBounds();
    const float t = juce::jlimit (0.0f, 1.0f, (x - bar.getX()) / bar.getWidth());
    return juce::roundToInt ((float) crystals::kMinNote + t * (float) (crystals::kMaxNote - crystals::kMinNote));
}

void RangeBar::paint (juce::Graphics& g)
{
    auto top = getLocalBounds().removeFromTop (18);

    g.setFont (font (11.5f, true));
    g.setColour (textDim);
    g.drawText ("RANGE", top, juce::Justification::centredLeft);

    g.setColour (text);
    g.drawText (noteName ((int) lowNote) + "  -  " + noteName ((int) highNote), top, juce::Justification::centredRight);

    const auto bar = barBounds();
    const float xl = noteToX (lowNote);
    const float xh = noteToX (highNote);

    g.setColour (juce::Colour (0xff23263a));
    g.fillRoundedRectangle (bar, 3.0f);

    const auto active = juce::Rectangle<float> (xl, bar.getY(), juce::jmax (1.0f, xh - xl), bar.getHeight());
    g.setColour (cyan.withAlpha (0.18f));
    g.fillRoundedRectangle (active.expanded (0.0f, 3.0f), 5.0f);
    g.setGradientFill (juce::ColourGradient (cyan, xl, 0.0f, violet, juce::jmax (xl + 1.0f, xh), 0.0f, false));
    g.fillRoundedRectangle (active, 3.0f);

    for (const float x : { xl, xh })
    {
        const auto handle = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ x, bar.getCentreY() });
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillEllipse (handle.expanded (3.0f));
        g.setColour (juce::Colour (0xfff2f4fb));
        g.fillEllipse (handle);
    }
}

void RangeBar::mouseDown (const juce::MouseEvent& e)
{
    const float x = e.position.x;
    draggedHandle = std::abs (x - noteToX (lowNote)) <= std::abs (x - noteToX (highNote)) ? 1 : 2;

    if (draggedHandle == 1)
        lowAttachment.beginGesture();
    else
        highAttachment.beginGesture();

    mouseDrag (e);
}

void RangeBar::mouseDrag (const juce::MouseEvent& e)
{
    if (draggedHandle == 0)
        return;

    const int note = xToNote (e.position.x);

    if (draggedHandle == 1)
        lowAttachment.setValueAsPartOfGesture ((float) juce::jmin (note, (int) highNote - 1));
    else
        highAttachment.setValueAsPartOfGesture ((float) juce::jmax (note, (int) lowNote + 1));
}

void RangeBar::mouseUp (const juce::MouseEvent&)
{
    if (draggedHandle == 1)
        lowAttachment.endGesture();
    else if (draggedHandle == 2)
        highAttachment.endGesture();

    draggedHandle = 0;
}

} // namespace crystals::ui
