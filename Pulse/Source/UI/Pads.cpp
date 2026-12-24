#include "Pads.h"
#include "Theme.h"
#include "Physical.h"
#include "CasqStyle.h"
#include "../PluginProcessor.h"

#include <cmath>

namespace pulse::ui
{

//==============================================================================
PadGrid::PadGrid (PulseProcessor& p) : processor (p)
{
    for (int v = 0; v < 8; ++v)
        lastHits[(size_t) v] = processor.getHitCount (v);
    startTimerHz (30);
}

void PadGrid::setSelected (int v)
{
    selected = juce::jlimit (0, pulse::numVoices - 1, v);
    repaint();
}

juce::Rectangle<float> PadGrid::padBounds (int v) const
{
    // Margen alrededor para que el resplandor de los pads no quede cortado en los bordes
    const float margin = 8.0f, gap = 10.0f;
    const float w = ((float) getWidth() - margin * 2.0f - gap * 7.0f) / 8.0f;
    return { margin + (float) v * (w + gap), margin, w, (float) getHeight() - buttonRowHeight - margin };
}

juce::Rectangle<float> PadGrid::buttonBounds (int v, bool solo) const
{
    const auto pad = padBounds (v);
    auto row = juce::Rectangle<float> (pad.getX(), pad.getBottom() + 8.0f, pad.getWidth(), buttonRowHeight - 8.0f);
    const float bw = (row.getWidth() - 6.0f) * 0.5f;
    return solo ? row.withTrimmedLeft (bw + 6.0f) : row.withWidth (bw);
}

bool PadGrid::isOn (int v, const char* which) const
{
    if (auto* raw = processor.apvts.getRawParameterValue (PulseProcessor::paramId (v, which)))
        return raw->load() > 0.5f;
    return false;
}

void PadGrid::toggle (int v, const char* which)
{
    if (auto* prm = processor.apvts.getParameter (PulseProcessor::paramId (v, which)))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (isOn (v, which) ? 0.0f : 1.0f);
        prm->endChangeGesture();
    }
    repaint();
}

void PadGrid::timerCallback()
{
    bool dirty = false;
    for (int v = 0; v < 8; ++v)
    {
        const int h = processor.getHitCount (v);
        float target = juce::jlimit (0.0f, 1.0f, std::sqrt (processor.getVoiceLevel (v)) * 1.1f);
        if (target < 0.02f) target = 0.0f;
        if (h != lastHits[(size_t) v])
        {
            lastHits[(size_t) v] = h;
            target = 1.0f;
        }
        auto& gl = glow[(size_t) v];
        const float next = juce::jmax (target, gl * 0.82f);        // sube al instante, baja suave (sin parpadeo)
        if (std::abs (next - gl) > 0.004f)
        {
            gl = next;
            repaint (padBounds (v).expanded (16.0f).getSmallestIntegerContainer());   // solo ese pad, no toda la fila
        }
    }
    juce::uint32 switches = 0;
    for (int v = 0; v < 8; ++v)
        switches |= (isOn (v, "mute") ? 1u : 0u) << (v * 2) | (isOn (v, "solo") ? 2u : 0u) << (v * 2);
    if (switches != lastSwitches) { lastSwitches = switches; dirty = true; }

    if (dirty) repaint();
}

