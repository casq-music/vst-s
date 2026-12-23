#include "VisionLookAndFeel.h"
#include "Theme.h"

namespace vision::ui
{

VisionLookAndFeel::VisionLookAndFeel()
{
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::backgroundColourId, panelHi);
    setColour (juce::ComboBox::outlineColourId, outline);
    setColour (juce::ComboBox::arrowColourId, textDim);

    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff14151e));
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, cyan.withAlpha (0.22f));
    setColour (juce::PopupMenu::highlightedTextColourId, text);

    setColour (juce::Label::textColourId, textDim);
}

//==============================================================================
void VisionLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float startAngle, float endAngle,
                                          juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (5.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto area = juce::Rectangle<float> (size, size).withCentre (bounds.getCentre());
    const auto centre = area.getCentre();

    const float arcThickness = juce::jmax (3.0f, size * 0.07f);
    const float arcRadius = size * 0.5f - arcThickness * 0.5f - 2.0f;

    const float angle = startAngle + sliderPos * (endAngle - startAngle);
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    float fromAngle = bipolar ? startAngle + 0.5f * (endAngle - startAngle) : startAngle;
    float toAngle = angle;
    if (fromAngle > toAngle)
        std::swap (fromAngle, toAngle);

    const juce::PathStrokeType roundStroke (arcThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    // Pista de fondo
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour (juce::Colour (0xff23263a));
    g.strokePath (track, roundStroke);

    // Arco del valor, con resplandor
    if (toAngle - fromAngle > 0.002f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, fromAngle, toAngle, true);

        for (int i = 3; i >= 1; --i)
        {
            g.setColour (accentAt (sliderPos).withAlpha (0.06f * (float) (4 - i)));
            g.strokePath (value, juce::PathStrokeType (arcThickness + (float) i * 3.0f,
                                                       juce::PathStrokeType::curved,
                                                       juce::PathStrokeType::rounded));
        }

        g.setGradientFill (juce::ColourGradient (cyan, area.getX(), area.getBottom(),
                                                 violet, area.getRight(), area.getY(), false));
        g.strokePath (value, roundStroke);
    }

    // Cuerpo del knob
    const float bodyRadius = arcRadius - arcThickness * 1.5f;
    const auto body = juce::Rectangle<float> (bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre (centre);

    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff343748), centre.x - bodyRadius * 0.5f, centre.y - bodyRadius * 0.9f,
                                             juce::Colour (0xff0c0d13), centre.x + bodyRadius * 0.6f, centre.y + bodyRadius,
                                             false));
    g.fillEllipse (body);

    g.setColour (juce::Colours::white.withAlpha (0.08f));
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    // Marca del valor
    const auto dot = centre.getPointOnCircumference (bodyRadius * 0.68f, angle);
    const float dotSize = juce::jmax (3.0f, bodyRadius * 0.14f);
    g.setColour (accentAt (sliderPos).withAlpha (0.35f));
    g.fillEllipse (juce::Rectangle<float> (dotSize * 2.2f, dotSize * 2.2f).withCentre (dot));
    g.setColour (juce::Colours::white.withAlpha (0.95f));
    g.fillEllipse (juce::Rectangle<float> (dotSize, dotSize).withCentre (dot));
}

//==============================================================================
void VisionLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                      int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);

    g.setColour (panelHi);
    g.fillRoundedRectangle (r, 9.0f);

    g.setColour (box.isPopupActive() ? cyan.withAlpha (0.8f) : outline);
    g.drawRoundedRectangle (r, 9.0f, 1.0f);

    const float ax = (float) width - 16.0f;
    const float ay = (float) height * 0.5f;

    juce::Path arrow;
    arrow.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour (textDim);
    g.fillPath (arrow);
}

//==============================================================================
void VisionLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                          bool highlighted, bool)
{
    const auto r = button.getLocalBounds().toFloat().reduced (3.0f);
    const float radius = r.getHeight() * 0.5f;
    const bool on = button.getToggleState();
    // Color de acento propio (los botones de módulos tienen el suyo)
    const auto accent = button.isColourSpecified (juce::ToggleButton::tickColourId)
                            ? button.findColour (juce::ToggleButton::tickColourId) : cyan;

    if (on)
    {
        g.setColour (accent.withAlpha (0.16f));
        g.fillRoundedRectangle (r.expanded (2.5f), radius + 2.5f);
    }

    g.setColour (on ? accent.withAlpha (0.20f) : panelHi);
    g.fillRoundedRectangle (r, radius);

    g.setColour (on ? accent : (highlighted ? textDim : outline));
    g.drawRoundedRectangle (r, radius, 1.2f);

    g.setColour (on ? text : textDim);
    g.setFont (font (r.getHeight() > 24.0f ? 12.0f : 10.5f, true));
    g.drawText (button.getButtonText(), button.getLocalBounds(), juce::Justification::centred);
}

} // namespace vision::ui
