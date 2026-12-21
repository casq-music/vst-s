#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "../PluginProcessor.h"

namespace balance::ui
{

// Gráfico de respuesta en frecuencia (20 Hz - 20 kHz, +-16 dB):
//   violeta = desviación del audífono respecto a su objetivo
//   cian    = corrección que aplica el plugin
//   blanco  = resultado (desviación + corrección): cuanto más cerca de 0 dB, más plano
class ResponseGraph : public juce::Component
{
public:
    void setCurves (const DisplayCurves& newData);
    void paint (juce::Graphics&) override;

private:
    juce::Rectangle<float> plotArea() const;
    float freqToX (double f, juce::Rectangle<float> r) const;
    float dbToY (double db, juce::Rectangle<float> r) const;
    juce::Path makePath (const std::vector<float>& freq, const std::vector<float>& db,
                         juce::Rectangle<float> r, float addDb = 0.0f) const;

    DisplayCurves data;
    bool lrDiffer = false;
};

} // namespace balance::ui