void PadGrid::paint (juce::Graphics& g)
{
    for (int v = 0; v < 8; ++v)
    {
        const auto r = padBounds (v).reduced (1.0f);
        const auto col = voiceColour (v);
        const float gl = glow[(size_t) v];
        const bool sel = v == selected;
        const bool muted = processor.isMuted (v);

        // Pad de silicona que sobresale: un costado más oscuro (grosor), la cara de arriba iluminada desde adentro
        // y al sonar se hunde un poco y su luz se escapa por los bordes.
        const float press = 2.5f * gl;
        const float depth = 5.0f;
        const auto face = r.withTrimmedBottom (depth).translated (0.0f, press);
        const auto sideRect = r.withTrimmedTop (depth + press);

        if (gl > 0.01f)
            for (int i = 4; i >= 1; --i)
            {
                g.setColour (col.withAlpha (0.06f * gl * (float) (5 - i)));
                g.fillRoundedRectangle (face.expanded ((float) i * 2.2f), 14.0f + (float) i * 2.0f);
            }

        casq::style::cachedShadow (g, r, 14.0f, 0.8f - 0.3f * gl, 14, { 0, (int) (6.0f - press) });

        g.setColour (col.darker (2.4f).interpolatedWith (juce::Colour (0xff07080c), 0.35f));
        g.fillRoundedRectangle (sideRect, 14.0f);

        const float lit = 0.16f + 0.55f * gl;                       // siempre encendido suave, fuerte al golpear
        const auto faceTop = juce::Colour (0xff1b1d27).interpolatedWith (col, lit + 0.06f);
        const auto faceBottom = juce::Colour (0xff101118).interpolatedWith (col, lit * 0.7f);
        g.setGradientFill (juce::ColourGradient (faceTop, face.getX(), face.getY(), faceBottom, face.getX(), face.getBottom(), false));
        g.fillRoundedRectangle (face, 14.0f);

        // Luz interior que sale desde el centro del pad
        g.setGradientFill (juce::ColourGradient (col.withAlpha (0.10f + 0.35f * gl), face.getCentreX(), face.getCentreY(),
                                                 col.withAlpha (0.0f), face.getCentreX(), face.getY() - face.getHeight() * 0.1f, true));
        g.fillRoundedRectangle (face, 14.0f);

        phys::bevel (g, face, 14.0f, 0.22f + 0.15f * gl, 0.35f);

        if (sel)
        {
            g.setColour (col.withAlpha (0.7f));
            g.drawRoundedRectangle (face.reduced (0.8f), 13.5f, 1.4f);
        }

        // Punto de color + nombre + nota MIDI
        const auto dot = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ face.getCentreX(), face.getY() + 24.0f });
        g.setColour (col.withAlpha (0.25f + 0.5f * gl));
        g.fillEllipse (dot.expanded (4.0f + 4.0f * gl));
        g.setColour (col);
        g.fillEllipse (dot);

        g.setColour (sel ? text : text.withAlpha (0.85f));
        if (muted) g.setColour (textDim.withAlpha (0.7f));
        g.setFont (font (12.5f, true));
        g.drawFittedText (juce::String (pulse::voiceName (v)).toUpperCase(),
                          face.withTrimmedTop (face.getHeight() * 0.46f).withHeight (20.0f).toNearestInt(),
                          juce::Justification::centred, 1, 0.8f);

        g.setColour (textDim.withAlpha (0.8f));
        g.setFont (font (10.5f, true));
        g.drawText (noteName (pulse::voiceNote (v)), face.withTrimmedTop (face.getHeight() - 24.0f).withHeight (18.0f),
                    juce::Justification::centred);

        // Velo oscuro si la voz no se oye (mute, o el solo de otra voz)
        if (muted)
        {
            g.setColour (juce::Colour (0xff07080c).withAlpha (0.5f));
            g.fillRoundedRectangle (face, 14.0f);
        }

        // Botones M (mute) y S (solo)
        for (int b = 0; b < 2; ++b)
        {
            const bool solo = b == 1;
            const bool on = isOn (v, solo ? "solo" : "mute");
            const auto br = buttonBounds (v, solo).reduced (0.5f);
            const auto onCol = solo ? sky : yellow;

            casq::style::cachedShadow (g, br, 6.0f, 0.7f, 6, { 0, on ? 1 : 3 });
            g.setGradientFill (juce::ColourGradient (juce::Colour (on ? 0xff22242f : 0xff23252f), br.getX(), br.getY(),
                                                     juce::Colour (0xff121319), br.getX(), br.getBottom(), false));
            g.fillRoundedRectangle (br, 6.0f);
            phys::bevel (g, br, 6.0f, on ? 0.08f : 0.16f, 0.4f);

            // LED
            const auto led = juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ br.getX() + 13.0f, br.getCentreY() });
            if (on)
            {
                g.setColour (onCol.withAlpha (0.35f));
                g.fillEllipse (led.expanded (4.0f));
            }
            g.setColour (on ? onCol : juce::Colour (0xff2c2f3c));
            g.fillEllipse (led);

            g.setColour (on ? onCol : textDim);
            g.setFont (font (11.0f, true));
            g.drawText (solo ? "S" : "M", br.withTrimmedLeft (12.0f), juce::Justification::centred);
        }
    }
}

