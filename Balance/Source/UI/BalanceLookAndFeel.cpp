#include "BalanceLookAndFeel.h"
#include "Theme.h"
#include "CasqStyle.h"

namespace balance::ui
{

BalanceLookAndFeel::BalanceLookAndFeel()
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

    setColour (juce::TextButton::buttonColourId, panelHi);
    setColour (juce::TextButton::buttonOnColourId, panelHi);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, text);
}

//==============================================================================
void BalanceLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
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

    // Knob físico en dos niveles (base + tapa con pestaña de color)
    casq::style::drawKnobBody (g, centre, arcRadius - arcThickness * 1.9f, size, angle, accentAt (sliderPos));
}

//==============================================================================
void BalanceLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool down,
                        int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.0f, 2.0f);
    casq::style::drawCapsule (g, r, box.isMouseOver (true), down, box.isPopupActive());

    const float ax = (float) width - r.getHeight() * 0.5f - 8.0f;
    const float ay = (float) height * 0.5f;
    juce::Path arrow;
    arrow.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour (textDim);
    g.fillPath (arrow);
}

//==============================================================================
void BalanceLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                bool hover, bool down)
{
    casq::style::refreshHaloIfChanged (button, button.getToggleState());
    auto r = button.getLocalBounds().toFloat().reduced (1.0f, 2.0f);
    if (casq::style::isArrowButton (&button))
        r = r.withSizeKeepingCentre (r.getHeight(), r.getHeight());

    const bool on = button.getToggleState();
    casq::style::drawCapsule (g, r.translated (0.0f, down ? 1.0f : 0.0f), hover, down, on,
                              on ? casq::style::toggleAccent (button, cyan) : casq::style::violet);
}

void BalanceLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool hover, bool down)
{
    const auto r = button.getLocalBounds().toFloat().translated (0.0f, down ? 1.0f : 0.0f);
    const auto txt = button.getButtonText();

    if (casq::style::isArrowButton (&button))
    {
        casq::style::drawArrow (g, r.getCentre(), txt == "<", hover ? text : text.withAlpha (0.8f));
        return;
    }

    const bool on = button.getToggleState();
    g.setColour (on ? casq::style::toggleAccent (button, cyan) : (hover ? text : text.withAlpha (0.85f)));
    g.setFont (font (juce::jmin (12.5f, r.getHeight() * 0.48f), true));
    g.drawFittedText (txt, r.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.8f);
}

//==============================================================================
void BalanceLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                            bool highlighted, bool down)
{
    casq::style::refreshHaloIfChanged (button, button.getToggleState());
    const auto r = button.getLocalBounds().toFloat().reduced (3.0f, 2.0f);
    const bool on = button.getToggleState();
    const auto accent = casq::style::toggleAccent (button, cyan);

    casq::style::drawCapsule (g, r.translated (0.0f, down ? 1.0f : 0.0f), highlighted, down, on,
                              on ? accent : casq::style::violet);

    g.setColour (on ? accent.brighter (0.3f) : (highlighted ? text : textDim));
    g.setFont (font (r.getHeight() > 22.0f ? 12.0f : 10.5f, true));
    g.drawText (button.getButtonText(), r.translated (0.0f, down ? 1.0f : 0.0f), juce::Justification::centred);
}


//==============================================================================
// Texto de los menús: mismo tamaño en todos los plugins; los nombres largos (presets, archivos) terminan en "..."
juce::Font BalanceLookAndFeel::getComboBoxFont (juce::ComboBox&)
{
    return font (13.5f);
}

void BalanceLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    const int h = box.getHeight();
    const int left = juce::roundToInt ((float) h * 0.45f);
    const int right = juce::roundToInt ((float) h * 0.5f) + 14;      // espacio de la flecha
    label.setBounds (left, 0, juce::jmax (10, box.getWidth() - left - right), h);
    label.setFont (getComboBoxFont (box));
    label.setMinimumHorizontalScale (1.0f);
}

void BalanceLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    if (dynamic_cast<juce::ComboBox*> (label.getParentComponent()) == nullptr || label.isBeingEdited())
    {
        LookAndFeel_V4::drawLabel (g, label);
        return;
    }
    g.setColour (label.findColour (juce::Label::textColourId).withMultipliedAlpha (label.isEnabled() ? 1.0f : 0.5f));
    g.setFont (getComboBoxFont (*static_cast<juce::ComboBox*> (label.getParentComponent())));
    g.drawFittedText (label.getText(), label.getLocalBounds(), label.getJustificationType(), 1, 1.0f);   // 1 línea: si no cabe, "..."
}

} // namespace balance::ui
