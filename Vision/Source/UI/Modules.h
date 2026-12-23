#pragma once

#include "Engine.h"
#include "Theme.h"

#include <array>
#include <functional>
#include <random>

namespace vision::ui
{

//==============================================================================
// Base de los módulos: panel con encabezado (nombre + botón de opciones "•••").
// Doble clic en el encabezado = pantalla completa / volver a la grilla.
class Module : public juce::Component
{
public:
    Module (VisionProcessor& p, int index, juce::Colour accent, juce::StringArray optionIDs);

    virtual void update (Engine& engine) = 0;           // una vez por cuadro (solo si está visible)
    int getIndex() const noexcept { return moduleIndex; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    std::function<void (int)> onToggleSolo;
    // Reordenar: arrastrar el encabezado sobre otro módulo (o "Move earlier / later" en el menú)
    std::function<void (int, juce::Point<int>)> onDragHeader;      // posición en coordenadas de pantalla
    std::function<void (int, juce::Point<int>)> onDropHeader;
    std::function<void (int, int)> onMove;                          // índice, dirección -1 / +1
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    static constexpr int kHeader = 22;

protected:
    virtual void paintContent (juce::Graphics&, juce::Rectangle<int> area) = 0;
    virtual void addExtraMenuItems (juce::PopupMenu&) {}
    virtual void handleExtraMenuItem (int) {}

    // Zoom con la rueda del mouse (se guarda con el proyecto). Doble clic en el área = volver a 1x.
    // Doble clic en el área del módulo: reinicia el gráfico (historial, picos, estelas) y el zoom
    virtual void resetDisplay() {}
    // Opciones que solo tienen sentido en ciertos casos se ocultan del menú
    virtual bool isOptionVisible (const juce::String&) const { return true; }
    virtual juce::Range<float> zoomRange() const { return {}; }      // vacío = sin zoom
    virtual void zoomChanged (float /*oldZoom*/, juce::Point<int> /*mouse*/) {}
    float zoom() const;
    void setZoom (float z);
    void drawZoomBadge (juce::Graphics&, juce::Rectangle<int> area) const;

    juce::Rectangle<int> content() const { return getLocalBounds().withTrimmedTop (kHeader).reduced (6, 4); }
    int choice (const char* id) const;
    bool flag (const char* id) const { return choice (id) != 0; }

    VisionProcessor& proc;
    const int moduleIndex;
    const juce::Colour accent;
    juce::StringArray options;
    juce::Rectangle<int> menuButton;
    double zoomShownAt = -10000.0;
    bool draggingHeader = false;

private:
    void showMenu();
};

//==============================================================================
// Tiempo de dibujo acumulado (ms) desde el último cuadro: el editor lo usa para bajar los cuadros
// por segundo si dibujar cuesta mucho, y así nunca bloquear la interfaz del DAW.
inline double& paintCostMs() { static double v = 0.0; return v; }

// Imágenes que se escriben píxel a píxel en cada cuadro: siempre en memoria (no en la GPU),
// si no, en Windows cada cuadro obliga a copiar la imagen de vuelta desde la tarjeta de video.
inline juce::Image makeCpuImage (int w, int h)
{
    return juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
}

//==============================================================================
// Utilidades de dibujo
float freqToNorm (float hz, float lo = 20.0f, float hi = 20000.0f);
float normToFreq (float t, float lo = 20.0f, float hi = 20000.0f);
void drawFreqGrid (juce::Graphics&, juce::Rectangle<float> area, bool labels, float lo = 20.0f, float hi = 20000.0f);
void glowStroke (juce::Graphics&, const juce::Path&, juce::Colour, float width, float glow);
juce::ColourGradient frequencyGradient (float x0, float x1, float y, float alpha);
juce::String dbText (float db, int decimals = 1);

//==============================================================================
class SpectrumModule : public Module
{
public:
    explicit SpectrumModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;
    void mapColumns (const std::vector<float>& power, std::vector<float>& out, bool peak) const;

    struct Curve { std::vector<float> db, avg, hold, holdAge; };
    void ballistics (Curve&, const std::vector<float>& fresh, bool peak, float dt);

    juce::Range<float> zoomRange() const override { return { 1.0f, 20.0f }; }
    void zoomChanged (float oldZoom, juce::Point<int> mouse) override;
    // Área del gráfico: los números van afuera (izquierda dB, abajo Hz) para no tapar la curva
    static juce::Rectangle<int> plotArea (juce::Rectangle<int> c) { return c.withTrimmedLeft (30).withTrimmedBottom (15); }
    // Rango de frecuencias visible (según zoom y centro)
    float viewLo() const;
    float viewHi() const;

    void resetDisplay() override { a.db.clear(); b.db.clear(); flash = 0.0f; }
    Curve a, b;
    std::vector<float> scratch, sum;
    bool twoCurves = false;
    int width = 0;
    double fs = 48000.0;
    int fftN = 0;
    float flash = 0.0f, energyAvg = -100.0f;
};

//==============================================================================
class SpectrogramModule : public Module
{
public:
    explicit SpectrogramModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;
    void writeColumn (const std::vector<float>& power, double fs, int fftSize);

