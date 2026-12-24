#include "Modules.h"
#include "CasqStyle.h"

namespace vision::ui
{

//==============================================================================
// Base
Module::Module (VisionProcessor& p, int index, juce::Colour c, juce::StringArray optionIDs)
    : proc (p), moduleIndex (index), accent (c), options (std::move (optionIDs))
{
    setOpaque (true);       // pinta todo su rectángulo: así la ventana no se redibuja detrás en cada cuadro
}

int Module::choice (const char* id) const
{
    if (auto* v = proc.apvts.getRawParameterValue (id))
        return (int) std::lround (v->load());
    return 0;
}

void Module::paint (juce::Graphics& g)
{
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    struct Timing { double t; ~Timing() { paintCostMs() += juce::Time::getMillisecondCounterHiRes() - t; } } timing { t0 };

    g.fillAll (juce::Colour (0xff0e0f15));     // mismo color del chasis en las esquinas redondeadas
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    casq::style::drawRecessedPanel (g, b, 8.0f);
    g.setColour (outline);
    g.drawRoundedRectangle (b, 8.0f, 1.0f);

    // Encabezado
    auto header = getLocalBounds().removeFromTop (kHeader);
    g.setColour (accent);
    g.fillRoundedRectangle (juce::Rectangle<float> (10.0f, 8.0f, 3.0f, 8.0f), 1.5f);
    g.setFont (font (11.0f, true));
    g.setColour (text);
    g.drawText (VisionProcessor::moduleNames()[moduleIndex].toUpperCase(), header.withTrimmedLeft (19), juce::Justification::centredLeft);

    menuButton = header.removeFromRight (34).reduced (4, 3);
    g.setColour (textDim);
    const auto c = menuButton.toFloat().getCentre();
    for (int i = -1; i <= 1; ++i)
        g.fillEllipse (c.x + i * 5.0f - 1.6f, c.y - 1.6f, 3.2f, 3.2f);

    auto area = content();
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (area);
    paintContent (g, area);
    if (! zoomRange().isEmpty())
        drawZoomBadge (g, area);
}

void Module::mouseDown (const juce::MouseEvent& e)
{
    draggingHeader = false;
    if (menuButton.contains (e.getPosition()))
        showMenu();
}

void Module::mouseDrag (const juce::MouseEvent& e)
{
    if (e.getMouseDownY() >= kHeader || menuButton.contains (e.getMouseDownPosition()))
        return;
    if (! draggingHeader && e.getDistanceFromDragStart() < 8)
        return;
    draggingHeader = true;
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    if (onDragHeader)
        onDragHeader (moduleIndex, e.getScreenPosition());
}

void Module::mouseUp (const juce::MouseEvent& e)
{
    if (draggingHeader)
    {
        draggingHeader = false;
        setMouseCursor (juce::MouseCursor::NormalCursor);
        if (onDropHeader)
            onDropHeader (moduleIndex, e.getScreenPosition());
    }
}

void Module::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < kHeader && ! menuButton.contains (e.getPosition()) && onToggleSolo)
        onToggleSolo (moduleIndex);
    else if (e.y >= kHeader)
    {
        resetDisplay();
        if (! zoomRange().isEmpty() && std::abs (zoom() - 1.0f) > 0.001f)
        {
            const float old = zoom();
            setZoom (1.0f);
            zoomChanged (old, e.getPosition());
        }
        repaint();
    }
}

float Module::zoom() const
{
    return (float) proc.apvts.state.getProperty ("zoom" + juce::String (moduleIndex), 1.0f);
}

void Module::setZoom (float z)
{
    const auto r = zoomRange();
    proc.apvts.state.setProperty ("zoom" + juce::String (moduleIndex), r.isEmpty() ? 1.0f : r.clipValue (z), nullptr);
    zoomShownAt = juce::Time::getMillisecondCounterHiRes();
}

void Module::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (zoomRange().isEmpty() || e.y < kHeader)
        return;
    const float old = zoom();
    const float delta = (std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX) * (w.isReversed ? -1.0f : 1.0f);
    setZoom (old * std::exp (delta * 1.4f));
    zoomChanged (old, e.getPosition());
    repaint();
}

void Module::drawZoomBadge (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const double age = juce::Time::getMillisecondCounterHiRes() - zoomShownAt;
    const float z = zoom();
    if (age > 1500.0 && std::abs (z - 1.0f) < 0.001f)
        return;
    const float a = age < 1500.0 ? 1.0f : 0.55f;
    auto r = area.toFloat().removeFromTop (18.0f).removeFromRight (78.0f).reduced (2.0f);
    g.setColour (bgBottom.withAlpha (0.75f * a));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (accent.withAlpha (a));
    g.setFont (font (10.0f, true));
    g.drawText ("ZOOM x" + juce::String (z, z < 10.0f ? 1 : 0), r, juce::Justification::centred);
}

