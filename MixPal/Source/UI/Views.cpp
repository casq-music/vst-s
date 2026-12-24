#include "Views.h"
#include "Theme.h"
#include "CasqStyle.h"
#include "PluginProcessor.h"
#include "Dsp/Chain.h"
#include "Dsp/Profiles.h"

#include <cmath>

namespace mixpal::ui
{

namespace
{
    constexpr float kMinHz = 20.0f, kMaxHz = 20000.0f;
    constexpr float kEqRange = 18.0f;                  // +-18 dB para la curva de EQ
    constexpr float kSpecTop = -6.0f, kSpecBottom = -96.0f;

    juce::String eqId (int band, char what) { return "eq" + juce::String (band) + juce::String::charToString (what); }

    juce::String hzText (float hz)
    {
        return hz >= 1000.0f ? juce::String (hz / 1000.0f, hz >= 10000.0f ? 1 : 2) + " kHz" : juce::String (hz, 0) + " Hz";
    }
}

//==============================================================================
EqGraph::EqGraph (MixPalProcessor& p) : proc (p)
{
    setOpaque (true);   // pinta todo su rectángulo: la ventana no se redibuja detrás en cada cuadro
    specIn.fill (-120.0f);
    specOut.fill (-120.0f);
}

juce::Rectangle<float> EqGraph::plot() const
{
    return getLocalBounds().toFloat().reduced (14.0f, 12.0f).withTrimmedLeft (22.0f).withTrimmedBottom (14.0f);
}

float EqGraph::xForFreq (float hz) const
{
    const auto r = plot();
    return r.getX() + r.getWidth() * std::log (juce::jlimit (kMinHz, kMaxHz, hz) / kMinHz) / std::log (kMaxHz / kMinHz);
}

float EqGraph::freqForX (float x) const
{
    const auto r = plot();
    return kMinHz * std::pow (kMaxHz / kMinHz, juce::jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth()));
}

float EqGraph::yForEq (float db) const
{
    const auto r = plot();
    return r.getCentreY() - db / kEqRange * r.getHeight() * 0.5f;
}

float EqGraph::eqForY (float y) const
{
    const auto r = plot();
    return juce::jlimit (-kEqRange, kEqRange, (r.getCentreY() - y) / (r.getHeight() * 0.5f) * kEqRange);
}

float EqGraph::yForSpec (float db) const
{
    const auto r = plot();
    return r.getY() + r.getHeight() * (kSpecTop - juce::jlimit (kSpecBottom, kSpecTop, db)) / (kSpecTop - kSpecBottom);
}

void EqGraph::update()
{
    std::array<float, SpectrumAnalyzer::kDisplayPoints> in, out;
    proc.getDisplay (in, out);
    for (size_t i = 0; i < in.size(); ++i)
    {
        // Sube rápido, baja suave
        specIn[i] = in[i] > specIn[i] ? in[i] : specIn[i] - 0.8f;
        specOut[i] = out[i] > specOut[i] ? out[i] : specOut[i] - 0.8f;
    }
    repaint();
}

juce::Point<float> EqGraph::nodePosition (int node) const
{
    const auto s = proc.currentSettings();
    if (node == 7)
    {
        const float x = xForFreq (s.hpfFreq);
        return { x, yForEq ((float) TrackChain::responseDb (s, s.hpfFreq, 48000.0)) };
    }
    const auto& b = s.eq[(size_t) node];
    return { xForFreq (b.freq), yForEq (b.gainDb * s.amount) };
}

int EqGraph::nodeAt (juce::Point<float> p) const
{
    int best = -1;
    float bestD = 14.0f;
    for (int n = 0; n < 8; ++n)
    {
        const float d = nodePosition (n).getDistanceFrom (p);
        if (d < bestD)
        {
            bestD = d;
            best = n;
        }
    }
    return best;
}

