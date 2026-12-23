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
    juce::Rectangle<float> buttonBounds (int v, bool solo) const;
    void toggle (int v, const char* which);
    bool isOn (int v, const char* which) const;
    static constexpr float buttonRowHeight = 30.0f;

    PulseProcessor& processor;
    int selected = 0;
    std::array<float, 8> glow {};
    std::array<int, 8> lastHits {};
    juce::uint32 lastSwitches = 0;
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
    std::array<float, 8> lastParams {};
};

} // namespace pulse::ui