void Module::showMenu()
{
    juce::PopupMenu menu;
    for (int o = 0; o < options.size(); ++o)
    {
        auto* param = proc.apvts.getParameter (options[o]);
        if (param == nullptr || ! isOptionVisible (options[o]))
            continue;
        const int base = (o + 1) * 100;
        // Nombre sin el prefijo del módulo ("Spectrum Mode" -> "Mode")
        auto name = param->getName (64);
        const auto moduleName = VisionProcessor::moduleNames()[moduleIndex];
        for (auto prefix : { moduleName, juce::String ("Spectrum"), juce::String ("Scope"), juce::String ("Notes"), juce::String ("Stereo") })
            if (name.startsWith (prefix + " "))
                name = name.fromFirstOccurrenceOf (" ", false, false);

        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (param))
        {
            juce::PopupMenu sub;
            for (int i = 0; i < c->choices.size(); ++i)
                sub.addItem (base + i + 1, c->choices[i], true, c->getIndex() == i);
            menu.addSubMenu (name, sub);
        }
        else if (auto* t = dynamic_cast<juce::AudioParameterBool*> (param))
            menu.addItem (base + 1, name, true, t->get());
    }
    addExtraMenuItems (menu);
    menu.addSeparator();
    const bool solo = choice ("solo") == moduleIndex + 1;
    menu.addItem (1, solo ? "Back to grid" : "Full screen");
    menu.addItem (2, "Move earlier", ! solo);
    menu.addItem (3, "Move later", ! solo);

    menu.setLookAndFeel (&getLookAndFeel());   // mismo estilo que el plugin
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (menuButton))
                            .withParentComponent (getTopLevelComponent()),   // dentro de la ventana del plugin
                        [safe = juce::Component::SafePointer<Module> (this)] (int result)
                        {
                            if (safe == nullptr || result <= 0)
                                return;
                            if (result == 1)
                            {
                                if (safe->onToggleSolo) safe->onToggleSolo (safe->moduleIndex);
                                return;
                            }
                            if (result == 2 || result == 3)
                            {
                                if (safe->onMove) safe->onMove (safe->moduleIndex, result == 2 ? -1 : 1);
                                return;
                            }
                            if (result >= 10000)
                            {
                                safe->handleExtraMenuItem (result);
                                return;
                            }
                            const int o = result / 100 - 1, item = result % 100 - 1;
                            if (o < 0 || o >= safe->options.size())
                                return;
                            auto* param = safe->proc.apvts.getParameter (safe->options[o]);
                            float value = 0.0f;
                            if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (param))
                                value = c->convertTo0to1 ((float) item);
                            else if (auto* t = dynamic_cast<juce::AudioParameterBool*> (param))
                                value = t->get() ? 0.0f : 1.0f;
                            else
                                return;
                            param->beginChangeGesture();
                            param->setValueNotifyingHost (value);
                            param->endChangeGesture();
                        });
}

//==============================================================================
// Utilidades
float freqToNorm (float hz, float lo, float hi)
{
    return std::log (juce::jmax (hz, 1.0f) / lo) / std::log (hi / lo);
}

float normToFreq (float t, float lo, float hi)
{
    return lo * std::pow (hi / lo, t);
}

void drawFreqGrid (juce::Graphics& g, juce::Rectangle<float> a, bool labels, float lo, float hi)
{
    static const float lines[] { 20, 30, 40, 50, 60, 70, 80, 90, 100, 200, 300, 400, 500, 600, 700, 800, 900,
                                 1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000, 20000 };
    for (float f : lines)
    {
        if (f < lo || f > hi) continue;
        const bool major = (f == 100 || f == 1000 || f == 10000);
        const float x = a.getX() + freqToNorm (f, lo, hi) * a.getWidth();
        g.setColour (outline.withAlpha (major ? 0.55f : 0.22f));
        g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
    }
    if (labels)
    {
        g.setFont (font (9.5f));
        g.setColour (textDim.withAlpha (0.8f));
        const bool dense = hi / lo < 30.0f;     // con zoom: más etiquetas
        for (float f : lines)
        {
            const float m = f / std::pow (10.0f, std::floor (std::log10 (f)));
            if (f < lo || f > hi || ! (dense || m == 1.0f || m == 2.0f || m == 5.0f)) continue;
            const float x = a.getX() + freqToNorm (f, lo, hi) * a.getWidth();
            const auto label = f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f);
            g.drawText (label, juce::Rectangle<float> (x - 20, a.getBottom() - 13, 40, 12), juce::Justification::centred);
        }
    }
}

void glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width, float glow)
{
    glow = juce::jlimit (0.0f, 1.0f, glow);
    // Uniones en bisel (las redondeadas son muy caras con miles de puntos)
    if (glow > 0.45f)       // el halo solo aparece en los golpes fuertes (antes estaba siempre: costaba fps)
    {
        g.setColour (c.withAlpha (0.16f * glow));
        g.strokePath (p, juce::PathStrokeType (width * 3.0f, juce::PathStrokeType::beveled, juce::PathStrokeType::butt));
    }
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::beveled, juce::PathStrokeType::butt));
}

juce::ColourGradient frequencyGradient (float x0, float x1, float y, float alpha)
{
    juce::ColourGradient grad (juce::Colour (palette::frequency (0.0f)).withAlpha (alpha), x0, y,
                               juce::Colour (palette::frequency (1.0f)).withAlpha (alpha), x1, y, false);
    for (int i = 1; i < 8; ++i)
    {
        const float t = (float) i / 8.0f;
        grad.addColour (t, juce::Colour (palette::frequency (t)).withAlpha (alpha));
    }
    return grad;
}

juce::String dbText (float db, int decimals)
{
    if (db <= -99.0f)
        return "-inf";
    return juce::String (db, decimals);
}

//==============================================================================
// SPECTRUM
SpectrumModule::SpectrumModule (VisionProcessor& p)
    : Module (p, 0, sky, { "specChannel", "specMode", "specSlope", "specResponse", "specRange", "specHold" })
{
}

