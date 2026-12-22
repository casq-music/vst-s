#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "Dsp/Filters.h"
#include "Dsp/Spectrum.h"

class MixPalProcessor;

namespace mixpal::ui
{

//==============================================================================
// Gráfico principal: analizador (entrada/salida), curva de EQ con nodos que se arrastran,
// y la curva objetivo (instrumento en TRACK, estilo o referencia en HUB).
class EqGraph : public juce::Component
{
public:
    explicit EqGraph (MixPalProcessor& p);

    void update();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> plot() const;
    float xForFreq (float hz) const;
    float freqForX (float x) const;
    float yForEq (float db) const;
    float eqForY (float y) const;
    float yForSpec (float db) const;
    int nodeAt (juce::Point<float> p) const;         // 0..6 bandas, 7 = HPF, -1 nada
    juce::Point<float> nodePosition (int node) const;
    void setParam (const juce::String& id, float value);

    MixPalProcessor& proc;
    std::array<float, SpectrumAnalyzer::kDisplayPoints> specIn {}, specOut {};
    int dragging = -1, hovering = -1;
};

//==============================================================================
// Lista de textos (recomendaciones) con viñetas y ajuste de línea
class TextPanel : public juce::Component
{
public:
    explicit TextPanel (juce::String title);

    void setLines (const std::vector<juce::String>& lines, int highlightFirst = 0);
    void setEmptyText (const juce::String& t) { emptyText = t; }
    void paint (juce::Graphics&) override;

private:
    juce::String title, emptyText;
    std::vector<juce::String> lines;
    int highlight = 0;
};

//==============================================================================
// HUB: tabla de pistas (nombre, tipo, nivel actual vs objetivo, recomendación)
class TrackTable : public juce::Component
{
public:
    explicit TrackTable (MixPalProcessor& p);
    void update();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    MixPalProcessor& proc;
    juce::TextButton allButton { "ALL PREVIEWS" };
    struct PreviewHit { juce::Rectangle<float> area; std::uint64_t id; bool on; };
    std::vector<PreviewHit> hits;
};

} // namespace mixpal::ui
