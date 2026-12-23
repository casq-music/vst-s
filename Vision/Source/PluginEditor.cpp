#include "PluginEditor.h"
#include "UI/Theme.h"

using namespace vision::ui;

namespace
{
    const juce::Colour moduleColours[9] { sky, violet, cyan, yellow, pink, green, violet, yellow, pink };
    const char* buttonNames[9] { "SPECTRUM", "SPECTROGRAM", "VECTOR", "LOUDNESS", "METERS", "SCOPE", "STEREO", "NOTES", "VISUALIZER" };
    const float moduleWeights[9] { 2.0f, 2.0f, 1.0f, 1.5f, 0.8f, 1.5f, 1.4f, 1.2f, 1.6f };
    const int fpsByQuality[4] { 25, 40, 60, 60 };
}

VisionEditor::VisionEditor (VisionProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), engine (p), presetBar (p.presetManager)
{
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (presetBar);

    qualityBox.addItemList ({ "Low", "Medium", "High", "Ultra" }, 1);
    qualityBox.setTooltip ("Analysis quality: FFT size, frame rate and resolution. Lower it to save CPU.");
    addAndMakeVisible (qualityBox);
    qualityAttachment = std::make_unique<ComboAttachment> (p.apvts, "quality", qualityBox);

    for (int i = 0; i < 9; ++i)
    {
        auto* b = moduleButtons.add (new juce::ToggleButton (buttonNames[i]));
        b->setColour (juce::ToggleButton::tickColourId, moduleColours[i]);
        b->setTooltip ("Show / hide " + VisionProcessor::moduleNames()[i]);
        addAndMakeVisible (b);
        buttonAttachments.add (new ButtonAttachment (p.apvts, VisionProcessor::moduleParamID (i), *b));
    }

    modules.add (new SpectrumModule (p));
    modules.add (new SpectrogramModule (p));
    modules.add (new VectorscopeModule (p));
    modules.add (new LoudnessModule (p));
    modules.add (new MetersModule (p));
    modules.add (new ScopeModule (p));
    modules.add (new StereoBandsModule (p));
    modules.add (new NotesModule (p));
    modules.add (new VisualizerModule (p));
    for (auto* m : modules)
    {
        m->onToggleSolo = [this] (int index) { toggleSolo (index); };
        addChildComponent (m);
    }

    const int w = (int) p.apvts.state.getProperty ("uiW", 1280);
    const int h = (int) p.apvts.state.getProperty ("uiH", 780);
    setResizable (true, true);
    setResizeLimits (960, 560, 3000, 2000);
    setSize (w, h);

    lastTime = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (fpsByQuality[currentQuality()]);
    timerHz = fpsByQuality[currentQuality()];
}

VisionEditor::~VisionEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

int VisionEditor::currentQuality() const
{
    return juce::jlimit (0, 3, (int) audioProcessor.apvts.getRawParameterValue ("quality")->load());
}

void VisionEditor::toggleSolo (int index)
{
    auto* param = audioProcessor.apvts.getParameter ("solo");
    const int current = (int) audioProcessor.apvts.getRawParameterValue ("solo")->load();
    const int next = current == index + 1 ? 0 : index + 1;
    param->beginChangeGesture();
    param->setValueNotifyingHost (param->convertTo0to1 ((float) next));
    param->endChangeGesture();
}

//==============================================================================
void VisionEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();

    // Si el cuadro anterior costó mucho (análisis + dibujo), se espera más antes del próximo:
    // Vision nunca usa más de ~35 % del hilo de la interfaz, así Ableton sigue respondiendo.
    if (now - lastTime < minIntervalMs)
        return;
    const double dt = (now - lastTime) * 0.001;
    lastTime = now;

    const int q = currentQuality();
    if (fpsByQuality[q] != timerHz)
    {
        timerHz = fpsByQuality[q];
        startTimerHz (timerHz);
    }

    layoutModules();
    engine.pull (dt, q);
    for (auto* m : modules)
        if (m->isVisible())
        {
            m->update (engine);
            m->repaint();
        }

    const double cost = (juce::Time::getMillisecondCounterHiRes() - now) + paintCostMs();
    paintCostMs() = 0.0;
    const double wanted = juce::jlimit (1000.0 / timerHz, 250.0, cost / 0.35);
    minIntervalMs += (wanted - minIntervalMs) * (wanted > minIntervalMs ? 0.6 : 0.1);
    minIntervalMs = juce::jmax (minIntervalMs, 1000.0 / timerHz - 2.0);
}

