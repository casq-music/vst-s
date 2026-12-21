#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <vector>

#include "Knob.h"
#include "ModuleVisual.h"

class ApexProcessor;

namespace apex::ui
{

// Panel con los controles del módulo seleccionado (se construye a partir del registro).
class ModulePanel : public juce::Component, private juce::Timer
{
public:
    explicit ModulePanel (ApexProcessor& p);
    ~ModulePanel() override;

    void setModule (int moduleIndex);         // -1 = ninguno
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void move (int direction);
    void removeModule();

    ApexProcessor& processor;
    int module = -1;

    std::vector<std::unique_ptr<LabelledKnob>> knobs;
    std::vector<std::unique_ptr<juce::ComboBox>> combos;
    std::vector<std::unique_ptr<juce::Label>> comboLabels;
    std::vector<std::unique_ptr<juce::ToggleButton>> toggles;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> comboAttachments;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> toggleAttachments;
    std::vector<juce::Component*> cells;      // en el orden del registro

    juce::TextButton leftButton { "<" }, rightButton { ">" }, removeButton { "Remove" };
    juce::TextButton captureRefButton { "Learn reference" }, captureMixButton { "Learn my mix" }, clearMatchButton { "Clear" };

    juce::String meterText;

    ModuleVisual visual;
    juce::ToggleButton visualsButton { "VISUALS" };
    bool showVisual = false;
};

} // namespace apex::ui
