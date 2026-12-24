#include "SourceView.h"
#include "CasqStyle.h"
#include "Theme.h"
#include "PluginProcessor.h"

#include <cmath>

namespace mirror::ui
{

namespace
{
    constexpr float kMinHz = 30.0f;
    constexpr float kMaxHz = 18000.0f;
}

SourceView::SourceView (MirrorProcessor& p) : proc (p)
{
    setOpaque (true);   // pinta todo su rectángulo: la ventana no se redibuja detrás en cada cuadro
    setRepaintsOnMouseActivity (false);
}

juce::Rectangle<int> SourceView::plotArea() const
{
    return getLocalBounds().reduced (14, 12).withTrimmedTop (22).withTrimmedLeft (30);
}

float SourceView::freqToY (float hz, float top, float height) const
{
    const float t = std::log (juce::jlimit (kMinHz, kMaxHz, hz) / kMinHz) / std::log (kMaxHz / kMinHz);
    return top + height * (1.0f - t);
}

void SourceView::resized()
{
    imageDirty = true;
}

//==============================================================================
void SourceView::update()
{
    bool needsRepaint = false;

    if (proc.getModelVersion() != shownVersion)
    {
        shownVersion = proc.getModelVersion();
        model = proc.getDisplayModel();
        imageDirty = true;
        needsRepaint = true;
    }

    float newHeads[16];
    const int n = proc.getPlayheads (newHeads, 16);
    if (n != numHeads || n > 0)
        needsRepaint = true;
    numHeads = n;
    std::copy (newHeads, newHeads + n, heads);

    auto& s = proc.apvts;
    const float ns = s.getRawParameterValue ("start")->load() * 0.01f;
    const float ne = s.getRawParameterValue ("end")->load() * 0.01f;
    const float na = s.getRawParameterValue ("loopStart")->load() * 0.01f;
    const float nb = s.getRawParameterValue ("loopEnd")->load() * 0.01f;
    const int nl = (int) s.getRawParameterValue ("loop")->load();
    if (ns != start || ne != end || na != loopA || nb != loopB || nl != loopMode)
    {
        start = ns;
        end = ne;
        loopA = na;
        loopB = nb;
        loopMode = nl;
        needsRepaint = true;
    }

    if (proc.isAnalysing() != analysing || analysing)
    {
        analysing = proc.isAnalysing();
        ++pulse;
        needsRepaint = true;
    }

    if (needsRepaint)
        repaint();
}

//==============================================================================
void SourceView::rebuildImage()
{
    imageDirty = false;
    const auto area = plotArea();
    if (model == nullptr || area.isEmpty())
    {
        image = {};
        return;
    }

    const float scale = 2.0f;      // se dibuja al doble para pantallas de alta densidad
    const int w = juce::roundToInt ((float) area.getWidth() * scale);
    const int h = juce::roundToInt ((float) area.getHeight() * scale);
    image = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());   // CPU: en Windows la de GPU es lenta
    juce::Graphics g (image);

    const Model& m = *model;
    const int frames = m.numFrames;

    // ---- Forma de onda reflejada (abajo, tenue)
    {
        const float mid = (float) h * 0.5f;
        juce::Path wave;
        const int cols = (int) m.waveMax.size();
        wave.startNewSubPath (0.0f, mid);
        for (int c = 0; c < cols; ++c)
            wave.lineTo ((float) c / (float) (cols - 1) * (float) w, mid - m.waveMax[(size_t) c] * mid * 0.9f);
        for (int c = cols - 1; c >= 0; --c)
            wave.lineTo ((float) c / (float) (cols - 1) * (float) w, mid - m.waveMin[(size_t) c] * mid * 0.9f);
        wave.closeSubPath();
        g.setColour (juce::Colours::white.withAlpha (0.045f));
        g.fillPath (wave);
    }

