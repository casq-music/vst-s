#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

class ApexProcessor;

namespace apex::ui
{

// Fila de "fichas" con los módulos de la cadena, en orden. Clic = seleccionar;
// clic en el punto = bypass; "+" al final = agregar un módulo (menú Core / Modern / Vintage).
class ChainStrip : public juce::Component, private juce::Timer
{
public:
    explicit ChainStrip (ApexProcessor& p);
    ~ChainStrip() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    int getSelected() const noexcept { return selected; }
    void setSelected (int moduleIndex);

    std::function<void (int)> onSelectionChanged;    // índice del registro, o -1

private:
    void timerCallback() override;
    void layoutChips();
    void showAddMenu();

    struct Chip { int module; juce::Rectangle<float> bounds, power; };

    ApexProcessor& processor;
    std::vector<int> chainCache;
    std::vector<Chip> chips;
    juce::Rectangle<float> addButton;
    int selected = -1;
};

} // namespace apex::ui
