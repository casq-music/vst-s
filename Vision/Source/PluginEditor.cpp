#include "PluginEditor.h"
#include "UI/Theme.h"

using namespace vision::ui;

namespace
{
    const juce::Colour moduleColours[9] { sky, violet, cyan, yellow, pink, green, violet, yellow, pink };
    const char* buttonNames[9] { "SPECTRUM", "SPECTROGRAM", "VECTOR", "LOUDNESS", "METERS", "SCOPE", "STEREO", "NOTES", "VISUALIZER" };
    const float moduleWeights[9] { 2.0f, 2.0f, 1.0f, 1.5f, 0.8f, 1.5f, 1.4f, 1.2f, 1.6f };
    const int fpsByQuality[4] { 30, 45, 60, 90 };       // Low, Medium, High, Ultra (máximo 90)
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
        m->onDragHeader = [this] (int index, juce::Point<int> screen)
        {
            dragging = index;
            dropTarget = -1;
            const auto local = getLocalPoint (nullptr, screen);
            for (auto* other : modules)
                if (other->isVisible() && other->getBounds().contains (local) && other->getIndex() != index)
                    dropTarget = other->getIndex();
            repaint();
        };
        m->onDropHeader = [this] (int index, juce::Point<int>)
        {
            if (dropTarget >= 0)
                moveModule (index, dropTarget);
            dragging = dropTarget = -1;
            repaint();
        };
        m->onMove = [this] (int index, int dir)
        {
            // Vecino visible en esa dirección
            const auto order = getOrder();
            auto& apvts = audioProcessor.apvts;
            int pos = (int) (std::find (order.begin(), order.end(), index) - order.begin());
            for (int p = pos + dir; p >= 0 && p < 9; p += dir)
                if (apvts.getRawParameterValue (VisionProcessor::moduleParamID (order[(size_t) p]))->load() > 0.5f)
                {
                    moveModule (index, order[(size_t) p]);
                    break;
                }
        };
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

std::array<int, 9> VisionEditor::getOrder() const
{
    std::array<int, 9> order { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
    auto parts = juce::StringArray::fromTokens (audioProcessor.apvts.state.getProperty ("order").toString(), ",", "");
    if (parts.size() == 9)
    {
        std::array<int, 9> o {};
        bool seen[9] {};
        bool ok = true;
        for (int i = 0; i < 9 && ok; ++i)
        {
            const int v = parts[i].getIntValue();
            ok = v >= 0 && v < 9 && ! seen[v];
            if (ok) { seen[v] = true; o[(size_t) i] = v; }
        }
        if (ok) order = o;
    }
    return order;
}

void VisionEditor::setOrder (const std::array<int, 9>& order)
{
    juce::StringArray parts;
    for (int v : order) parts.add (juce::String (v));
    audioProcessor.apvts.state.setProperty ("order", parts.joinIntoString (","), nullptr);
    layoutKey = -1;
    layoutModules();
}

void VisionEditor::moveModule (int index, int targetIndex)
{
    if (index == targetIndex)
        return;
    auto order = getOrder();
    std::vector<int> v (order.begin(), order.end());
    const int from = (int) (std::find (v.begin(), v.end(), index) - v.begin());
    const int to = (int) (std::find (v.begin(), v.end(), targetIndex) - v.begin());
    v.erase (v.begin() + from);
    v.insert (v.begin() + to, index);                       // ocupa el lugar del destino
    for (int i = 0; i < 9; ++i) order[(size_t) i] = v[(size_t) i];
    setOrder (order);
}

void VisionEditor::paintOverChildren (juce::Graphics& g)
{
    if (dragging < 0)
        return;
    if (dropTarget >= 0)
    {
        auto b = modules[dropTarget]->getBounds().toFloat().reduced (1.0f);
        g.setColour (cyan.withAlpha (0.12f));
        g.fillRoundedRectangle (b, 8.0f);
        g.setColour (cyan);
        g.drawRoundedRectangle (b, 8.0f, 2.0f);
        g.setFont (font (12.0f, true));
        g.drawText ("Move " + VisionProcessor::moduleNames()[dragging] + " here", b, juce::Justification::centred);
    }
    auto src = modules[dragging]->getBounds().toFloat().reduced (1.0f);
    g.setColour (white.withAlpha (0.5f));
    const float dashes[] { 6.0f, 4.0f };
    juce::Path p;
    p.addRoundedRectangle (src, 8.0f);
    juce::Path dashed;
    juce::PathStrokeType (1.5f).createDashedStroke (dashed, p, dashes, 2);
    g.fillPath (dashed);
}

// En Windows, JUCE 8 dibuja con Direct2D: el trabajo real ocurre fuera de paint() y Vision no
// puede medirlo, así que en pantalla completa podía saturar la interfaz del DAW. Con el renderizador
// por software todo el costo se mide y el ritmo de cuadros se adapta (las imágenes ya son de CPU).
void VisionEditor::useSoftwareRenderer()
{
    if (rendererSet)
        return;
    if (auto* peer = getPeer())
    {
        const auto engines = peer->getAvailableRenderingEngines();
        const int software = engines.indexOf ("Software Renderer");
        if (software >= 0)
            peer->setCurrentRenderingEngine (software);
        rendererSet = true;
    }
}

void VisionEditor::parentHierarchyChanged()
{
    rendererSet = false;
    useSoftwareRenderer();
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
    useSoftwareRenderer();

    // Si los avisos del temporizador llegan tarde, el hilo de la interfaz está ocupado (por Vision o
    // por el DAW): se espera más entre cuadros para dejarle aire.
    const double expected = 1000.0 / juce::jmax (1, timerHz);
    const double lateBy = (lastTick > 0.0) ? (now - lastTick) - expected : 0.0;
    lastTick = now;
    // Solo si se atrasa varias veces seguidas (un menú abierto o un clic no cuentan)
    lateTicks = lateBy > expected ? lateTicks + 1 : 0;
    if (lateTicks >= 4)
        minIntervalMs = juce::jmin (100.0, juce::jmax (minIntervalMs, (now - lastTime) * 1.5));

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

    // Se usa la mediana de los últimos 7 cuadros: un pico suelto (cambiar una opción, abrir un menú,
    // rehacer la imagen del espectrograma) no baja los cuadros por segundo; una carga sostenida sí.
    recentCost[(size_t) costPos] = (juce::Time::getMillisecondCounterHiRes() - now) + paintCostMs();
    costPos = (costPos + 1) % (int) recentCost.size();
    paintCostMs() = 0.0;
    auto sorted = recentCost;
    std::sort (sorted.begin(), sorted.end());
    const double cost = sorted[sorted.size() / 2];
    // Hasta ~45 % del hilo de la interfaz. Nunca menos de 20 cuadros por segundo, salvo que el DAW
    // mismo vaya atrasado (ahí puede bajar hasta 10 para no trabarlo).
    const double slowest = lateTicks >= 4 ? 100.0 : 50.0;
    const double wanted = juce::jlimit (1000.0 / timerHz, slowest, cost / 0.45);
    minIntervalMs += (wanted - minIntervalMs) * (wanted > minIntervalMs ? 0.5 : 0.35);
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
    const auto order = getOrder();
    int64_t orderCode = 0;
    for (int k = 0; k < 9; ++k)
        orderCode = orderCode * 9 + order[(size_t) k];        // < 9^9, no se desborda
    key += orderCode * 17;
    for (int k = 0; k < 9; ++k)
    {
        const int i = order[(size_t) k];
        if (apvts.getRawParameterValue (VisionProcessor::moduleParamID (i))->load() > 0.5f)
        {
            active.push_back (i);
            key += (int64_t) 1 << (40 + i);
        }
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
    g.drawText ("AUDIO ANALYZER", logo.withTrimmedLeft (49).withTrimmedTop (26), juce::Justification::centredLeft);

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
