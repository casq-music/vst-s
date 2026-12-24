#include "SpectrumView.h"
#include "CasqStyle.h"
#include "Theme.h"
#include "../PluginProcessor.h"

#include <cmath>

namespace crystals::ui
{

SpectrumView::SpectrumView (const CrystalsProcessor& p) : processor (p)
{
    setOpaque (true);   // pinta todo su rectángulo: la ventana no se redibuja detrás en cada cuadro
    lowParam  = processor.apvts.getRawParameterValue ("low");
    highParam = processor.apvts.getRawParameterValue ("high");
    startTimerHz (30);
}

SpectrumView::~SpectrumView()
{
    stopTimer();
}

float SpectrumView::noteToX (float note, juce::Rectangle<float> area)
{
    const float t = (note - (float) crystals::kMinNote) / (float) (crystals::kMaxNote - crystals::kMinNote);
    return area.getX() + t * area.getWidth();
}

void SpectrumView::paint (juce::Graphics& g)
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

    const auto plot = b.reduced (18.0f, 14.0f).withTrimmedBottom (20.0f);

    // Rejilla: una marca por octava (cada Do)
    g.setFont (font (10.5f));
    for (int note = crystals::kMinNote; note <= crystals::kMaxNote; note += 12)
    {
        const float x = noteToX ((float) note, plot);

        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRect (x - 0.5f, plot.getY(), 1.0f, plot.getHeight());

        g.setColour (textDim.withAlpha (0.75f));
        g.drawText ("C" + juce::String (note / 12 - 1),
                    juce::Rectangle<float> (x - 16.0f, plot.getBottom() + 4.0f, 32.0f, 14.0f).toNearestInt(),
                    juce::Justification::centred);
    }

    // Una línea por cada resonador activo
    const auto& bank = processor.getBank();

    for (int v = 0; v < crystals::kNumVoices; ++v)
    {
        if (! bank.isVoiceActive (v))
            continue;

        const float pitch = bank.getVoicePitch (v);
        const float x = noteToX (pitch, plot);

        if (x < plot.getX() - 2.0f || x > plot.getRight() + 2.0f)
            continue;

        const float level = bank.getVoiceLevel (v);
        const float db = 20.0f * std::log10 (level + 1.0e-6f);
        const float energy = juce::jlimit (0.0f, 1.0f, (db + 66.0f) / 60.0f);

        const auto colour = accentAt ((pitch - (float) crystals::kMinNote) / (float) (crystals::kMaxNote - crystals::kMinNote));

        // "Cuerda" tenue, de arriba a abajo
        g.setColour (colour.withAlpha (0.26f));
        g.fillRect (x - 0.6f, plot.getY(), 1.2f, plot.getHeight());

        // Energía: crece desde abajo y brilla
        const float h = plot.getHeight() * (0.10f + 0.90f * energy);
        const float top = plot.getBottom() - h;

        g.setColour (colour.withAlpha (0.05f + 0.15f * energy));
        g.fillRect (x - 4.5f, top, 9.0f, h);

        g.setColour (colour.withAlpha (0.45f + 0.55f * energy));
        g.fillRect (x - 1.0f, top, 2.0f, h);

        if (energy > 0.5f)
        {
            g.setColour (juce::Colours::white.withAlpha ((energy - 0.5f) * 1.2f));
            g.fillRect (x - 0.5f, top, 1.0f, h);
        }
    }

    // Zonas fuera del rango (oscurecidas) con borde blanco fino
    const float low  = lowParam  != nullptr ? lowParam->load()  : (float) crystals::kMinNote;
    const float high = highParam != nullptr ? highParam->load() : (float) crystals::kMaxNote;
    const float xl = noteToX (std::min (low, high) - 0.6f, plot);
    const float xh = noteToX (std::max (low, high) + 0.6f, plot);

    g.setColour (juce::Colour (0xff04050a).withAlpha (0.86f));
    g.fillRect (b.getX(), b.getY(), juce::jmax (0.0f, xl - b.getX()), b.getHeight() - 20.0f);
    g.fillRect (xh, b.getY(), juce::jmax (0.0f, b.getRight() - xh), b.getHeight() - 20.0f);

    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.fillRect (xl - 0.5f, plot.getY(), 1.0f, plot.getHeight());
    g.fillRect (xh - 0.5f, plot.getY(), 1.0f, plot.getHeight());

    // Borde
    g.setColour (juce::Colours::white.withAlpha (0.07f));
    g.drawRoundedRectangle (b.reduced (0.5f), 16.0f, 1.0f);
}

} // namespace crystals::ui