    if (m.engine == Engine::Additive)
    {
        // ---- Ruido como neblina
        if (m.numBands > 0)
        {
            const int stepX = juce::jmax (1, w / 300);
            for (int x = 0; x < w; x += stepX)
            {
                const int f = juce::jlimit (0, frames - 1, (int) ((double) x / w * m.duration / m.hopSeconds));
                for (int b = 0; b < m.numBands; ++b)
                {
                    const float p = m.noisePower[(size_t) f * (size_t) m.numBands + (size_t) b];
                    const float bwDb = 10.0f * std::log10 (p / (m.bandHi[(size_t) b] - m.bandLo[(size_t) b]) + 1e-14f) + 50.0f;
                    const float alpha = juce::jlimit (0.0f, 0.22f, (bwDb + 40.0f) / 40.0f * 0.22f);
                    if (alpha <= 0.01f)
                        continue;
                    const float y0 = freqToY (m.bandHi[(size_t) b], 0.0f, (float) h);
                    const float y1 = freqToY (m.bandLo[(size_t) b], 0.0f, (float) h);
                    g.setColour (violet.withAlpha (alpha));
                    g.fillRect ((float) x, y0, (float) stepX, y1 - y0);
                }
            }
        }

        // ---- Parciales
        float maxAmp = 1e-9f;
        for (float a : m.partAmp)
            maxAmp = std::max (maxAmp, a);

        const int stepX = juce::jmax (1, w / 700);
        for (int k = m.numPartials - 1; k >= 0; --k)
        {
            const auto colour = accentAt ((float) k / (float) juce::jmax (1, m.numPartials - 1));
            float px = -1.0f, py = 0.0f;
            for (int x = 0; x <= w; x += stepX)
            {
                const int f = juce::jlimit (0, frames - 1, (int) ((double) x / w * m.duration / m.hopSeconds));
                const float a = m.partAmp[(size_t) f * (size_t) m.numPartials + (size_t) k];
                const float fr = m.partFreq[(size_t) f * (size_t) m.numPartials + (size_t) k];
                const float y = freqToY (fr, 0.0f, (float) h);
                const float db = 20.0f * std::log10 (a / maxAmp + 1e-9f);
                const float alpha = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);

                if (px >= 0.0f && alpha > 0.02f)
                {
                    g.setColour (colour.withAlpha (alpha * 0.25f));
                    g.drawLine (px, py, (float) x, y, 5.0f);
                    g.setColour (colour.withAlpha (alpha));
                    g.drawLine (px, py, (float) x, y, 1.6f);
                }
                px = (float) x;
                py = y;
            }
        }
    }
    else
    {
        // ---- Espectrograma
        float maxMag = 1e-9f;
        for (float v : m.mag)
            maxMag = std::max (maxMag, v);

        juce::Image::BitmapData bd (image, juce::Image::BitmapData::readWrite);
        const double binHz = m.sourceRate / m.fftSize;
        for (int x = 0; x < w; ++x)
        {
            const int f = juce::jlimit (0, frames - 1, (int) std::lround (m.frameAt ((double) x / w * m.duration)));
            const float* mg = m.mag.data() + (size_t) f * (size_t) m.numBins;
            for (int y = 0; y < h; ++y)
            {
                const float t = 1.0f - (float) y / (float) h;
                const float hz = kMinHz * std::pow (kMaxHz / kMinHz, t);
                const int bin = juce::jlimit (0, m.numBins - 1, (int) (hz / binHz));
                const float db = 20.0f * std::log10 (mg[bin] / maxMag + 1e-9f);
                const float a = juce::jlimit (0.0f, 1.0f, (db + 70.0f) / 70.0f);
                if (a <= 0.01f)
                    continue;
                const auto c = accentAt (1.0f - a).withAlpha (a * a);
                const auto prev = bd.getPixelColour (x, y);
                bd.setPixelColour (x, y, prev.overlaidWith (c));
            }
        }
    }
}