void EqGraph::setParam (const juce::String& id, float value)
{
    if (auto* p = proc.apvts.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

void EqGraph::mouseDown (const juce::MouseEvent& e)
{
    dragging = nodeAt (e.position);
    if (dragging < 0)
        return;
    auto begin = [this] (const juce::String& id) { if (auto* p = proc.apvts.getParameter (id)) p->beginChangeGesture(); };
    if (dragging == 7)
    {
        begin ("hpfFreq");
        setParam ("hpfOn", 1.0f);
    }
    else
    {
        begin (eqId (dragging, 'f'));
        begin (eqId (dragging, 'g'));
    }
}

void EqGraph::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;
    if (dragging == 7)
    {
        setParam ("hpfFreq", juce::jlimit (10.0f, 1000.0f, freqForX (e.position.x)));
        return;
    }
    const float amount = juce::jmax (0.05f, proc.apvts.getRawParameterValue ("amount")->load() * 0.01f);
    setParam (eqId (dragging, 'f'), freqForX (e.position.x));
    setParam (eqId (dragging, 'g'), eqForY (e.position.y) / amount);
}

void EqGraph::mouseUp (const juce::MouseEvent&)
{
    if (dragging < 0)
        return;
    auto end = [this] (const juce::String& id) { if (auto* p = proc.apvts.getParameter (id)) p->endChangeGesture(); };
    if (dragging == 7)
        end ("hpfFreq");
    else
    {
        end (eqId (dragging, 'f'));
        end (eqId (dragging, 'g'));
    }
    dragging = -1;
}

void EqGraph::mouseMove (const juce::MouseEvent& e)
{
    const int h = nodeAt (e.position);
    if (h != hovering)
    {
        hovering = h;
        setMouseCursor (h >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }
}

void EqGraph::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int n = nodeAt (e.position);
    if (n < 0 || n == 7)
        return;
    const float q = proc.apvts.getRawParameterValue (eqId (n, 'q'))->load();
    setParam (eqId (n, 'q'), juce::jlimit (0.1f, 16.0f, q * std::pow (1.25f, w.deltaY * 4.0f)));
}

void EqGraph::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);
    if (n == 7)
        setParam ("hpfOn", 0.0f);
    else if (n >= 0)
        setParam (eqId (n, 'g'), 0.0f);
}

