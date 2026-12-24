#pragma once

#include "CasqStyle.h"

#include "PluginProcessor.h"
#include "UI/BalanceLookAndFeel.h"
#include "UI/Knob.h"
#include "UI/ResponseGraph.h"

#include <memory>
#include <vector>

class BalanceEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit BalanceEditor (BalanceProcessor&);
    ~BalanceEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override { casq::style::useSoftwareRenderer (*this); }   // dibujar con CPU en Windows

private:
    void timerCallback() override;
    void rebuildPresetList();
    void stepPreset (int direction);
    void refreshInfo (const DisplayCurves&);

    BalanceProcessor& audioProcessor;

    balance::ui::BalanceLookAndFeel lookAndFeel;       // se declara primero: se destruye al final

    balance::ui::ResponseGraph graph;

    juce::ComboBox presetBox, phaseBox, channelsBox;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, rescanButton { "Rescan" }, folderButton { "Folder" };
    juce::ToggleButton bypassButton { "BYPASS" }, safeButton { "SAFE HIGHS" };

    balance::ui::LabelledKnob strengthKnob, bassKnob, trebleKnob, boostKnob;
    juce::Label infoLabel, noteLabel;

    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<ComboAttachment> phaseAttachment, channelsAttachment;
    std::unique_ptr<ButtonAttachment> bypassAttachment, safeAttachment;

    std::vector<juce::String> itemNames;               // indice = id del combo (1 = sin correccion)
    std::vector<int> selectableIds;
    int lastDisplayVersion = -1;
    juce::Rectangle<int> headerArea, bottomPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BalanceEditor)
};
