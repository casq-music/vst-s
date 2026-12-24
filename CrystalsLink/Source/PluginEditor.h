#pragma once

#include "CasqStyle.h"

#include "PluginProcessor.h"
#include "UI/CrystalsLookAndFeel.h"
#include "UI/Widgets.h"

// Ventana chica: canal, notas que se están enviando y si hay un Crystals escuchando.
class CrystalsLinkEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CrystalsLinkEditor (CrystalsLinkProcessor&);
    ~CrystalsLinkEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override { casq::style::useSoftwareRenderer (*this); }   // dibujar con CPU en Windows

private:
    void timerCallback() override;

    CrystalsLinkProcessor& proc;
    crystals::ui::CrystalsLookAndFeel lookAndFeel;
    juce::ComboBox channelBox;
    crystals::ui::LabelledKnob glideKnob;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> channelAttachment;

    juce::Rectangle<int> headerArea, notesArea, statusArea;
    std::uint16_t shownHeld = 0xFFFF, shownLatched = 0xFFFF;
    bool shownListening = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrystalsLinkEditor)
};