void EqGraph::paint (juce::Graphics& g)
{
    g.fillAll (casq::style::chassisColour);   // esquinas redondeadas con el color del chasis
    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0e0f17), 0.0f, 0.0f, juce::Colour (0xff090a10), 0.0f, bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, 16.0f);
    g.setColour (outline.withAlpha (0.8f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 16.0f, 1.0f);

    const auto r = plot();
    const bool hub = proc.getMode() == MixPalProcessor::Mode::Hub;
    const bool active = proc.apvts.getRawParameterValue ("active")->load() > 0.5f;

    // Rejilla
    g.setFont (font (9.5f, true));
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xForFreq (hz);
        g.setColour (outline.withAlpha (0.35f));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        g.setColour (textDim.withAlpha (0.8f));
        g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000)) + "k" : juce::String ((int) hz),
                    juce::Rectangle<float> (x - 20.0f, r.getBottom() + 2.0f, 40.0f, 12.0f), juce::Justification::centred);
    }
    for (float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
    {
        const float y = yForEq (db);
        g.setColour (outline.withAlpha (db == 0.0f ? 0.7f : 0.3f));
        g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
        g.setColour (textDim.withAlpha (0.7f));
        g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), juce::Rectangle<float> (r.getX() - 26.0f, y - 6.0f, 22.0f, 12.0f),
                    juce::Justification::centredRight);
    }

    // ---- Analizador
    auto specPath = [&] (const std::array<float, SpectrumAnalyzer::kDisplayPoints>& s, bool closed)
    {
        juce::Path p;
        for (int i = 0; i < SpectrumAnalyzer::kDisplayPoints; ++i)
        {
            const float x = xForFreq (SpectrumAnalyzer::displayFrequency (i));
            const float y = yForSpec (s[(size_t) i]);
            if (i == 0)
                p.startNewSubPath (closed ? x : x, closed ? r.getBottom() : y);
            if (i == 0 && closed)
                p.lineTo (x, y);
            else
                p.lineTo (x, y);
        }
        if (closed)
        {
            p.lineTo (r.getRight(), r.getBottom());
            p.closeSubPath();
        }
        return p;
    };

    g.setColour (juce::Colours::white.withAlpha (0.06f));
    g.fillPath (specPath (specIn, true));
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.strokePath (specPath (specIn, false), juce::PathStrokeType (1.0f));
    if (active)
    {
        g.setColour (cyan.withAlpha (0.35f));
        g.strokePath (specPath (specOut, false), juce::PathStrokeType (1.0f));
    }

    // ---- Curva objetivo y lo medido (escala del analizador)
    auto bandsPath = [&] (const std::array<float, kNumBands>& v)
    {
        juce::Path p;
        bool started = false;
        for (int b = 0; b < kNumBands; ++b)
        {
            const float x = xForFreq (bandCentres()[(size_t) b]);
            const float y = yForSpec (v[(size_t) b]);
            if (! started) { p.startNewSubPath (x, y); started = true; }
            else p.lineTo (x, y);
        }
        return p;
    };

    std::array<float, kNumBands> reference {};
    bool haveReference = false;
    if (hub)
    {
        const auto& rep = proc.getReport();
        if (rep.valid)
        {
            reference = rep.mixBands;
            haveReference = true;
        }
    }
    else if (proc.hasMeasurement())
    {
        reference = proc.getMeasuredBands();
        haveReference = true;
    }

    if (! haveReference)
    {
        // Sin medición: alinear con el analizador en vivo (promedio aproximado por banda)
        for (int b = 0; b < kNumBands; ++b)
        {
            const float hz = bandCentres()[(size_t) b];
            const int i = juce::jlimit (0, SpectrumAnalyzer::kDisplayPoints - 1,
                                        (int) std::lround (std::log (hz / 20.0f) / std::log (1000.0f) * (SpectrumAnalyzer::kDisplayPoints - 1)));
            reference[(size_t) b] = specIn[(size_t) i];
        }
    }

    const bool referenceAudible = *std::max_element (reference.begin(), reference.end()) > -90.0f;
    if (referenceAudible)
    {
        std::array<float, kNumBands> target;
        if (hub)
            target = alignTo (reference, proc.targetCurve());
        else
            target = alignTo (reference, instrumentShape (proc.effectiveInstrument()));

        if (hub || proc.effectiveInstrument() != Instrument::Other)
        {
            // Zona de tolerancia (+-2 dB) y la curva objetivo
            juce::Path band;
            for (int b = 0; b < kNumBands; ++b)
            {
                const float x = xForFreq (bandCentres()[(size_t) b]), y = yForSpec (target[(size_t) b] + 2.0f);
                if (b == 0) band.startNewSubPath (x, y); else band.lineTo (x, y);
            }
            for (int b = kNumBands - 1; b >= 0; --b)
                band.lineTo (xForFreq (bandCentres()[(size_t) b]), yForSpec (target[(size_t) b] - 2.0f));
            band.closeSubPath();
            g.setColour (violet.withAlpha (0.10f));
            g.fillPath (band);

            juce::Path dashed;
            const float dashes[] = { 5.0f, 4.0f };
            juce::PathStrokeType (1.4f).createDashedStroke (dashed, bandsPath (target), dashes, 2);
            g.setColour (violet.withAlpha (0.85f));
            g.fillPath (dashed);
        }

        if (haveReference)
        {
            g.setColour (juce::Colours::white.withAlpha (0.75f));
            g.strokePath (bandsPath (reference), juce::PathStrokeType (1.6f, juce::PathStrokeType::curved));
        }
    }

    // ---- Curva de la EQ
    const auto s = proc.currentSettings();
    juce::Path curve;
    for (int i = 0; i <= 240; ++i)
    {
        const float hz = kMinHz * std::pow (kMaxHz / kMinHz, (float) i / 240.0f);
        const float y = yForEq ((float) TrackChain::responseDb (s, hz, 48000.0));
        if (i == 0) curve.startNewSubPath (xForFreq (hz), y); else curve.lineTo (xForFreq (hz), y);
    }
    const float curveAlpha = active ? 1.0f : 0.55f;
    for (int i = 3; i >= 1; --i)
    {
        g.setColour (cyan.withAlpha (0.05f * (float) (4 - i) * curveAlpha));
        g.strokePath (curve, juce::PathStrokeType (2.0f + (float) i * 2.5f));
    }
    g.setGradientFill (juce::ColourGradient (cyan.withAlpha (curveAlpha), r.getX(), 0.0f, violet.withAlpha (curveAlpha), r.getRight(), 0.0f, false));
    g.strokePath (curve, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));

    // Nodos
    for (int n = 0; n < 8; ++n)
    {
        const bool used = n == 7 ? s.hpfOn : std::abs (s.eq[(size_t) n].gainDb) > 0.05f;
        const auto pos = nodePosition (n);
        const bool hot = n == hovering || n == dragging;
        const float rad = hot ? 7.0f : 5.0f;
        g.setColour ((used ? accentAt ((float) n / 7.0f) : textDim).withAlpha (used ? 1.0f : 0.5f));
        g.fillEllipse (juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (pos));
        if (hot)
        {
            g.setColour (juce::Colours::white);
            g.drawEllipse (juce::Rectangle<float> (rad * 2.0f + 4.0f, rad * 2.0f + 4.0f).withCentre (pos), 1.2f);
            juce::String label;
            if (n == 7)
                label = "HPF " + hzText (s.hpfFreq) + (s.hpfOn ? "" : " (off)");
            else
                label = hzText (s.eq[(size_t) n].freq) + "  " + (s.eq[(size_t) n].gainDb >= 0 ? "+" : "")
                        + juce::String (s.eq[(size_t) n].gainDb * s.amount, 1) + " dB  Q " + juce::String (s.eq[(size_t) n].q, 2);
            g.setFont (font (11.0f, true));
            g.setColour (text);
            g.drawText (label, juce::Rectangle<float> (pos.x - 90.0f, pos.y - 26.0f, 180.0f, 14.0f), juce::Justification::centred);
        }
    }

    // Leyenda
    g.setFont (font (10.0f, true));
    auto legend = getLocalBounds().reduced (18, 10).removeFromTop (14).toFloat();
    auto item = [&] (juce::Colour c, const juce::String& t, bool dash)
    {
        auto w = legend.removeFromRight (juce::GlyphArrangement::getStringWidth (font (10.0f, true), t) + 28.0f);
        g.setColour (c);
        if (dash)
            for (int i = 0; i < 3; ++i)
                g.fillRect (w.getX() + (float) i * 6.0f, w.getCentreY() - 0.7f, 4.0f, 1.4f);
        else
            g.fillRect (w.getX(), w.getCentreY() - 0.8f, 16.0f, 1.6f);
        g.setColour (textDim);
        g.drawText (t, w.withTrimmedLeft (20.0f), juce::Justification::centredLeft);
    };
    item (violet, hub ? "TARGET: " + proc.targetName().toUpperCase() : "TYPICAL " + juce::String (instrumentName ((int) proc.effectiveInstrument())).toUpperCase(), true);
    if (haveReference)
        item (juce::Colours::white, hub ? "YOUR MIX" : "MEASURED", false);
    item (cyan, hub ? "MASTER EQ" : (active ? "SUGGESTED EQ (PREVIEW ON)" : "SUGGESTED EQ"), false);
}