float SpectrumModule::viewLo() const
{
    const float span = 1.0f / zoom();
    const float c = juce::jlimit (span * 0.5f, 1.0f - span * 0.5f, (float) proc.apvts.state.getProperty ("specCentre", 0.5f));
    return normToFreq (c - span * 0.5f);
}

float SpectrumModule::viewHi() const
{
    const float span = 1.0f / zoom();
    const float c = juce::jlimit (span * 0.5f, 1.0f - span * 0.5f, (float) proc.apvts.state.getProperty ("specCentre", 0.5f));
    return normToFreq (c + span * 0.5f);
}

void SpectrumModule::zoomChanged (float oldZoom, juce::Point<int> mouse)
{
    // Mantener fija la frecuencia bajo el mouse
    const auto area = plotArea (content());
    const float tx = juce::jlimit (0.0f, 1.0f, (float) (mouse.x - area.getX()) / (float) juce::jmax (1, area.getWidth()));
    const float oldSpan = 1.0f / oldZoom, newSpan = 1.0f / zoom();
    const float oldC = juce::jlimit (oldSpan * 0.5f, 1.0f - oldSpan * 0.5f, (float) proc.apvts.state.getProperty ("specCentre", 0.5f));
    const float fNorm = oldC - oldSpan * 0.5f + tx * oldSpan;
    const float newC = fNorm + (0.5f - tx) * newSpan;
    proc.apvts.state.setProperty ("specCentre", juce::jlimit (newSpan * 0.5f, 1.0f - newSpan * 0.5f, newC), nullptr);
    // Las curvas se recalculan con el nuevo rango
    a.db.clear();
    b.db.clear();
}

void SpectrumModule::mapColumns (const std::vector<float>& power, std::vector<float>& out, bool peak) const
{
    const double binHz = fs / fftN;
    const int maxBin = (int) power.size() - 1;
    out.resize ((size_t) width);
    for (int x = 0; x < width; ++x)
    {
        const double f0 = normToFreq ((float) x / (float) width, viewLo(), viewHi()), f1 = normToFreq ((float) (x + 1) / (float) width, viewLo(), viewHi());
        const double k0 = f0 / binHz, k1 = f1 / binHz;
        const int a0 = (int) std::ceil (k0), a1 = juce::jmin ((int) std::floor (k1), maxBin);
        float p = 0.0f;
        if (a1 >= a0)
        {
            for (int k = a0; k <= a1; ++k)
                p = peak ? juce::jmax (p, power[(size_t) k]) : p + power[(size_t) k];
            if (! peak)
                p /= (float) (a1 - a0 + 1);
        }
        else
        {
            // Entre dos bins: interpolación en dB (curva suave en los graves)
            const double kc = juce::jlimit (0.0, (double) maxBin - 1, 0.5 * (k0 + k1));
            const int k = (int) kc;
            const double t = kc - k;
            const double d0 = 10 * std::log10 (power[(size_t) k] + 1e-20), d1 = 10 * std::log10 (power[(size_t) k + 1] + 1e-20);
            out[(size_t) x] = (float) (d0 + (d1 - d0) * t);
            continue;
        }
        out[(size_t) x] = 10.0f * std::log10 (p + 1e-20f);
    }

    // Inclinación (dB/oct, pivote en 1 kHz)
    static const float slopes[] { 0.0f, 3.0f, 4.5f };
    const float slope = slopes[juce::jlimit (0, 2, choice ("specSlope"))];
    if (slope != 0.0f)
        for (int x = 0; x < width; ++x)
        {
            const float f = normToFreq (((float) x + 0.5f) / (float) width, viewLo(), viewHi());
            out[(size_t) x] += slope * std::log2 (f / 1000.0f);
        }
}

void SpectrumModule::ballistics (Curve& c, const std::vector<float>& fresh, bool peak, float dt)
{
    if ((int) c.db.size() != width)
    {
        // Arranca desde el espectro actual (sin "destellos" falsos al cambiar tamaño o zoom)
        c.db = fresh;
        c.avg = fresh;
        c.hold = fresh;
        c.holdAge.assign ((size_t) width, 0.0f);
    }
    static const float releaseDbPerSec[] { 60.0f, 28.0f, 12.0f };     // Peak
    static const float rmsSeconds[]      { 0.08f, 0.30f, 1.0f };      // RMS
    const int resp = juce::jlimit (0, 2, choice ("specResponse"));
    const float fall = releaseDbPerSec[resp] * dt;
    const float k = 1.0f - std::exp (-dt / rmsSeconds[resp]);
    const float kAvg = 1.0f - std::exp (-dt / 2.5f);

    for (int x = 0; x < width; ++x)
    {
        auto& v = c.db[(size_t) x];
        const float f = fresh[(size_t) x];
        if (peak)
            v = f > v ? f : juce::jmax (f, v - fall);
        else
        {
            // Promedio de potencia (RMS en el tiempo)
            const float pv = std::pow (10.0f, v * 0.1f), pf = std::pow (10.0f, f * 0.1f);
            v = 10.0f * std::log10 (pv + (pf - pv) * k + 1e-20f);
        }
        c.avg[(size_t) x] += (v - c.avg[(size_t) x]) * kAvg;

        auto& h = c.hold[(size_t) x];
        auto& age = c.holdAge[(size_t) x];
        if (v >= h) { h = v; age = 0.0f; }
        else if ((age += dt) > 1.5f) h -= 18.0f * dt;
    }
}

