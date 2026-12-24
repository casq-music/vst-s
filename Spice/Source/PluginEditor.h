#pragma once

#include "CasqStyle.h"

#include "PluginProcessor.h"
#include "PresetBar.h"
#include "UI/CurveView.h"
#include "UI/Knob.h"
#include "UI/SpiceLookAndFeel.h"

// La ventana del plugin, con la misma estética que Crystals:
// presets arriba, curva de saturación luminosa, y paneles SATURATION y TONE.
class SpiceEditor : public juce::AudioProcessorEditor
{
public:
    explicit SpiceEditor (SpiceProcessor&);
    ~SpiceEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override { casq::style::useSoftwareRenderer (*this); }   // dibujar con CPU en Windows

private:
    SpiceProcessor& audioProcessor;

    spice::ui::SpiceLookAndFeel lookAndFeel;     // se declara primero: se destruye al final

    casq::PresetBar presetBar;
    spice::ui::CurveView curveView;
    spice::ui::LabelledKnob driveKnob, mixKnob, outputKnob, lowKnob, highKnob;
    juce::ComboBox typeBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> typeAttachment;

    juce::Rectangle<int> headerArea, satPanel, tonePanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpiceEditor)
};