void VisionEditor::layoutModules()
{
    auto& apvts = audioProcessor.apvts;
    int solo = (int) apvts.getRawParameterValue ("solo")->load();

    // Si se apaga (o se prende) un módulo estando en pantalla completa, se vuelve a la grilla
    int mask = 0;
    for (int i = 0; i < 9; ++i)
        if (apvts.getRawParameterValue (VisionProcessor::moduleParamID (i))->load() > 0.5f)
            mask |= 1 << i;
    if (solo > 0 && ((mask & (1 << (solo - 1))) == 0 || (lastMask >= 0 && mask != lastMask)))
    {
        auto* param = apvts.getParameter ("solo");
        param->beginChangeGesture();
        param->setValueNotifyingHost (0.0f);
        param->endChangeGesture();
        solo = 0;
    }
    lastMask = mask;
    int64_t key = (int64_t) solo * 1000003LL + (int64_t) contentArea.getWidth() * 7919LL + (int64_t) contentArea.getHeight() * 104729LL
                  + (int64_t) contentArea.getX() * 31LL + (int64_t) contentArea.getY() * 131LL;
    std::vector<int> active;
    for (int i = 0; i < 9; ++i)
        if (apvts.getRawParameterValue (VisionProcessor::moduleParamID (i))->load() > 0.5f)
        {
            active.push_back (i);
            key += (int64_t) 1 << (40 + i);
        }
    if (key == layoutKey)
        return;
    layoutKey = key;

    for (auto* m : modules)
        m->setVisible (false);

    if (solo > 0)
    {
        modules[solo - 1]->setBounds (contentArea);
        modules[solo - 1]->setVisible (true);
        return;
    }
    if (active.empty())
        return;

    const int n = (int) active.size();
    const int rows = n <= 2 ? 1 : (n <= 6 ? 2 : 3);
    const int perRow = (n + rows - 1) / rows;
    const int gap = 8;
    const int rowH = (contentArea.getHeight() - gap * (rows - 1)) / rows;

    int idx = 0;
    for (int row = 0; row < rows && idx < n; ++row)
    {
        const int count = juce::jmin (perRow, n - idx);
        float total = 0.0f;
        for (int k = 0; k < count; ++k)
            total += moduleWeights[active[(size_t) (idx + k)]];
        const int y = contentArea.getY() + row * (rowH + gap);
        const int h = row == rows - 1 ? contentArea.getBottom() - y : rowH;
        const int widthAvail = contentArea.getWidth() - gap * (count - 1);
        float x = (float) contentArea.getX();
        for (int k = 0; k < count; ++k)
        {
            const int i = active[(size_t) (idx + k)];
            const float wf = widthAvail * moduleWeights[i] / total;
            const int x0 = (int) std::round (x);
            const int x1 = k == count - 1 ? contentArea.getRight() : (int) std::round (x + wf);
            modules[i]->setBounds (x0, y, x1 - x0, h);
            modules[i]->setVisible (true);
            x += wf + gap;
        }
        idx += count;
    }
}