void PadGrid::mouseDown (const juce::MouseEvent& e)
{
    for (int v = 0; v < 8; ++v)
    {
        for (int b = 0; b < 2; ++b)
            if (buttonBounds (v, b == 1).contains (e.position))
            {
                toggle (v, b == 1 ? "solo" : "mute");
                return;
            }

        const auto r = padBounds (v);
        if (r.contains (e.position))
        {
            // Más arriba = más fuerte (0.45 abajo, 1.0 arriba)
            const float vel = juce::jmap (juce::jlimit (0.0f, 1.0f, (e.position.y - r.getY()) / r.getHeight()), 1.0f, 0.45f);
            processor.triggerFromUi (v, vel);
            if (v != selected)
            {
                setSelected (v);
                if (onSelect) onSelect (v);
            }
            return;
        }
    }
}

//==============================================================================
HitView::HitView (PulseProcessor& p) : processor (p)
{
    startTimerHz (20);
}

void HitView::setVoice (int v)
{
    voice = v;
    haveShape = false;
    recompute();
}

void HitView::timerCallback()
{
    const auto p = processor.readVoiceParams (voice);
    const std::array<float, 9> now { p.tune, p.attackMs, p.decayMs, p.tone, p.snap, p.drive, p.levelDb, p.pan, (float) p.wave };
    if (! haveShape || now != lastParams)
        recompute();
}

void HitView::recompute()
{
    auto p = processor.readVoiceParams (voice);
    lastParams = { p.tune, p.attackMs, p.decayMs, p.tone, p.snap, p.drive, p.levelDb, p.pan, (float) p.wave };
    haveShape = true;

    // Se dibuja siempre a volumen y paneo neutros: lo que importa es la forma
    p.levelDb = 0.0f;
    p.pan = 0.0f;

    constexpr double fs = 24000.0;
    lengthSeconds = juce::jlimit (0.15f, 4.0f, (p.attackMs + p.decayMs * 1.2f) * 0.001f + 0.05f);
    const int total = (int) (lengthSeconds * fs);

    pulse::DrumEngine e;
    e.prepare (fs);
    e.setParams (voice, p);
    e.trigger (voice, 1.0f);

    std::vector<float> l ((size_t) total, 0.0f), r ((size_t) total, 0.0f);
    e.render (l.data(), r.data(), total);

    const int cols = 320;
    highs.assign ((size_t) cols, -2.0f);
    lows.assign ((size_t) cols, 2.0f);
    float maxPeak = 1.0e-6f;
    for (int i = 0; i < total; ++i)
    {
        const int c = juce::jmin (cols - 1, i * cols / total);
        const float x = (l[(size_t) i] + r[(size_t) i]) * 0.7071f;
        highs[(size_t) c] = juce::jmax (highs[(size_t) c], x);
        lows[(size_t) c]  = juce::jmin (lows[(size_t) c], x);
        maxPeak = juce::jmax (maxPeak, std::abs (x));
    }
    for (size_t c = 0; c < highs.size(); ++c)
    {
        highs[c] /= maxPeak;
        lows[c] /= maxPeak;
    }

    repaint();
}

