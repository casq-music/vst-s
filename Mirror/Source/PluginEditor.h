#pragma once

#include "CasqStyle.h"

#include "PluginProcessor.h"
#include "PresetBar.h"
#include "UI/MirrorLookAndFeel.h"
#include "UI/SourceView.h"
#include "UI/Widgets.h"

#include <memory>

// Ventana de Mirror: vista del sonido arriba, controles abajo (PLAY, TIMBRE, AMP, VOICE).
class MirrorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MirrorEditor (MirrorProcessor&);
    ~MirrorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override { casq::style::useSoftwareRenderer (*this); }   // dibujar con CPU en Windows

private:
    void timerCallback() override;
    void chooseFile();
    void askTypeAndLoad (const juce::File& file);
    void askType (const juce::String& name, std::function<void (mirror::SourceType)> onChosen);
    void updateRecButton();

    MirrorProcessor& audioProcessor;

    // Debe declararse primero para destruirse al final
    mirror::ui::MirrorLookAndFeel lookAndFeel;

    mirror::ui::SourceView sourceView;
    casq::PresetBar presetBar;
    mirror::ui::EnvelopeView envelopeView;

    mirror::ui::LabelledKnob startKnob, endKnob, speedKnob, loopStartKnob, loopEndKnob, coarseKnob, fineKnob;
    mirror::ui::LabelledKnob sinesKnob, noiseKnob, brightKnob, formantKnob, inharmKnob;
    mirror::ui::LabelledKnob attackKnob, decayKnob, sustainKnob, releaseKnob;
    mirror::ui::LabelledKnob voicesKnob, unisonKnob, detuneKnob, widthKnob, glideKnob, velocityKnob;
    mirror::ui::LabelledKnob outKnob;

    juce::TextButton loadButton { "LOAD SAMPLE" }, recButton { "REC" }, checkButton { "CHECK FILE" };
    std::unique_ptr<juce::FileChooser> checkChooser;
    void chooseFileToCheck();
    void showSampleReport (const juce::File& file, bool afterFailedLoad);
    juce::ComboBox typeBox, qualityBox, rootBox, loopBox;
    juce::ToggleButton flatButton { "FLAT" }, keepButton { "KEEP FORMANTS" };

    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<ComboAttachment> typeAttachment, qualityAttachment, rootAttachment, loopAttachment;
    std::unique_ptr<ButtonAttachment> flatAttachment, keepAttachment;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };

    juce::Rectangle<int> headerArea, barArea, playPanel, timbrePanel, ampPanel, voicePanel;
    juce::Rectangle<int> typeCaption, qualityCaption, rootCaption;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MirrorEditor)
};
