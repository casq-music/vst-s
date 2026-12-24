#pragma once

#include "CasqStyle.h"

#include "PluginProcessor.h"
#include "PresetBar.h"
#include "UI/Analyzer.h"
#include "UI/ApexLookAndFeel.h"
#include "UI/ChainStrip.h"
#include "UI/Knob.h"
#include "UI/ModulePanel.h"

// Ventana de Apex: cabecera (presets, entrada/salida), analizador con medidores,
// cadena de módulos y el panel del módulo seleccionado.
class ApexEditor : public juce::AudioProcessorEditor
{
public:
    explicit ApexEditor (ApexProcessor&);
    ~ApexEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override { casq::style::useSoftwareRenderer (*this); }   // dibujar con CPU en Windows

private:
    ApexProcessor& audioProcessor;

    apex::ui::ApexLookAndFeel lookAndFeel;        // se declara primero: se destruye al final

    casq::PresetBar presetBar;
    apex::ui::LabelledKnob inKnob, mixKnob, outKnob;
    apex::ui::Analyzer analyzer;
    apex::ui::ChainStrip chainStrip;
    apex::ui::ModulePanel modulePanel;

    juce::Rectangle<int> headerArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ApexEditor)
};