//==============================================================================
void SourceView::paint (juce::Graphics& g)
{
    g.fillAll (casq::style::chassisColour);   // esquinas redondeadas con el color del chasis
    const auto bounds = getLocalBounds().toFloat();

    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0e0f17), 0.0f, 0.0f, juce::Colour (0xff090a10), 0.0f, bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, 16.0f);
    g.setColour ((dragOver ? cyan : outline).withAlpha (dragOver ? 0.9f : 0.8f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 16.0f, dragOver ? 2.0f : 1.0f);

    const auto area = plotArea();
    const auto af = area.toFloat();

    // Rejilla de frecuencias
    g.setFont (font (10.0f, true));
    for (float hz : { 100.0f, 1000.0f, 10000.0f })
    {
        const float y = freqToY (hz, af.getY(), af.getHeight());
        g.setColour (outline.withAlpha (0.45f));
        g.drawHorizontalLine ((int) y, af.getX(), af.getRight());
        g.setColour (textDim.withAlpha (0.8f));
        g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz),
                    juce::Rectangle<float> (af.getX() - 32.0f, y - 7.0f, 28.0f, 14.0f), juce::Justification::centredRight);
    }

    if (model == nullptr)
    {
        g.setColour (text.withAlpha (analysing ? 0.5f : 0.85f));
        g.setFont (font (16.0f, true));
        g.drawText (analysing ? "ANALYSING..." : "DROP A SAMPLE HERE  -  OR CLICK TO LOAD", af, juce::Justification::centred);
        g.setColour (textDim);
        g.setFont (font (11.5f, true));
        g.drawText ("WAV  -  AIFF  -  FLAC  -  MP3  -  OGG", af.translated (0.0f, 26.0f), juce::Justification::centred);
        return;
    }

    if (imageDirty)
        rebuildImage();

    if (image.isValid())
        g.drawImage (image, af, juce::RectanglePlacement::stretchToFit);

    // Loop
    if (loopMode > 0)
    {
        const float a = af.getX() + juce::jmin (loopA, loopB) * af.getWidth();
        const float b = af.getX() + juce::jmax (loopA, loopB) * af.getWidth();
        g.setColour (violet.withAlpha (0.10f));
        g.fillRect (a, af.getY(), b - a, af.getHeight());
        g.setColour (violet.withAlpha (0.8f));
        g.drawVerticalLine ((int) a, af.getY(), af.getBottom());
        g.drawVerticalLine ((int) b, af.getY(), af.getBottom());
        g.setFont (font (9.5f, true));
        g.drawText (loopMode == 2 ? "PING-PONG" : "LOOP", juce::Rectangle<float> (a + 4.0f, af.getY() + 2.0f, 80.0f, 12.0f),
                    juce::Justification::centredLeft);
    }

    // Fuera del tramo Start..End: más oscuro
    {
        const float xs = af.getX() + start * af.getWidth();
        const float xe = af.getX() + juce::jmax (end, start) * af.getWidth();
        g.setColour (bgBottom.withAlpha (0.6f));
        g.fillRect (af.getX(), af.getY(), xs - af.getX(), af.getHeight());
        g.fillRect (xe, af.getY(), af.getRight() - xe, af.getHeight());
    }

    // Fin
    {
        const float x = af.getX() + juce::jmax (end, start) * af.getWidth();
        g.setColour (violet.withAlpha (0.25f));
        g.fillRect (x - 2.0f, af.getY(), 4.0f, af.getHeight());
        g.setColour (violet);
        g.drawVerticalLine ((int) x, af.getY(), af.getBottom());
        juce::Path tri;
        tri.addTriangle (x - 5.0f, af.getBottom(), x + 5.0f, af.getBottom(), x, af.getBottom() - 7.0f);
        g.fillPath (tri);
    }

    // Inicio
    {
        const float x = af.getX() + start * af.getWidth();
        g.setColour (cyan.withAlpha (0.25f));
        g.fillRect (x - 2.0f, af.getY(), 4.0f, af.getHeight());
        g.setColour (cyan);
        g.drawVerticalLine ((int) x, af.getY(), af.getBottom());
        juce::Path tri;
        tri.addTriangle (x - 5.0f, af.getBottom(), x + 5.0f, af.getBottom(), x, af.getBottom() - 7.0f);
        g.fillPath (tri);
    }

    // Voces sonando
    for (int i = 0; i < numHeads; ++i)
    {
        const float x = af.getX() + heads[i] * af.getWidth();
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillRect (x - 3.0f, af.getY(), 6.0f, af.getHeight());
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        g.drawVerticalLine ((int) x, af.getY(), af.getBottom());
    }

    // Información
    const auto info = getLocalBounds().reduced (16, 8).removeFromTop (16);
    g.setFont (font (11.5f, true));
    g.setColour (text);
    juce::String left = proc.getSourceName().toUpperCase();
    g.drawText (left, info, juce::Justification::centredLeft);

    juce::String right;
    right << sourceTypeName ((int) model->type) << "  -  " << qualityName ((int) model->quality) << "  -  ";
    right << (model->pitched ? "ROOT " + MirrorProcessor::noteName ((int) std::lround (69.0 + 12.0 * std::log2 (model->rootHz / 440.0)))
                             : juce::String ("NO PITCH"));
    right << "  -  " << juce::String (model->duration, 2) << " s";
    if (model->engine == Engine::Additive)
        right << "  -  " << model->numPartials << " PARTIALS";
    else
        right << "  -  FFT " << model->fftSize;
    g.setColour (textDim);
    g.drawText (right.toUpperCase(), info, juce::Justification::centredRight);

    if (analysing)
    {
        const float a = 0.5f + 0.5f * std::sin ((float) pulse * 0.35f);
        g.setColour (bgBottom.withAlpha (0.55f));
        g.fillRect (af);
        g.setColour (cyan.withAlpha (0.5f + 0.5f * a));
        g.setFont (font (15.0f, true));
        g.drawText ("ANALYSING...", af, juce::Justification::centred);
    }

    const auto status = proc.getStatus();
    if (status.isNotEmpty() && ! analysing)
    {
        g.setColour (juce::Colour (0xffff7a7a));
        g.setFont (font (11.0f, true));
        g.drawText (status, af.withTrimmedTop (af.getHeight() - 18.0f), juce::Justification::centred);
    }
}

