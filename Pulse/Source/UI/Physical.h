#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Utilidades del estilo "físico" de Pulse: sombras, biseles y cavidades.
namespace pulse::ui::phys
{
    inline juce::Path rounded (juce::Rectangle<float> r, float radius)
    {
        juce::Path p;
        p.addRoundedRectangle (r, radius);
        return p;
    }

    inline void dropShadow (juce::Graphics& g, const juce::Path& shape, float alpha, int radius, juce::Point<int> offset)
    {
        juce::DropShadow (juce::Colours::black.withAlpha (alpha), radius, offset).drawForPath (g, shape);
    }

    // Sombra interior: para cavidades (pantalla, paneles hundidos)
    inline void innerShadow (juce::Graphics& g, juce::Rectangle<float> r, float radius, float alpha, int blur, juce::Point<int> offset)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (rounded (r, radius));
        juce::Path frame;
        frame.addRectangle (r.expanded (60.0f));
        frame.setUsingNonZeroWinding (false);
        frame.addRoundedRectangle (r, radius);
        juce::DropShadow (juce::Colours::black.withAlpha (alpha), blur, offset).drawForPath (g, frame);
    }

    // Bisel: luz arriba, sombra abajo (para piezas que sobresalen)
    inline void bevel (juce::Graphics& g, juce::Rectangle<float> r, float radius, float lightAlpha, float shadeAlpha)
    {
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (lightAlpha), r.getX(), r.getY(),
                                                 juce::Colours::black.withAlpha (shadeAlpha), r.getX(), r.getBottom(), false));
        g.drawRoundedRectangle (r.reduced (0.6f), radius, 1.2f);
    }
}