void SpectrumModule::update (Engine& e)
{
    width = juce::jmax (8, plotArea (content()).getWidth());
    fs = e.sampleRate();
    const auto& s = e.spectrum();
    fftN = s.size();
    const bool peak = choice ("specMode") == 0;
    const float dt = (float) e.dt();

    const int ch = choice ("specChannel");
    twoCurves = ch >= 5;
    const std::vector<float>* first = &s.powM;
    const std::vector<float>* second = nullptr;
    switch (ch)
    {
        case 1: first = &s.powL; break;
        case 2: first = &s.powR; break;
        case 3: first = &s.powM; break;
        case 4: first = &s.powS; break;
        case 5: first = &s.powL; second = &s.powR; break;
        case 6: first = &s.powM; second = &s.powS; break;
        default:
            // L+R: potencia media de los dos canales (no se cancela lo que está fuera de fase)
            sum.resize (s.powL.size());
            for (size_t k = 0; k < sum.size(); ++k)
                sum[k] = 0.5f * (s.powL[k] + s.powR[k]);
            first = &sum;
            break;
    }

    mapColumns (*first, scratch, peak);
    ballistics (a, scratch, peak, dt);
    if (second != nullptr)
    {
        mapColumns (*second, scratch, peak);
        ballistics (b, scratch, peak, dt);
    }

    // Destello: energía total de este cuadro contra su promedio (transientes)
    float energy = 0.0f;
    for (float p : *first) energy += p;
    const float edb = 10.0f * std::log10 (energy + 1e-20f);
    flash = juce::jmax (flash - dt * 3.0f, juce::jlimit (0.0f, 1.0f, (edb - energyAvg - 3.0f) / 6.0f));
    energyAvg += (edb - energyAvg) * (1.0f - std::exp (-dt / 1.5f));
}

