#pragma once

#include "PluginProcessor.h"
#include "PresetBar.h"
#include "UI/Knob.h"
#include "UI/Pads.h"
#include "UI/PulseLookAndFeel.h"

// Ventana de Pulse:
//   arriba: logo, presets, Velocity y Volume
//   los 8 pads (clic = tocar y elegir la voz)
//   abajo: forma del golpe de la voz elegida y sus controles
class PulseEditor : public juce::AudioProcessorEditor
{
public:
    explicit PulseEditor (PulseProcessor&);
    ~PulseEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;

private:
    void selectVoice (int voice);
    void useSoftwareRenderer();       // en Windows: dibujar con CPU (Direct2D + repintados seguidos trababa Live)
    void layoutVoiceKnobs();

    PulseProcessor& audioProcessor;

    pulse::ui::PulseLookAndFeel lookAndFeel;     // se declara primero: se destruye al final

    casq::PresetBar presetBar;
    pulse::ui::LabelledKnob volumeKnob, velocityKnob;
    pulse::ui::PadGrid pads;
    pulse::ui::HitView hitView;

    // Controles de la voz elegida (se recrean al cambiar de voz)
    std::array<std::unique_ptr<pulse::ui::LabelledKnob>, 8> voiceKnobs;
    juce::ComboBox waveBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> waveAttachment;

    juce::Rectangle<int> headerArea, knobPanel;
    int selectedVoice = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PulseEditor)
};
