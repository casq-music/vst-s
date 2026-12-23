#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

class PulseProcessor;

namespace pulse::ui
{

// Los 8 pads: clic = tocar y seleccionar la voz para editarla. Se iluminan cuando suenan (MIDI o clic).
// Más arriba en el pad = golpe más fuerte.
class PadGrid : public juce::Component, private juce::Timer
{
public:
    explicit PadGrid (PulseProcessor&);

    std::function<void (int)> onSelect;
    void setSelected (int voice);
    int getSelected() const { return selected; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    juce::Rectangle<float> padBounds (int v) const;

    PulseProcessor& processor;
    int selected = 0;
    std::array<float, 8> glow {};
    std::array<int, 8> lastHits {};
};

// Dibujo de la forma del golpe de la voz seleccionada (se recalcula al mover un control)
class HitView : public juce::Component, private juce::Timer
{
public:
    explicit HitView (PulseProcessor&);

    void setVoice (int voice);
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    void recompute();

    PulseProcessor& processor;
    int voice = 0;
    bool haveShape = false;
    float lengthSeconds = 1.0f;
    std::vector<float> highs, lows;     // máximo y mínimo por columna (-1..1)
    std::array<float, 7> lastParams {};
};

} // namespace pulse::ui