void SpectrumModule::paintContent (juce::Graphics& g, juce::Rectangle<int> fullArea)
{
    const auto area = plotArea (fullArea);
    const auto r = area.toFloat();
    static const float ranges[] { 60.0f, 80.0f, 100.0f, 120.0f };
    const float range = ranges[juce::jlimit (0, 3, choice ("specRange"))];
    const float top = 6.0f, bottom = top - range;
    auto yFor = [&] (float db) { return r.getY() + (top - juce::jlimit (bottom, top, db)) / range * r.getHeight(); };

    // Cuadrícula de dB
    g.setFont (font (9.5f));
    for (float db = 0.0f; db > bottom; db -= (range > 90 ? 24.0f : 12.0f))
    {
        const float y = yFor (db);
        g.setColour (outline.withAlpha (0.35f));
        g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
        g.setColour (textDim.withAlpha (0.8f));
        g.drawText (juce::String ((int) db), juce::Rectangle<float> ((float) fullArea.getX(), y - 6, 26, 12), juce::Justification::right);
    }
    drawFreqGrid (g, r, false, viewLo(), viewHi());

    if (a.db.empty() || (int) a.db.size() != area.getWidth())
        return;

    auto curvePath = [&] (const std::vector<float>& v, bool closed)
    {
        juce::Path p;
        const int n = (int) v.size();
        const int step = juce::jmax (1, n / 700);              // máximo ~700 puntos por curva
        p.preallocateSpace (n / step * 3 + 12);
        for (int x = 0; x < n; x += step)
        {
            // En cada tramo se usa el máximo (no se pierden picos al reducir puntos)
            float best = v[(size_t) x];
            for (int k = 1; k < step && x + k < n; ++k)
                best = juce::jmax (best, v[(size_t) (x + k)]);
            const float px = r.getX() + (float) x, py = yFor (best);
            if (x == 0) p.startNewSubPath (px, closed ? r.getBottom() : py);
            if (x == 0 && closed) p.lineTo (px, py);
            else if (x > 0) p.lineTo (px, py);
        }
        if (n > 1)
            p.lineTo (r.getX() + (float) (n - 1), yFor (v[(size_t) n - 1]));
        if (closed)
        {
            p.lineTo (r.getRight(), r.getBottom());
            p.closeSubPath();
        }
        return p;
    };

    const auto fill = curvePath (a.db, true);
    const auto line = curvePath (a.db, false);

    if (! twoCurves)
    {
        // Relleno con colores por frecuencia + sombra hacia abajo (como un espectro "pintado")
        g.setGradientFill (frequencyGradient (r.getX(), r.getRight(), r.getY(), 0.80f + 0.15f * flash));
        g.fillPath (fill);
        g.setGradientFill (juce::ColourGradient (juce::Colours::transparentBlack, 0, r.getY(), bgBottom.withAlpha (0.75f), 0, r.getBottom(), false));
        g.fillPath (fill);

        // Brillo: donde el espectro sobresale de su promedio reciente (golpes, notas que entran)
        for (int x = 0; x < (int) a.db.size(); x += 2)
        {
            const float excess = a.db[(size_t) x] - a.avg[(size_t) x];
            if (excess > 6.0f)
            {
                const float t = juce::jlimit (0.0f, 1.0f, (excess - 6.0f) / 10.0f);
                const float y = yFor (a.db[(size_t) x]);
                g.setColour (juce::Colour (palette::mix (palette::frequency ((float) x / a.db.size()), palette::white, 0.6f)).withAlpha (0.4f * t));
                g.fillRect (r.getX() + (float) x, y, 2.0f, juce::jmin (r.getBottom() - y, r.getHeight() * 0.12f * t + 4.0f));
            }
        }

        juce::ColourGradient lg = frequencyGradient (r.getX(), r.getRight(), r.getY(), 1.0f);
        for (int i = 0; i < lg.getNumColours(); ++i)
            lg.setColour (i, lg.getColour (i).interpolatedWith (white, 0.35f));
        g.setGradientFill (lg);
        g.strokePath (line, juce::PathStrokeType (1.4f + flash));
        if (flash > 0.05f)
        {
            g.setColour (white.withAlpha (0.18f * flash));
            g.strokePath (line, juce::PathStrokeType (6.0f * flash + 2.0f, juce::PathStrokeType::beveled, juce::PathStrokeType::butt));
        }
    }
    else
    {
        const bool lr = choice ("specChannel") == 5;
        const auto c1 = lr ? cyan : sky, c2 = lr ? pink : violet;
        g.setColour (c1.withAlpha (0.14f));
        g.fillPath (fill);
        glowStroke (g, line, c1, 1.5f, 0.4f + flash);
        if (! b.db.empty())
        {
            const auto fill2 = curvePath (b.db, true);
            g.setColour (c2.withAlpha (0.12f));
            g.fillPath (fill2);
            glowStroke (g, curvePath (b.db, false), c2, 1.5f, 0.4f + flash);
        }
        g.setFont (font (10.0f, true));
        auto legend = juce::Rectangle<float> (r.getRight() - 44, r.getY() + 22, 40, 30);
        g.setColour (bgBottom.withAlpha (0.7f));
        g.fillRoundedRectangle (legend, 3.0f);
        g.setColour (c1);
        g.drawText (lr ? "L" : "MID", legend.removeFromTop (15), juce::Justification::centred);
        g.setColour (c2);
        g.drawText (lr ? "R" : "SIDE", legend, juce::Justification::centred);
    }

    if (flag ("specHold"))
    {
        g.setColour (white.withAlpha (0.75f));
        g.strokePath (curvePath (a.hold, false), juce::PathStrokeType (1.0f));
    }

    // Etiquetas de frecuencia encima del relleno, con fondo para que se lean
    {
        const float lo = viewLo(), hi = viewHi();
        const bool dense = hi / lo < 30.0f;
        g.setFont (font (9.5f, true));
        for (float f : { 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 70.0f, 80.0f, 90.0f, 100.0f, 200.0f, 300.0f, 400.0f, 500.0f, 600.0f, 700.0f, 800.0f, 900.0f,
                         1000.0f, 2000.0f, 3000.0f, 4000.0f, 5000.0f, 6000.0f, 7000.0f, 8000.0f, 9000.0f, 10000.0f, 20000.0f })
        {
            const float m = f / std::pow (10.0f, std::floor (std::log10 (f)));
            if (f < lo || f > hi || ! (dense || m == 1.0f || m == 2.0f || m == 5.0f)) continue;
            const float x = r.getX() + freqToNorm (f, lo, hi) * r.getWidth();
            const auto label = f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f);
            auto box = juce::Rectangle<float> (juce::jlimit (r.getX() - 14.0f, r.getRight() - 24.0f, x - 14.0f), r.getBottom() + 2, 28, 12);
            g.setColour (textDim.withAlpha (0.9f));
            g.drawText (label, box, juce::Justification::centred);
        }
    }

    g.setFont (font (9.5f, true));
    g.setColour (textDim);
    {
        auto tag = juce::Rectangle<float> (r.getX() + 4, r.getY() + 3, 34, 13);
        g.setColour (bgBottom.withAlpha (0.7f));
        g.fillRoundedRectangle (tag, 3.0f);
        g.setColour (textDim);
        g.drawText (choice ("specMode") == 0 ? "PEAK" : "RMS", tag, juce::Justification::centred);
    }
}

//==============================================================================
// SPECTROGRAM
SpectrogramModule::SpectrogramModule (VisionProcessor& p)
    : Module (p, 1, violet, { "sgDetail", "sgSpeed", "sgRange", "sgScale", "sgColors", "sgMode" })
{
}

void SpectrogramModule::writeColumn (const std::vector<float>& power, double fs, int fftSize)
{
    const int rows = image.getHeight();
    const bool logScale = choice ("sgScale") == 0;
    const bool peak = choice ("sgMode") == 0;
    static const int ranges[] { 60, 80, 100, 120 };
    const float range = (float) ranges[juce::jlimit (0, 3, choice ("sgRange"))];
    const double binHz = fs / fftSize;
    const int maxBin = (int) power.size() - 1;
    const float nyq = (float) (fs * 0.5);

    juce::Image::BitmapData bd (image, writeX, 0, 1, rows, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < rows; ++y)
    {
        // y = 0 arriba = agudos
        const float t0 = 1.0f - (float) (y + 1) / rows, t1 = 1.0f - (float) y / rows;
        const double f0 = logScale ? normToFreq (t0, 20.0f, nyq) : t0 * nyq;
        const double f1 = logScale ? normToFreq (t1, 20.0f, nyq) : t1 * nyq;
        const int a0 = (int) std::ceil (f0 / binHz), a1 = juce::jmin ((int) std::floor (f1 / binHz), maxBin);
        float p = 0.0f;
        if (a1 >= a0)
        {
            for (int k = a0; k <= a1; ++k)
                p = peak ? juce::jmax (p, power[(size_t) k]) : p + power[(size_t) k];
            if (! peak) p /= (float) (a1 - a0 + 1);
        }
        else
        {
            const double kc = juce::jlimit (0.0, (double) maxBin - 1, 0.5 * (f0 + f1) / binHz);
            const int k = (int) kc;
            p = (float) (power[(size_t) k] + (power[(size_t) k + 1] - power[(size_t) k]) * (kc - k));
        }
        const float db = 10.0f * std::log10 (p + 1e-20f);
        const float t = juce::jlimit (0.0f, 1.0f, (db + range) / range);
        const uint32_t c = lut[(size_t) (t * 255.0f)];
        auto* px = reinterpret_cast<juce::PixelARGB*> (bd.getPixelPointer (0, y));
        px->setARGB (255, (juce::uint8) (c >> 16), (juce::uint8) (c >> 8), (juce::uint8) c);
    }
    writeX = (writeX + 1) % image.getWidth();
}