//==============================================================================
TextPanel::TextPanel (juce::String t) : title (std::move (t)) {}

void TextPanel::setLines (const std::vector<juce::String>& l, int highlightFirst)
{
    if (l != lines || highlightFirst != highlight)
    {
        lines = l;
        highlight = highlightFirst;
        repaint();
    }
}

void TextPanel::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    casq::style::drawRecessedPanel (g, bounds, 16.0f);
    g.setColour (outline.withAlpha (0.8f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 16.0f, 1.0f);

    auto area = getLocalBounds().reduced (18, 10);
    g.setColour (textDim);
    g.setFont (font (11.5f, true));
    g.drawText (title, area.removeFromTop (24), juce::Justification::centredLeft);
    area.removeFromTop (4);

    if (lines.empty())
    {
        g.setColour (textDim.withAlpha (0.8f));
        g.setFont (font (12.0f));
        g.drawFittedText (emptyText, area, juce::Justification::topLeft, 4);
        return;
    }

    for (size_t i = 0; i < lines.size(); ++i)
    {
        const bool hot = (int) i < highlight;
        juce::AttributedString as;
        as.setWordWrap (juce::AttributedString::byWord);
        as.append (lines[i], font (12.5f, hot), hot ? cyan : text);
        juce::TextLayout layout;
        layout.createLayout (as, (float) area.getWidth() - 16.0f);
        const int h = (int) std::ceil (layout.getHeight()) + 7;
        if (h > area.getHeight())
            break;
        auto row = area.removeFromTop (h);
        g.setColour (hot ? cyan : violet.withAlpha (0.8f));
        g.fillEllipse ((float) row.getX(), (float) row.getY() + 6.0f, 5.0f, 5.0f);
        layout.draw (g, row.withTrimmedLeft (14).toFloat());
    }

    casq::style::drawHalos (g, *this);
}

