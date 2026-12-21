#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Colores y utilidades de estilo (los mismos de los demás plugins CASQ).
namespace mirror::ui
{
    inline const juce::Colour bgTop      { 0xff0b0c12 };
    inline const juce::Colour bgBottom   { 0xff07080c };
    inline const juce::Colour panel      { 0xff12131b };
    inline const juce::Colour panelHi    { 0xff1b1d29 };
    inline const juce::Colour outline    { 0xff2a2d3d };
    inline const juce::Colour text       { 0xffe8ebf7 };
    inline const juce::Colour textDim    { 0xff7f869c };
    inline const juce::Colour cyan       { 0xff61ffbd };   // acento 1: verde CASQ #61FFBD
    inline const juce::Colour violet     { 0xffbd61ff };   // acento 2: morado CASQ #BD61FF

    inline juce::Colour accentAt (float t)
    {
        return cyan.interpolatedWith (violet, juce::jlimit (0.0f, 1.0f, t));
    }

    inline juce::Font font (float height, bool bold = false)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }
}