void SpectrogramModule::update (Engine& e)
{
    const auto area = content();
    static const int rowsByQuality[] { 128, 256, 384, 720 };
    const int rows = juce::jmax (16, juce::jmin (area.getHeight(), rowsByQuality[e.quality()]));
    const int cols = juce::jmax (16, area.getWidth());
    if (! image.isValid() || image.getWidth() != cols || image.getHeight() != rows)
    {
        image = makeCpuImage (cols, rows);
        image.clear (image.getBounds(), juce::Colour (palette::heat (0.0f, 0)));
        writeX = 0;
    }

    const int style = choice ("sgColors");
    if (style != lutStyle)
    {
        for (int i = 0; i < 256; ++i)
            lut[(size_t) i] = palette::heat ((float) i / 255.0f, style);
        lutStyle = style;
    }

    static const int detail[] { 0, 1024, 2048, 4096, 8192, 16384 };
    const int d = choice ("sgDetail");
    const int fftSize = d == 0 ? (1024 << e.quality()) : detail[juce::jlimit (1, 5, d)];
    fft.setSize (fftSize);
    bufL.resize ((size_t) fftSize);
    bufR.resize ((size_t) fftSize);

    static const double pxPerSec[] { 40.0, 80.0, 160.0, 320.0 };
    const double fs = e.sampleRate();
    const uint64_t hop = (uint64_t) juce::jmax (16.0, fs / pxPerSec[juce::jlimit (0, 3, choice ("sgSpeed"))]);
    const uint64_t total = e.total();
    if (nextAt == 0 || nextAt > total + hop || total - nextAt > (uint64_t) (fs * 2.0))
        nextAt = total;

    const bool peak = choice ("sgMode") == 0;
    const int subFrames = juce::jlimit (1, 4, (int) std::ceil ((double) hop / (fftSize / 2)));
    int produced = 0;
    while (nextAt + hop <= total && produced < 96)
    {
        nextAt += hop;
        acc.assign ((size_t) (fftSize / 2 + 1), 0.0f);
        for (int j = 0; j < subFrames; ++j)
        {
            const uint64_t end = nextAt - (uint64_t) j * hop / (uint64_t) subFrames;
            if (! e.endingAt (end, fftSize, bufL.data(), bufR.data()))
                continue;
            fft.compute (bufL.data(), bufR.data());
            for (size_t k = 0; k < acc.size(); ++k)
            {
                const float p = 0.5f * (fft.powL[k] + fft.powR[k]);
                acc[k] = peak ? juce::jmax (acc[k], p) : acc[k] + p / subFrames;
            }
        }
        writeColumn (acc, fs, fftSize);
        ++produced;
    }
}

void SpectrogramModule::paintContent (juce::Graphics& g, juce::Rectangle<int> area)
{
    if (! image.isValid())
        return;
    auto r = area.toFloat();
    auto bar = r.removeFromRight (34.0f);

    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    const int w = image.getWidth(), h = image.getHeight();
    const float sx = r.getWidth() / (float) w;
    // Lo más antiguo a la izquierda: desde writeX hasta el final, luego desde 0 hasta writeX
    const int older = w - writeX;
    if (older > 0)
        g.drawImage (image, (int) r.getX(), (int) r.getY(), (int) std::ceil (older * sx), (int) r.getHeight(), writeX, 0, older, h);
    if (writeX > 0)
        g.drawImage (image, (int) (r.getX() + older * sx), (int) r.getY(), (int) std::ceil (writeX * sx), (int) r.getHeight(), 0, 0, writeX, h);

    // Escala de frecuencia
    const bool logScale = choice ("sgScale") == 0;
    const float nyq = 24000.0f;
    g.setFont (font (9.5f, true));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f })
    {
        const float t = logScale ? freqToNorm (f, 20.0f, nyq) : f / nyq;
        if (t > 0.98f || t < 0.02f) continue;
        const float y = r.getBottom() - t * r.getHeight();
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRect (r.getX(), y - 6, 28.0f, 12.0f);
        g.setColour (white.withAlpha (0.85f));
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f),
                    juce::Rectangle<float> (r.getX() + 2, y - 6, 26, 12), juce::Justification::left);
    }

    // Barra de color (dB)
    static const int ranges[] { 60, 80, 100, 120 };
    const int range = ranges[juce::jlimit (0, 3, choice ("sgRange"))];
    auto colourBar = bar.withTrimmedLeft (6).withWidth (8).reduced (0, 4);
    for (int y = 0; y < (int) colourBar.getHeight(); ++y)
    {
        const float t = 1.0f - (float) y / colourBar.getHeight();
        g.setColour (juce::Colour (lut[(size_t) (t * 255)]));
        g.fillRect (colourBar.getX(), colourBar.getY() + (float) y, colourBar.getWidth(), 1.0f);
    }
    g.setColour (textDim);
    g.setFont (font (8.5f));
    for (int db = 0; db >= -range; db -= 20)
    {
        const float y = colourBar.getY() + (float) -db / range * colourBar.getHeight();
        g.drawText (juce::String (db), juce::Rectangle<float> (colourBar.getRight() + 2, y - 5, 22, 10), juce::Justification::left);
    }
}

