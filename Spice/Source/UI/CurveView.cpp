#include "CurveView.h"
#include "CasqStyle.h"
#include "Theme.h"
#include "../PluginProcessor.h"

#include <cmath>

namespace spice::ui
{

namespace
{
    constexpr float kRange = 1.5f;      // el gráfico muestra entrada y salida de -1.5 a +1.5
}

CurveView::CurveView (SpiceProcessor& p) : processor (p)
{
    setOpaque (true);   // pinta todo su rectángulo: la ventana no se redibuja detrás en cada cuadro
    driveParam  = processor.apvts.getRawParameterValue ("drive");
    outputParam = processor.apvts.getRawParameterValue ("output");
    mixParam    = processor.apvts.getRawParameterValue ("mix");
    typeParam   = processor.apvts.getRawParameterValue ("type");
    startTimerHz (30);
}

CurveView::~CurveView()
{
    stopTimer();
}

void CurveView::timerCallback()
{
    shownLevel = juce::jmax (processor.getInputLevel(), shownLevel * 0.85f);
    repaint();
}

// Misma fórmula que el procesador: mezcla de la señal limpia y la curva elegida, por la salida
float CurveView::transfer (float x) const
{
    const float drive = juce::Decibels::decibelsToGain (driveParam->load());
    const float out   = juce::Decibels::decibelsToGain (outputParam->load());
    const float mix   = mixParam->load() / 100.0f;
    const auto curve  = (spice::Curve) juce::jlimit (0, (int) spice::Curve::count - 1, (int) typeParam->load());
    return (x * (1.0f - mix) + spice::shape (curve, x * drive) * mix) * out;
}

void CurveView::paint (juce::Graphics& g)
{
    g.fillAll (casq::style::chassisColour);   // esquinas redondeadas con el color del chasis
    const auto b = getLocalBounds().toFloat();

    juce::Path shape;
    shape.addRoundedRectangle (b, 16.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff04050a), 0.0f, b.getY(),
                                             juce::Colour (0xff0e0b20), 0.0f, b.getBottom(), false));
    g.fillPath (shape);

    juce::Graphics::ScopedSaveState saveState (g);
    g.reduceClipRegion (shape);

    // Área cuadrada centrada: así la diagonal 1:1 se ve a 45 grados
    const float side = juce::jmin (b.getWidth() - 40.0f, b.getHeight() - 28.0f);
    const auto plot = juce::Rectangle<float> (side, side).withCentre (b.getCentre());

    auto toX = [&] (float v) { return plot.getCentreX() + v / kRange * plot.getWidth() * 0.5f; };
    auto toY = [&] (float v) { return plot.getCentreY() - v / kRange * plot.getHeight() * 0.5f; };

    // Rejilla
    for (float v = -1.0f; v <= 1.01f; v += 0.5f)
    {
        g.setColour (juce::Colours::white.withAlpha (std::abs (v) < 0.01f ? 0.12f : 0.05f));
        g.fillRect (toX (v) - 0.5f, plot.getY(), 1.0f, plot.getHeight());
        g.fillRect (plot.getX(), toY (v) - 0.5f, plot.getWidth(), 1.0f);
    }

    // Límite de 0 dBFS (+-1)
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    const float dash[] = { 4.0f, 4.0f };
    g.drawDashedLine ({ plot.getX(), toY (1.0f), plot.getRight(), toY (1.0f) }, dash, 2, 1.0f);
    g.drawDashedLine ({ plot.getX(), toY (-1.0f), plot.getRight(), toY (-1.0f) }, dash, 2, 1.0f);

    // Diagonal de referencia (sin saturación)
    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.drawLine (toX (-kRange), toY (-kRange), toX (kRange), toY (kRange), 1.0f);

    // Curva de saturación con resplandor
    juce::Path curve;
    const int steps = 240;
    for (int i = 0; i <= steps; ++i)
    {
        const float x = -kRange + 2.0f * kRange * (float) i / (float) steps;
        const float y = juce::jlimit (-kRange * 1.1f, kRange * 1.1f, transfer (x));
        if (i == 0) curve.startNewSubPath (toX (x), toY (y));
        else        curve.lineTo (toX (x), toY (y));
    }

    for (int i = 3; i >= 1; --i)
    {
        g.setColour (accentAt (0.5f).withAlpha (0.07f * (float) (4 - i)));
        g.strokePath (curve, juce::PathStrokeType (2.2f + (float) i * 4.0f, juce::PathStrokeType::curved,
                                                   juce::PathStrokeType::rounded));
    }

    g.setGradientFill (juce::ColourGradient (cyan, plot.getX(), plot.getBottom(), violet, plot.getRight(), plot.getY(), false));
    g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Punto del nivel de entrada actual
    const float lvl = juce::jmin (shownLevel, kRange);
    if (lvl > 0.001f)
    {
        const juce::Point<float> pt (toX (lvl), toY (juce::jlimit (-kRange, kRange, transfer (lvl))));
        g.setColour (juce::Colours::white.withAlpha (0.15f));
        g.fillEllipse (juce::Rectangle<float> (22.0f, 22.0f).withCentre (pt));
        g.setColour (cyan.withAlpha (0.45f));
        g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (pt));
        g.setColour (juce::Colours::white);
        g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre (pt));
    }

    // Etiquetas
    g.setFont (font (10.5f, true));
    g.setColour (textDim.withAlpha (0.8f));
    g.drawText ("IN", juce::Rectangle<float> (plot.getRight() - 30.0f, plot.getCentreY() + 4.0f, 28.0f, 14.0f).toNearestInt(),
                juce::Justification::centredRight);
    g.drawText ("OUT", juce::Rectangle<float> (plot.getCentreX() + 6.0f, plot.getY() + 2.0f, 40.0f, 14.0f).toNearestInt(),
                juce::Justification::centredLeft);

    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (b.reduced (0.5f), 16.0f, 1.0f);
}

} // namespace spice::ui
