#include "Widgets.h"
#include "Theme.h"

namespace mirror::ui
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

//==============================================================================
EnvelopeView::EnvelopeView (juce::AudioProcessorValueTreeState& state) : apvts (state)
{
    setInterceptsMouseClicks (false, false);
    refresh();
}

bool EnvelopeView::refresh()
{
    const float na = apvts.getRawParameterValue ("attack")->load();
    const float nd = apvts.getRawParameterValue ("decay")->load();
    const float ns = apvts.getRawParameterValue ("sustain")->load() * 0.01f;
    const float nr = apvts.getRawParameterValue ("release")->load();

    if (na == a && nd == d && ns == s && nr == r)
        return false;

    a = na; d = nd; s = ns; r = nr;
    repaint();
    return true;
}

void EnvelopeView::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (bgBottom.withAlpha (0.6f));
    g.fillRoundedRectangle (bounds, 10.0f);
    g.setColour (outline.withAlpha (0.6f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 10.0f, 1.0f);

    const auto r2 = bounds.reduced (10.0f, 9.0f);

    // Tiempos en escala comprimida (raíz) para que todos los tramos se vean
    auto w = [] (float t) { return std::sqrt (juce::jmax (0.0f, t)) + 0.04f; };
    const float wa = w (a), wd = w (d), ws = 0.6f, wr = w (r);
    const float total = wa + wd + ws + wr;
    const float sx = r2.getWidth() / total;

    const float x0 = r2.getX();
    const float x1 = x0 + wa * sx;
    const float x2 = x1 + wd * sx;
    const float x3 = x2 + ws * sx;
    const float x4 = x3 + wr * sx;
    const float yTop = r2.getY(), yBot = r2.getBottom();
    const float yS = yBot - s * (yBot - yTop);

    juce::Path p;
    p.startNewSubPath (x0, yBot);
    p.lineTo (x1, yTop);
    p.quadraticTo (x1 + (x2 - x1) * 0.25f, yS, x2, yS);
    p.lineTo (x3, yS);
    p.quadraticTo (x3 + (x4 - x3) * 0.25f, yBot, x4, yBot);

    juce::Path fill (p);
    fill.lineTo (x0, yBot);
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.22f), 0.0f, yTop, violet.withAlpha (0.02f), 0.0f, yBot, false));
    g.fillPath (fill);

    for (int i = 3; i >= 1; --i)
    {
        g.setColour (cyan.withAlpha (0.06f * (float) (4 - i)));
        g.strokePath (p, juce::PathStrokeType (1.6f + (float) i * 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setGradientFill (juce::ColourGradient (cyan, x0, 0.0f, violet, x4, 0.0f, false));
    g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Puntos de quiebre
    for (auto pt : { juce::Point<float> (x1, yTop), juce::Point<float> (x2, yS), juce::Point<float> (x3, yS) })
    {
        g.setColour (juce::Colours::white.withAlpha (0.9f));
        g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (pt));
    }
}

} // namespace mirror::ui