//==============================================================================
// VECTORSCOPE
VectorscopeModule::VectorscopeModule (VisionProcessor& p)
    : Module (p, 2, cyan, { "vsMode", "vsTrail", "vsAuto", "vsDots", "vsBright" })
{
}

void VectorscopeModule::update (Engine& e)
{
    static const int sizes[] { 200, 300, 400, 600 };
    const int size = sizes[e.quality()];
    if (! image.isValid() || image.getWidth() != size)
        image = makeCpuImage (size, size);

    const float dt = (float) e.dt();
    const int trail = choice ("vsTrail");
    const bool polar = choice ("vsMode") == 1;

    juce::Image::BitmapData bd (image, juce::Image::BitmapData::readWrite);

    // Estela: se oscurece lo anterior
    const float keep = trail == 0 ? 0.0f : std::pow (trail == 1 ? 0.80f : 0.93f, dt * 60.0f);
    const int ik = (int) (keep * 256.0f);
    for (int y = 0; y < size; ++y)
    {
        auto* px = reinterpret_cast<juce::PixelARGB*> (bd.getLinePointer (y));
        for (int x = 0; x < size; ++x)
        {
            auto& p = px[x];
            p.setARGB (255, (juce::uint8) ((p.getRed() * ik) >> 8), (juce::uint8) ((p.getGreen() * ik) >> 8), (juce::uint8) ((p.getBlue() * ik) >> 8));
        }
    }

    const auto& nl = e.newLeft();
    const auto& nr = e.newRight();
    const int n = (int) nl.size();
    static const int maxPoints[] { 1500, 3000, 6000, 12000 };
    const int stride = juce::jmax (1, n / maxPoints[e.quality()]);

    // Ganancia
    float framePeak = 0.0f;
    for (int i = 0; i < n; i += stride)
        framePeak = juce::jmax (framePeak, std::abs (nl[(size_t) i]), std::abs (nr[(size_t) i]));
    gainPeak = framePeak > gainPeak ? framePeak : gainPeak + (framePeak - gainPeak) * (1.0f - std::exp (-dt / 1.5f));
    const float gain = (flag ("vsAuto") ? 0.85f / juce::jmax (0.02f, gainPeak) : 1.0f) * zoom();

    const float half = size * 0.5f;
    const float scale = half * 0.92f * gain;
    const float base = polar ? size * 0.9f : half;
    // Brillo de cada punto (opción) y tamaño: 1, 2 o 3 píxeles según la opción y la resolución
    static const float brightness[] { 0.55f, 1.0f, 1.8f };
    const float bright = brightness[juce::jlimit (0, 2, choice ("vsBright"))]
                         * juce::jlimit (0.45f, 1.0f, 1.2f / std::sqrt ((float) juce::jmax (1, n / stride) / 1500.0f));
    const int dot = juce::jlimit (1, 4, (choice ("vsDots") + 1) * size / 300);

    for (int i = 0; i < n; i += stride)
    {
        const float L = nl[(size_t) i], R = nr[(size_t) i];
        float sx = (R - L) * 0.7071f, my = (L + R) * 0.7071f;              // x = Side, y = Mid
        float x, y;
        if (polar)
        {
            if (my < 0) { my = -my; sx = -sx; }
            x = half + sx * scale * 1.0f;
            y = base - my * scale * 1.6f * 0.5f;
        }
        else
        {
            x = half + sx * scale;
            y = half - my * scale;
        }
        const int ix = (int) x - dot / 2, iy = (int) y - dot / 2;
        if (ix < 0 || iy < 0 || ix + dot > size || iy + dot > size)
            continue;

        // Color por ángulo: mono = verde, un solo lado = celeste, Side = rosa, fuera de fase = morado
        const float ang = std::abs (std::atan2 (sx, std::abs (my) + 1e-9f)) / (juce::MathConstants<float>::pi * 0.5f);
        uint32_t c = ang < 0.5f ? palette::mix (palette::green, palette::sky, ang * 2.0f)
                                : palette::mix (palette::sky, palette::pink, (ang - 0.5f) * 2.0f);
        if (L * R < -0.0001f && std::abs (L + R) < std::abs (L - R) * 0.5f)
            c = palette::violet;

        auto add = [bright] (int v, uint32_t ch) { return (juce::uint8) juce::jmin (255, v + (int) (ch * 0.6f * bright)); };
        for (int dy = 0; dy < dot; ++dy)
            for (int dx = 0; dx < dot; ++dx)
            {
                auto* p = reinterpret_cast<juce::PixelARGB*> (bd.getPixelPointer (ix + dx, iy + dy));
                p->setARGB (255, add (p->getRed(), (c >> 16) & 0xff), add (p->getGreen(), (c >> 8) & 0xff), add (p->getBlue(), c & 0xff));
            }
    }

    // Correlación (promedio de ~300 ms)
    double ll = 0, rr = 0, lr = 0;
    for (int i = 0; i < n; ++i)
    {
        ll += nl[(size_t) i] * nl[(size_t) i];
        rr += nr[(size_t) i] * nr[(size_t) i];
        lr += nl[(size_t) i] * nr[(size_t) i];
    }
    const float k = 1.0f - std::exp (-dt / 0.3f);
    sLL += ((float) ll - sLL) * k;
    sRR += ((float) rr - sRR) * k;
    sLR += ((float) lr - sLR) * k;
    correlation = (sLL * sRR) > 1e-12f ? juce::jlimit (-1.0f, 1.0f, sLR / std::sqrt (sLL * sRR)) : 1.0f;
    glow = juce::jmax (glow - dt * 2.0f, framePeak > 0.7f ? framePeak : 0.0f);
}

