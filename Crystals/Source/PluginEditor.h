#pragma once

#include "CasqStyle.h"

#include "PluginProcessor.h"
#include "PresetBar.h"
#include "UI/SpectrumView.h"
#include "UI/CrystalsLookAndFeel.h"
#include "UI/Widgets.h"

#include <array>
#include <memory>

// La ventana del plugin: espectro luminoso arriba, controles abajo.
class CrystalsEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CrystalsEditor (CrystalsProcessor&);
    ~CrystalsEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override { casq::style::useSoftwareRenderer (*this); }   // dibujar con CPU en Windows

private:
    void timerCallback() override;
    void noteClicked (int pitchClass);
    void refreshNotes (std::uint16_t mask);

    CrystalsProcessor& audioProcessor;

    // Debe declararse primero para destruirse al final
    crystals::ui::CrystalsLookAndFeel lookAndFeel;

    crystals::ui::SpectrumView spectrum;

    crystals::ui::LabelledKnob depthKnob, decayKnob, spreadKnob;
    crystals::ui::LabelledKnob shiftKnob, driftKnob, tiltKnob, glideKnob;
    crystals::ui::LabelledKnob outKnob;
    casq::PresetBar presetBar;
    crystals::ui::RangeBar rangeBar;

    juce::ComboBox rootBox, scaleBox, typeBox, linkBox;
    juce::ToggleButton midiButton { "MIDI" };
    std::array<std::unique_ptr<crystals::ui::NoteButton>, 12> noteButtons;
    juce::Label noteCaption;

    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<ComboAttachment> rootAttachment, scaleAttachment, typeAttachment, linkAttachment;
    std::unique_ptr<ButtonAttachment> midiAttachment;

    juce::Rectangle<int> headerArea, leftPanel, midPanel, rightPanel;
    std::uint16_t shownMask = 0xFFFF;      // fuerza la primera actualización
    int shownLinkState = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrystalsEditor)
};
