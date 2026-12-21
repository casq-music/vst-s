#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "PresetManager.h"

namespace casq
{

// Barra de presets:  [<] [ Nombre del preset  v ] [>] [SAVE]
// SAVE abre un menú: Guardar (sobrescribe el preset actual del usuario), Guardar como nuevo,
// Borrar y Abrir la carpeta de presets.
class PresetBar : public juce::Component, private juce::Timer
{
public:
    explicit PresetBar (PresetManager& manager);
    ~PresetBar() override;

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    void refreshList();
    void step (int direction);
    void showSaveMenu();
    void askNameAndSave (const juce::String& suggested);
    void saveWithOverwriteCheck (const juce::String& name);
    void confirmDelete (const juce::String& name);

    PresetManager& manager;
    std::vector<PresetManager::Entry> entries;          // id del combo = posición + 1

    juce::ComboBox box;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, saveButton { "SAVE" };

    juce::String shownName;
    PresetManager::Kind shownKind = PresetManager::Kind::init;
    juce::Component::SafePointer<juce::AlertWindow> nameDialog;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetBar)
};

} // namespace casq