    void resetDisplay() override { image = {}; writeX = 0; nextAt = 0; }
    juce::Image image;
    int writeX = 0;
    uint64_t nextAt = 0;
    StereoSpectrum fft;
    std::vector<float> bufL, bufR, acc;
    std::array<uint32_t, 256> lut {};
    int lutStyle = -1;
    int lastRange = 80;
};

//==============================================================================
class VectorscopeModule : public Module
{
public:
    explicit VectorscopeModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;

    juce::Range<float> zoomRange() const override { return { 0.25f, 16.0f }; }

    void resetDisplay() override { image = {}; gainPeak = 0.5f; sLL = sRR = sLR = 0.0f; correlation = 1.0f; }
    juce::Image image;
    float gainPeak = 0.5f, correlation = 1.0f, sLL = 0, sRR = 0, sLR = 0, glow = 0.0f;
};

//==============================================================================
class LoudnessModule : public Module
{
public:
    explicit LoudnessModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;
    void addExtraMenuItems (juce::PopupMenu&) override;
    void handleExtraMenuItem (int) override;
    float target() const;

    void resetDisplay() override;
    std::vector<float> histM, histS;                 // 10 Hz
    int histPos = 0, histCount = 0;
    double tick = 0.0;
    int seenResets = -1;
    float valM = -120, valS = -120, valI = -120, lra = 0, tp = -120;
};

//==============================================================================
class MetersModule : public Module
{
public:
    explicit MetersModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;

    void resetDisplay() override { meters = {}; tpL = tpR = -120.0f; cLL = cRR = cLR = 0.0; corr = 1.0f; balance = 0.0f; }
    struct Meter { float peak = -120, rms = -120, hold = -120, holdAge = 0; double ms = 0; };
    std::array<Meter, 4> meters;                      // L R M S
    float tpL = -120, tpR = -120, tpHoldAge = 0;
    float corr = 1.0f, balance = 0.0f;
    double cLL = 0, cRR = 0, cLR = 0;
};

//==============================================================================
class ScopeModule : public Module
{
public:
    explicit ScopeModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;

    juce::Range<float> zoomRange() const override { return { 0.5f, 32.0f }; }

    void resetDisplay() override { prevShape.clear(); peak = 0.0f; }
    std::vector<float> l, r, trig, prevShape;
    int shown = 0, start = 0;
    float peak = 0.0f;
};

//==============================================================================
class StereoBandsModule : public Module
{
public:
    explicit StereoBandsModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;

    void resetDisplay() override { width.clear(); corr.clear(); level.clear(); }
    std::vector<StereoBand> bands;
    std::vector<float> width, corr, level;
};

//==============================================================================
class NotesModule : public Module
{
public:
    explicit NotesModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;

    void resetDisplay() override { recent = {}; freq = cents = clarity = 0.0f; note = -1; lostFor = 10.0f; chromaFast = {}; chromaSlow = {}; key = {}; }
    PitchDetector detector;
    std::vector<float> mono, bufL, bufR;
    std::array<float, 5> recent {};
    int recentPos = 0;
    float freq = 0.0f, cents = 0.0f, clarity = 0.0f, lostFor = 10.0f;
    int note = -1;
    std::array<float, 12> chromaFast {}, chromaSlow {};
    KeyEstimate key;
};

//==============================================================================
// Experimental: escenas tipo visualizador de Windows Media Player, que cambian al azar
class VisualizerModule : public Module
{
public:
    explicit VisualizerModule (VisionProcessor&);
    void update (Engine&) override;

private:
    void paintContent (juce::Graphics&, juce::Rectangle<int>) override;
    void pickScene (bool random);
    void drawScene (juce::Graphics&, float w, float h);
    juce::Colour cycle (float offset, float bright = 1.0f) const;

    enum Scene { starburst = 0, tunnel, ribbons, kaleidoscope, fountain, numScenes };
    juce::Range<float> zoomRange() const override { return { 0.3f, 4.0f }; }
    // "Change" solo aplica con la escena en Random
    bool isOptionVisible (const juce::String& id) const override { return id != "vzChange" || choice ("vzScene") == 0; }

    void resetDisplay() override { front = {}; back = {}; particles.clear(); }
    juce::Image front, back;
    int scene = starburst;
    double sceneTime = 0.0, sceneLength = 30.0, time = 0.0, sinceBeat = 1.0, labelTime = 0.0;
    float frameScale = 1.0f, ringTimer = 0.0f, bass = 0, mid = 0, high = 0, bassAvg = 0, beat = 0, level = 0, levelSlow = 0, hue = 0, rot = 0;
    std::array<float, 48> bandsNow {};
    std::vector<float> wave, waveR;

    struct Particle { float x, y, vx, vy, life, size, hue, energy; };
    std::vector<Particle> particles;
    std::mt19937 rng { 1234u };
};

} // namespace vision::ui
