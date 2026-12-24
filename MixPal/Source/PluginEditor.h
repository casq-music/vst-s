#pragma once

#include "CasqStyle.h"

#include "PluginProcessor.h"
#include "UI/MixPalLookAndFeel.h"
#include "UI/Views.h"
#include "UI/Widgets.h"

#include <memory>

// Ventana de MixPal: el mismo plugin muestra la vista TRACK o la vista HUB según el modo.
class MixPalEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit MixPalEditor (MixPalProcessor&);
    ~MixPalEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override { casq::style::useSoftwareRenderer (*this); }   // dibujar con CPU en Windows

private:
    void timerCallback() override;
    void refreshStyleBox();
    void updateTexts();
    void layoutTrack (juce::Rectangle<int> area);
    void layoutHub (juce::Rectangle<int> area);
    void setModeVisibility();

    MixPalProcessor& proc;
    mixpal::ui::MixPalLookAndFeel lookAndFeel;      // primero: se destruye al final

    // Comunes
    juce::TextButton trackButton { "TRACK" }, hubButton { "HUB" };
    mixpal::ui::EqGraph graph;
    juce::ToggleButton activeButton { "PREVIEW" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> activeAttachment;
    mixpal::ui::LabelledKnob amountKnob, thrKnob, ratioKnob, attackKnob, releaseKnob, makeupKnob, warmthKnob, gainKnob;
    juce::ToggleButton compButton { "COMP" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compAttachment;

    // TRACK
    juce::ComboBox instrumentBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> instrumentAttachment;
    juce::TextButton listenButton { "LISTEN" }, tryLevelButton { "TRY LEVEL" };
    mixpal::ui::LabelledKnob hpfKnob, unmaskKnob;
    juce::ToggleButton hpfButton { "HPF" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> hpfAttachment;
    mixpal::ui::TextPanel recommendations { "RECOMMENDATIONS" };

    // HUB
    juce::ComboBox genreBox, styleBox, compareBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> genreAttachment, compareAttachment;
    juce::TextButton analyzeButton { "ANALYZE MIX" }, loadRefButton { "LOAD REF" };
    juce::TextButton myStyleButton { "MY STYLE" }, heardStyleButton { "HEARD" };
    mixpal::ui::TrackTable trackTable;
    mixpal::ui::TextPanel mixAdvice { "MIX ADVICE" }, masterPanel { "MASTER (PROCESSED HERE)" };
    mixpal::ui::LabelledKnob monoKnob, widthKnob, driveKnob, ceilingKnob;
    mixpal::ui::LabelledKnob inKnob, dryWetKnob, outKnob;     // generales de todo el plugin (como en Apex)
    juce::ToggleButton monoButton { "MONO BASS" }, limButton { "LIMITER" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoAttachment, limAttachment;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };

    juce::Rectangle<int> headerArea, knobPanel, statusArea;
    int shownStyleGenre = -1;
    juce::String styleSuggestionText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixPalEditor)
};