void HitView::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();

    // Pantalla hundida en el chasis: marco, vidrio oscuro y sombra interior
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff050508), area.getX(), area.getY(),
                                             juce::Colour (0xff1c1e27), area.getX(), area.getBottom(), false));
    g.fillRoundedRectangle (area, 14.0f);
    const auto glass = area.reduced (5.0f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0d0f16), glass.getX(), glass.getY(),
                                             juce::Colour (0xff07080c), glass.getX(), glass.getBottom(), false));
    g.fillRoundedRectangle (glass, 10.0f);
    casq::style::innerShade (g, glass, 10.0f, 1.3f);

    auto plot = area.reduced (16.0f, 14.0f);
    plot.removeFromTop (16.0f);
    const auto axis = plot.removeFromBottom (14.0f);

    // Rejilla de tiempo
    const float step = lengthSeconds > 1.5f ? 0.5f : (lengthSeconds > 0.6f ? 0.2f : (lengthSeconds > 0.25f ? 0.1f : 0.05f));
    g.setFont (font (9.5f, true));
    for (float t = 0.0f; t <= lengthSeconds + 0.0001f; t += step)
    {
        const float x = plot.getX() + plot.getWidth() * t / lengthSeconds;
        g.setColour (outline.withAlpha (0.35f));
        g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
        g.setColour (textDim.withAlpha (0.6f));
        const auto label = t < 1.0f ? juce::String ((int) std::lround (t * 1000.0f)) + " ms" : juce::String (t, 1) + " s";
        g.drawText (label, juce::Rectangle<float> (x - 30.0f, axis.getY(), 60.0f, axis.getHeight()), juce::Justification::centred);
    }

    g.setColour (outline.withAlpha (0.5f));
    g.drawHorizontalLine ((int) plot.getCentreY(), plot.getX(), plot.getRight());

    const auto col = voiceColour (voice);

    if (! highs.empty())
    {
        const int n = (int) highs.size();
        const float cy = plot.getCentreY(), h = plot.getHeight() * 0.47f;
        auto xAt = [&] (int i) { return plot.getX() + plot.getWidth() * (float) i / (float) (n - 1); };

        juce::Path shape, top, bottom;
        for (int i = 0; i < n; ++i)
        {
            const float y = cy - highs[(size_t) i] * h;
            if (i == 0) { shape.startNewSubPath (xAt (i), y); top.startNewSubPath (xAt (i), y); }
            else        { shape.lineTo (xAt (i), y); top.lineTo (xAt (i), y); }
        }
        for (int i = n - 1; i >= 0; --i)
        {
            const float y = cy - lows[(size_t) i] * h;
            shape.lineTo (xAt (i), y);
            if (i == n - 1) bottom.startNewSubPath (xAt (i), y); else bottom.lineTo (xAt (i), y);
        }
        shape.closeSubPath();

        g.saveState();
        g.reduceClipRegion (plot.toNearestInt());
        g.setGradientFill (juce::ColourGradient (col.withAlpha (0.55f), plot.getX(), cy,
                                                 col.withAlpha (0.10f), plot.getRight(), cy, false));
        g.fillPath (shape);
        g.setColour (col.withAlpha (0.9f));
        g.strokePath (top, juce::PathStrokeType (1.3f));
        g.strokePath (bottom, juce::PathStrokeType (1.3f));
        g.restoreState();
    }

    // Título
    g.setColour (col);
    g.fillRoundedRectangle (area.getX() + 16.0f, area.getY() + 15.0f, 4.0f, 12.0f, 2.0f);
    g.setColour (text);
    g.setFont (font (12.5f, true));
    g.drawText (juce::String (pulse::voiceName (voice)).toUpperCase(),
                juce::Rectangle<float> (area.getX() + 26.0f, area.getY() + 10.0f, 200.0f, 22.0f), juce::Justification::centredLeft);

    // Reflejo del vidrio
    juce::Path refl;
    refl.startNewSubPath (glass.getX(), glass.getY());
    refl.lineTo (glass.getX() + glass.getWidth() * 0.55f, glass.getY());
    refl.lineTo (glass.getX() + glass.getWidth() * 0.25f, glass.getBottom());
    refl.lineTo (glass.getX(), glass.getBottom());
    refl.closeSubPath();
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (phys::rounded (glass, 10.0f));
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.045f), glass.getX(), glass.getY(),
                                             juce::Colours::white.withAlpha (0.0f), glass.getCentreX(), glass.getBottom(), false));
    g.fillPath (refl);
}

} // namespace pulse::ui
