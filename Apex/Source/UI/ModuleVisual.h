#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <vector>

#include "../Dsp/Modules.h"

class ApexProcessor;

namespace apex::ui
{

// Gráfico dinámico del módulo seleccionado:
//   Response  -> curva de respuesta en frecuencia (EQs, Clarity, Stabilizer, Spectral Shaper...)
//   Scope     -> vectorscopio + medidor de correlación (Imager)
//   History   -> historial de reducción de ganancia / actividad (compresores, limitadores, transitorios)
//   Transfer  -> curva entrada -> salida (Exciter)
class ModuleVisual : public juce::Component, private juce::Timer
{
public:
    enum class Kind { none, response, scope, history, transfer };

    explicit ModuleVisual (ApexProcessor& p);
    ~ModuleVisual() override;

    static Kind kindFor (int moduleIndex);

    void setModule (int moduleIndex);
    void setActive (bool shouldRun);        // apagado = no se calcula ni se dibuja nada
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    void paintResponse (juce::Graphics&, juce::Rectangle<float>);
    void paintScope (juce::Graphics&, juce::Rectangle<float>);
    void paintHistory (juce::Graphics&, juce::Rectangle<float>);
    void paintTransfer (juce::Graphics&, juce::Rectangle<float>);

    ApexProcessor& processor;
    int module = -1;
    Kind kind = Kind::none;
    bool active = false;

    std::vector<double> freqs, response, settingsCurve, sideCurve;
    bool hasSide = false;

    // Copia privada del módulo: recibe los valores de los knobs directamente, así la curva
    // responde aunque el DAW no esté pasando audio.
    std::unique_ptr<apex::Module> preview;
    std::vector<float> previewValues;
    bool usesPreview = false, usesLive = false;

    static constexpr int kScopePoints = 2048;
    std::vector<float> scopeBuf = std::vector<float> (kScopePoints * 2, 0.0f);
    std::vector<float> pull = std::vector<float> (8192, 0.0f);
    int scopePos = 0;
    float correlation = 0.0f;

    static constexpr int kHistory = 180;
    std::array<float, kHistory> history {};
    int historyPos = 0;
};

} // namespace apex::ui