//==============================================================================
TrackTable::TrackTable (MixPalProcessor& p) : proc (p)
{
    allButton.setColour (juce::TextButton::buttonColourId, cyan.withAlpha (0.12f));
    allButton.setColour (juce::TextButton::textColourOffId, text);
    allButton.setTooltip ("Turns PREVIEW on (or off) on every track with MixPal.");
    allButton.onClick = [this]
    {
        const auto rows = proc.getLiveTracks();
        bool allOn = ! rows.empty();
        for (const auto& r : rows)
            allOn = allOn && r.previewOn;
        proc.setAllPreviews (! allOn);
        repaint();
    };
    addAndMakeVisible (allButton);
}

void TrackTable::resized()
{
    allButton.setBounds (getLocalBounds().reduced (16, 10).removeFromTop (24).removeFromRight (84).reduced (0, 1));
}

void TrackTable::mouseDown (const juce::MouseEvent& e)
{
    for (const auto& h : hits)
        if (h.area.expanded (3.0f).contains (e.position))
        {
            proc.setTrackPreview (h.id, ! h.on);
            repaint();
            return;
        }
}

void TrackTable::update()
{
    const auto rows = proc.getLiveTracks();
    bool allOn = ! rows.empty();
    for (const auto& r : rows)
        allOn = allOn && r.previewOn;
    // Verde = todas las pistas con PREVIEW activo; gris = no
    allButton.setColour (juce::TextButton::buttonColourId, allOn ? cyan : panelHi);
    allButton.setColour (juce::TextButton::textColourOffId, allOn ? bgBottom : textDim);
    allButton.setEnabled (! rows.empty());
    repaint();
}