//==============================================================================
void SourceView::setMarkerFromX (float x)
{
    const auto af = plotArea().toFloat();
    float v = juce::jlimit (0.0f, 1.0f, (x - af.getX()) / af.getWidth());
    // Start y End no se cruzan
    if (draggingParam == "start")
        v = juce::jmin (v, end - 0.005f);
    else
        v = juce::jmax (v, start + 0.005f);
    if (auto* p = proc.apvts.getParameter (draggingParam))
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (0.0f, 100.0f, v * 100.0f)));
}

void SourceView::mouseDown (const juce::MouseEvent& e)
{
    if (model == nullptr)
    {
        if (onLoadClicked)
            onLoadClicked();
        return;
    }

    // Se mueve el marcador más cercano al clic (Start o End)
    const auto af = plotArea().toFloat();
    const float xs = af.getX() + start * af.getWidth();
    const float xe = af.getX() + end * af.getWidth();
    draggingParam = std::abs ((float) e.x - xe) < std::abs ((float) e.x - xs) ? "end" : "start";
    if (auto* p = proc.apvts.getParameter (draggingParam))
        p->beginChangeGesture();
    setMarkerFromX ((float) e.x);
}

void SourceView::mouseDrag (const juce::MouseEvent& e)
{
    if (model != nullptr && draggingParam.isNotEmpty())
        setMarkerFromX ((float) e.x);
}

void SourceView::mouseUp (const juce::MouseEvent&)
{
    if (model != nullptr && draggingParam.isNotEmpty())
        if (auto* p = proc.apvts.getParameter (draggingParam))
            p->endChangeGesture();
    draggingParam = {};
}

bool SourceView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
        if (proc.canLoad (f))
            return true;
    return false;
}

namespace
{
    // Rutas dentro de un texto arrastrado (una por línea, con o sin "file://")
    juce::StringArray pathsInText (const juce::String& text)
    {
        juce::StringArray out;
        for (auto line : juce::StringArray::fromLines (text))
        {
            line = line.trim().unquoted();
            if (line.startsWithIgnoreCase ("file://"))
                line = juce::URL::removeEscapeChars (line.fromFirstOccurrenceOf ("file://", false, true)).trimCharactersAtStart ("/");
            if (line.isNotEmpty() && juce::File::isAbsolutePath (line))
                out.add (line);
            else if (line.isNotEmpty() && juce::File::isAbsolutePath ("/" + line))
                out.add ("/" + line);
        }
        return out;
    }
}

bool SourceView::isInterestedInTextDrag (const juce::String& text)
{
    for (const auto& p : pathsInText (text))
        if (proc.canLoad (p))
            return true;
    return false;
}

void SourceView::textDropped (const juce::String& text, int x, int y)
{
    juce::StringArray files;
    for (const auto& p : pathsInText (text))
        if (juce::File (p).existsAsFile())
            files.add (p);
    filesDropped (files, x, y);
}

void SourceView::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();
    for (const auto& f : files)
        if (proc.canLoad (f))
        {
            if (onFileDropped)
                onFileDropped (juce::File (f));
            return;
        }
}

} // namespace mirror::ui
