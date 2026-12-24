#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace crystals::ui
{

// Aspecto general: knobs con arco luminoso, menús oscuros y botón MIDI tipo píldora.
class CrystalsLookAndFeel : public juce::LookAndFeel_V4
{
public:
    CrystalsLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    void drawButtonText (juce::Graphics&, juce::TextButton&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    // Los menús se abren DENTRO de la ventana del plugin (no como ventana aparte): en Windows cada ventana

    // nueva arrancaba con la tarjeta gráfica (Direct2D) y eso trababa 1-2 s al abrir un menú.

    juce::Component* getParentComponentForMenuOptions (const juce::PopupMenu::Options& options) override

    {

        if (auto* parent = options.getParentComponent()) return parent;

        if (auto* target = options.getTargetComponent()) return target->getTopLevelComponent();

        return nullptr;

    }
    // Texto de los menús (cápsulas): mismo tamaño en todos; si no cabe, termina en "..." (nunca se aprieta la letra)
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;



    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
};

} // namespace crystals::ui