void TrackTable::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    casq::style::drawRecessedPanel (g, bounds, 16.0f);
    g.setColour (outline.withAlpha (0.8f));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 16.0f, 1.0f);

    auto area = getLocalBounds().reduced (16, 10);
    auto header = area.removeFromTop (24);
    g.setColour (textDim);
    g.setFont (font (11.5f, true));
    g.drawText ("TRACKS", header, juce::Justification::centredLeft);
    g.setFont (font (9.5f, true));
    g.drawText ("LEVEL VS MIX  /  TARGET", header.withTrimmedLeft (150), juce::Justification::centredLeft);
    hits.clear();

    const auto rows = proc.getLiveTracks();
    if (rows.empty())
    {
        g.setColour (textDim.withAlpha (0.8f));
        g.setFont (font (12.0f));
        g.drawFittedText ("No tracks yet.\nPut MixPal on each track you want to include (mode TRACK), then press ANALYZE MIX here "
                          "while the drop plays.", area.reduced (0, 8), juce::Justification::topLeft, 6);
        return;
    }

    const int rowH = juce::jmin (34, area.getHeight() / juce::jmax (1, (int) rows.size()));
    for (const auto& r : rows)
    {
        auto row = area.removeFromTop (rowH);
        if (row.getHeight() < 16)
            break;
        g.setColour (panelHi.withAlpha (0.6f));
        g.fillRoundedRectangle (row.reduced (0, 2).toFloat(), 8.0f);

        auto inner = row.reduced (8, 0);
        const auto chip = r.colour.isTransparent() ? violet : r.colour;
        g.setColour (chip);
        g.fillRoundedRectangle (inner.removeFromLeft (4).reduced (0, 8).toFloat(), 2.0f);
        inner.removeFromLeft (8);

        auto nameArea = inner.removeFromLeft (130);
        g.setColour (text);
        g.setFont (font (12.0f, true));
        g.drawText (r.name.isEmpty() ? "Track" : r.name, nameArea.removeFromTop (nameArea.getHeight() / 2 + 2), juce::Justification::bottomLeft);
        g.setColour (textDim);
        g.setFont (font (9.5f, true));
        g.drawText (juce::String (instrumentName ((int) r.instrument)).toUpperCase(), nameArea, juce::Justification::topLeft);

        // Botoncito P: PREVIEW de esa pista (encendido = activo)
        {
            auto pArea = inner.removeFromRight (26).toFloat().withSizeKeepingCentre (20.0f, 20.0f);
            g.setColour (r.previewOn ? cyan : panelHi.brighter (0.15f));
            g.fillEllipse (pArea);
            g.setColour (r.previewOn ? cyan.withAlpha (0.35f) : outline);
            g.drawEllipse (pArea.expanded (r.previewOn ? 2.0f : 0.5f), r.previewOn ? 2.0f : 1.0f);
            g.setColour (r.previewOn ? bgBottom : textDim);
            g.setFont (font (10.0f, true));
            g.drawText ("P", pArea, juce::Justification::centred);
            hits.push_back ({ pArea, r.id, r.previewOn });
            inner.removeFromRight (6);
        }

        auto advice = inner.removeFromRight (90);
        auto bar = inner.reduced (6, rowH / 2 - 4);

        // Barra: nivel relativo a la mezcla (-30..0 dB); marca = objetivo
        g.setColour (bgBottom);
        g.fillRoundedRectangle (bar.toFloat(), 3.0f);
        auto toX = [&] (float db) { return (float) bar.getX() + (float) bar.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 30.0f) / 30.0f); };
        if (r.level.active)
        {
            const float x = toX (r.level.relative);
            g.setGradientFill (juce::ColourGradient (cyan, (float) bar.getX(), 0.0f, violet, (float) bar.getRight(), 0.0f, false));
            g.fillRoundedRectangle (juce::Rectangle<float> ((float) bar.getX(), (float) bar.getY(), x - (float) bar.getX(), (float) bar.getHeight()), 3.0f);
            const float tx = toX (r.level.target);
            g.setColour (juce::Colours::white);
            g.fillRect (tx - 1.0f, (float) bar.getY() - 3.0f, 2.0f, (float) bar.getHeight() + 6.0f);
        }
        else
        {
            // Nivel en vivo (sin análisis aún)
            const float x = (float) bar.getX() + (float) bar.getWidth() * juce::jlimit (0.0f, 1.0f, (r.liveLufs + 60.0f) / 60.0f);
            g.setColour (textDim.withAlpha (0.6f));
            g.fillRoundedRectangle (juce::Rectangle<float> ((float) bar.getX(), (float) bar.getY(), x - (float) bar.getX(), (float) bar.getHeight()), 3.0f);
        }

        g.setFont (font (11.5f, true));
        if (r.level.active)
        {
            if (r.level.delta == 0.0f)
            {
                g.setColour (cyan);
                g.drawText ("OK", advice, juce::Justification::centredRight);
            }
            else
            {
                g.setColour (r.level.delta > 0 ? cyan : violet);
                g.drawText ((r.level.delta > 0 ? "UP " : "DOWN ") + juce::String (std::abs (r.level.delta), 1) + " dB", advice,
                            juce::Justification::centredRight);
            }
        }
        else
        {
            g.setColour (textDim);
            g.drawText (r.liveLufs > -70.0f ? juce::String (r.liveLufs, 1) + " LUFS" : "-", advice, juce::Justification::centredRight);
        }
    }

    casq::style::drawHalos (g, *this);
}

} // namespace mixpal::ui