//==============================================================================
void VisionEditor::paint (juce::Graphics& g)
{
    g.setGradientFill (juce::ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, (float) getHeight(), false));
    g.fillAll();

    // Marca: un ojo con iris de colores
    auto logo = headerArea.withWidth (220).toFloat();
    const auto eye = juce::Rectangle<float> (logo.getX() + 2, logo.getCentreY() - 11, 36, 22);
    juce::Path almond;
    almond.startNewSubPath (eye.getX(), eye.getCentreY());
    almond.quadraticTo (eye.getCentreX(), eye.getY() - 6, eye.getRight(), eye.getCentreY());
    almond.quadraticTo (eye.getCentreX(), eye.getBottom() + 6, eye.getX(), eye.getCentreY());
    almond.closeSubPath();
    // Contorno blanco con un brillo suave
    g.setColour (white.withAlpha (0.14f));
    g.strokePath (almond, juce::PathStrokeType (5.0f));
    g.setColour (white);
    g.strokePath (almond, juce::PathStrokeType (1.6f));

    // Iris: anillo de colores CASQ
    const auto iris = juce::Rectangle<float> (15, 15).withCentre (eye.getCentre());
    const uint32_t ring[] { vision::palette::sky, vision::palette::green, vision::palette::yellow, vision::palette::pink, vision::palette::violet };
    for (int k = 0; k < 5; ++k)
    {
        juce::Path seg;
        const float a0 = (float) k / 5.0f * juce::MathConstants<float>::twoPi, a1 = (float) (k + 1) / 5.0f * juce::MathConstants<float>::twoPi;
        seg.addPieSegment (iris, a0, a1 + 0.02f, 0.0f);
        juce::ColourGradient cg (juce::Colour (ring[k]), iris.getCentreX() + std::sin (a0) * 7.5f, iris.getCentreY() - std::cos (a0) * 7.5f,
                                 juce::Colour (ring[(k + 1) % 5]), iris.getCentreX() + std::sin (a1) * 7.5f, iris.getCentreY() - std::cos (a1) * 7.5f, false);
        g.setGradientFill (cg);
        g.fillPath (seg);
    }
    // Pupila de colores (no negra) con un borde oscuro fino para separarla
    const auto pupil = iris.reduced (4.2f);
    g.setColour (bgBottom.withAlpha (0.7f));
    g.drawEllipse (pupil.expanded (0.6f), 1.0f);
    juce::ColourGradient pg (yellow, pupil.getCentreX(), pupil.getCentreY(), pink, pupil.getRight(), pupil.getCentreY(), true);
    pg.addColour (0.6, juce::Colour (vision::palette::pink));
    g.setGradientFill (pg);
    g.fillEllipse (pupil);
    g.setColour (white);
    g.fillEllipse (iris.getX() + 3.0f, iris.getY() + 2.5f, 2.5f, 2.5f);

    g.setColour (text);
    g.setFont (font (22.0f, true));
    g.drawText ("VISION", logo.withTrimmedLeft (48).withTrimmedTop (-4), juce::Justification::centredLeft);
    g.setFont (font (9.5f, true));
    g.setColour (textDim);
    g.drawText ("CASQ  AUDIO ANALYZER", logo.withTrimmedLeft (49).withTrimmedTop (26), juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (font (10.0f, true));
    g.drawText ("QUALITY", qualityCaption, juce::Justification::centredRight);

    if (! modules.isEmpty())
    {
        bool any = false;
        for (auto* m : modules) any = any || m->isVisible();
        if (! any)
        {
            g.setColour (textDim);
            g.setFont (font (13.0f));
            g.drawText ("Turn on a module above", contentArea, juce::Justification::centred);
        }
    }
}

void VisionEditor::resized()
{
    audioProcessor.apvts.state.setProperty ("uiW", getWidth(), nullptr);
    audioProcessor.apvts.state.setProperty ("uiH", getHeight(), nullptr);

    auto area = getLocalBounds().reduced (12);
    headerArea = area.removeFromTop (46);
    {
        auto h = headerArea.withTrimmedLeft (230);
        presetBar.setBounds (h.withSizeKeepingCentre (juce::jmin (h.getWidth(), 420), 32).withX (h.getX()));
    }

    area.removeFromTop (6);
    barArea = area.removeFromTop (28);
    {
        auto bar = barArea;
        qualityBox.setBounds (bar.removeFromRight (104).reduced (0, 1));
        bar.removeFromRight (6);
        qualityCaption = bar.removeFromRight (56);
        bar.removeFromRight (14);
        static const int widths[9] { 84, 104, 70, 84, 70, 64, 70, 64, 96 };
        for (int i = 0; i < 9; ++i)
        {
            moduleButtons[i]->setBounds (bar.removeFromLeft (widths[i]));
            bar.removeFromLeft (2);
        }
    }

    area.removeFromTop (8);
    contentArea = area;
    layoutKey = -1;
    layoutModules();
}