void VectorscopeModule::paintContent (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto r = area.toFloat();
    auto corrArea = r.removeFromBottom (22.0f);
    const float side = juce::jmin (r.getWidth(), r.getHeight());
    const auto sq = juce::Rectangle<float> (side, side).withCentre (r.getCentre());
    const bool polar = choice ("vsMode") == 1;

    // Guías
    g.setColour (outline.withAlpha (0.5f));
    const auto c = sq.getCentre();
    if (polar)
    {
        const float baseY = sq.getY() + sq.getHeight() * 0.9f;
        g.drawLine (sq.getX(), baseY, sq.getRight(), baseY);
        juce::Path arc;
        arc.addCentredArc (c.x, baseY, side * 0.46f, side * 0.46f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.strokePath (arc, juce::PathStrokeType (1.0f));
        g.drawLine (c.x, baseY, c.x, baseY - side * 0.46f);
    }
    else
    {
        g.drawEllipse (sq.reduced (side * 0.04f), 1.0f);
        g.drawLine (c.x, sq.getY(), c.x, sq.getBottom(), 1.0f);
        g.drawLine (sq.getX(), c.y, sq.getRight(), c.y, 1.0f);
        g.setColour (outline.withAlpha (0.35f));
        g.drawLine (sq.getX() + side * 0.15f, sq.getY() + side * 0.15f, sq.getRight() - side * 0.15f, sq.getBottom() - side * 0.15f);
        g.drawLine (sq.getRight() - side * 0.15f, sq.getY() + side * 0.15f, sq.getX() + side * 0.15f, sq.getBottom() - side * 0.15f);
        g.setColour (textDim);
        g.setFont (font (9.5f, true));
        g.drawText ("M", juce::Rectangle<float> (c.x + 3, sq.getY() + 2, 14, 11), juce::Justification::left);
        g.drawText ("L", juce::Rectangle<float> (sq.getX() + side * 0.12f, sq.getY() + side * 0.08f, 12, 11), juce::Justification::left);
        g.drawText ("R", juce::Rectangle<float> (sq.getRight() - side * 0.17f, sq.getY() + side * 0.08f, 12, 11), juce::Justification::left);
        g.drawText ("+S", juce::Rectangle<float> (sq.getRight() - 20, c.y + 2, 18, 11), juce::Justification::right);
        g.drawText ("-S", juce::Rectangle<float> (sq.getX() + 2, c.y + 2, 18, 11), juce::Justification::left);
    }

    if (image.isValid())
    {
        g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
        juce::Graphics::ScopedSaveState s (g);
        g.drawImage (image, sq, juce::RectanglePlacement::stretchToFit);
        if (glow > 0.05f)
        {
            g.setOpacity (0.35f * glow);
            g.drawImage (image, sq.expanded (side * 0.02f), juce::RectanglePlacement::stretchToFit);
        }
    }

    // Correlación: -1 (rosa/morado) .. +1 (verde)
    auto bar = corrArea.reduced (30.0f, 7.0f);
    g.setColour (panelHi);
    g.fillRoundedRectangle (bar, 3.0f);
    const float x = bar.getCentreX() + correlation * bar.getWidth() * 0.5f;
    const auto col = correlation >= 0.0f ? juce::Colour (palette::mix (palette::yellow, palette::green, correlation))
                                         : juce::Colour (palette::mix (palette::pink, palette::violet, -correlation));
    g.setColour (col.withAlpha (0.85f));
    g.fillRoundedRectangle (juce::Rectangle<float> (juce::jmin (x, bar.getCentreX()), bar.getY(), std::abs (x - bar.getCentreX()), bar.getHeight()), 3.0f);
    if (correlation < 0.0f)
    {
        g.setColour (col.withAlpha (0.25f));
        g.fillRoundedRectangle (bar.expanded (2.0f), 4.0f);
    }
    g.setColour (white);
    g.fillRect (x - 1.0f, bar.getY() - 2.0f, 2.0f, bar.getHeight() + 4.0f);
    g.setColour (textDim);
    g.setFont (font (9.5f, true));
    g.drawText ("-1", corrArea.withWidth (28), juce::Justification::centred);
    g.drawText ("+1", corrArea.withTrimmedLeft (corrArea.getWidth() - 28), juce::Justification::centred);
    g.setColour (col);
    g.drawText (juce::String (correlation, 2), juce::Rectangle<float> (bar.getCentreX() - 30, corrArea.getY() - 13, 60, 12), juce::Justification::centred);
}

} // namespace vision::ui
