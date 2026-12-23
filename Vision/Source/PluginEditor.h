#pragma once

#include "PluginProcessor.h"
#include "PresetBar.h"
#include "UI/Engine.h"
#include "UI/Modules.h"
#include "UI/VisionLookAndFeel.h"

#include <array>
#include <memory>

// Ventana de Vision: barra superior (presets, módulos, calidad) y los módulos en grilla.
// Doble clic en el título de un módulo = pantalla completa.
class VisionEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit VisionEditor (VisionProcessor&);
    ~VisionEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void layoutModules();
    void toggleSolo (int index);
    std::array<int, 9> getOrder() const;
    void setOrder (const std::array<int, 9>&);
    void moveModule (int index, int targetIndex);           // poner "index" en el lugar de "targetIndex"
    void paintOverChildren (juce::Graphics&) override;
    void parentHierarchyChanged() override;
    void useSoftwareRenderer();
    int currentQuality() const;

    VisionProcessor& audioProcessor;
    vision::ui::VisionLookAndFeel lookAndFeel;          // primero: se destruye al final

    vision::ui::Engine engine;
    casq::PresetBar presetBar;
    juce::ComboBox qualityBox;
    juce::OwnedArray<juce::ToggleButton> moduleButtons;
    juce::OwnedArray<vision::ui::Module> modules;

    using ComboAttachment  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    std::unique_ptr<ComboAttachment> qualityAttachment;
    juce::OwnedArray<ButtonAttachment> buttonAttachments;

    juce::Rectangle<int> headerArea, barArea, contentArea, qualityCaption;
    int64_t layoutKey = -1;
    int lastMask = -1;
    int dragging = -1, dropTarget = -1;
    int timerHz = 0;
    double lastTime = 0.0, minIntervalMs = 0.0, lastTick = 0.0;
    std::array<double, 7> recentCost {};          // costo de los últimos cuadros (ms)
    int costPos = 0, lateTicks = 0;
    bool rendererSet = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VisionEditor)
};
