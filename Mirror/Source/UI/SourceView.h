#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

#include "Dsp/Model.h"

class MirrorProcessor;

namespace mirror::ui
{

// Vista grande del sonido recreado:
//  - Aditivo: cada parcial es una línea luminosa (tiempo -> frecuencia), con el ruido como neblina.
//  - Espectral: espectrograma.
// Debajo, la forma de onda reflejada ("mirror"). Encima, inicio, loop y la posición de cada voz.
// Se puede soltar un archivo de audio encima; arrastrar mueve el punto de inicio.
class SourceView : public juce::Component, public juce::FileDragAndDropTarget, public juce::TextDragAndDropTarget
{
public:
    explicit SourceView (MirrorProcessor& processor);

    std::function<void (const juce::File&)> onFileDropped;
    std::function<void()> onLoadClicked;

    void update();          // llamado por el timer de la ventana

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray& files, int, int) override;

    // Algunos programas arrastran la ruta del archivo como texto
    bool isInterestedInTextDrag (const juce::String& text) override;
    void textDragEnter (const juce::String&, int, int) override { dragOver = true; repaint(); }
    void textDragExit (const juce::String&) override { dragOver = false; repaint(); }
    void textDropped (const juce::String& text, int, int) override;

private:
    void rebuildImage();
    juce::Rectangle<int> plotArea() const;
    float freqToY (float hz, float top, float height) const;
    void setMarkerFromX (float x);

    MirrorProcessor& proc;
    std::shared_ptr<const Model> model;
    int shownVersion = -1;
    juce::Image image;
    bool imageDirty = true;
    bool dragOver = false;

    float heads[16] {};
    int numHeads = 0;
    float start = 0.0f, end = 1.0f, loopA = 0.0f, loopB = 1.0f;
    juce::String draggingParam;      // "start" o "end"
    int loopMode = 0;
    bool analysing = false;
    int pulse = 0;
};

} // namespace mirror::ui
