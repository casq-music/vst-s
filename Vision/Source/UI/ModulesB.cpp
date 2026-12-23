#include "Modules.h"

namespace vision::ui
{

namespace
{
    // Color de nivel para medidores: verde - amarillo - rosa - blanco (clip)
    juce::Colour levelColour (float db)
    {
        if (db < -18.0f) return cyan;
        if (db < -6.0f)  return juce::Colour (palette::mix (palette::green, palette::yellow, (db + 18.0f) / 12.0f));
        if (db < -1.0f)  return juce::Colour (palette::mix (palette::yellow, palette::pink, (db + 6.0f) / 5.0f));
        return juce::Colour (palette::mix (palette::pink, palette::white, juce::jlimit (0.0f, 1.0f, db + 1.0f)));
    }

    void drawValue (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& label, const juce::String& value,
                    juce::Colour colour, float size, float glow = 0.0f)
    {
        g.setFont (font (9.5f, true));
        g.setColour (textDim);
        g.drawText (label, r.removeFromTop (12.0f), juce::Justification::left);
        g.setFont (font (size, true));
        if (glow > 0.05f)
        {
            g.setColour (colour.withAlpha (0.25f * glow));
            for (auto d : { juce::Point<float> (-1, 0), juce::Point<float> (1, 0), juce::Point<float> (0, -1), juce::Point<float> (0, 1) })
                g.drawText (value, r.translated (d.x * 1.5f, d.y * 1.5f), juce::Justification::left);
        }
        g.setColour (colour);
        g.drawText (value, r, juce::Justification::left);
    }
}

//==============================================================================
// LOUDNESS
LoudnessModule::LoudnessModule (VisionProcessor& p)
    : Module (p, 3, yellow, { "ldTarget", "ldHistory", "ldAutoReset" })
{
    histM.assign (3000, -120.0f);
    histS.assign (3000, -120.0f);
}

float LoudnessModule::target() const
{
    static const float t[] { -14.0f, -16.0f, -9.0f, -7.0f, -23.0f };
    return t[juce::jlimit (0, 4, choice ("ldTarget"))];
}

void LoudnessModule::addExtraMenuItems (juce::PopupMenu& m)
{
    m.addSeparator();
    m.addItem (10001, "Reset measurement");
}

void LoudnessModule::handleExtraMenuItem (int id)
{
    if (id == 10001)
        proc.requestLoudnessReset();
}

void LoudnessModule::resetDisplay()
{
    std::fill (histM.begin(), histM.end(), -120.0f);
    std::fill (histS.begin(), histS.end(), -120.0f);
    histCount = 0;
    proc.requestLoudnessReset();
}

void LoudnessModule::update (Engine& e)
{
    auto& L = proc.loudness;
    valM = L.momentary.load();
    valS = L.shortTerm.load();
    valI = L.integrated.load();
    lra = L.range.load();
    tp = L.truePeakMax.load();

    const int resets = L.resets.load();
    if (resets != seenResets)
    {
        seenResets = resets;
        std::fill (histM.begin(), histM.end(), -120.0f);
        std::fill (histS.begin(), histS.end(), -120.0f);
        histCount = 0;
    }

    // Historial a 10 Hz (solo si llega audio)
    tick += e.dt();
    while (tick >= 0.1)
    {
        tick -= 0.1;
        if (e.newLeft().empty())
            continue;
        histM[(size_t) histPos] = valM;
        histS[(size_t) histPos] = valS;
        histPos = (histPos + 1) % (int) histM.size();
        histCount = juce::jmin (histCount + 1, (int) histM.size());
    }
}

void LoudnessModule::paintContent (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto r = area.toFloat();
    const float tgt = target();
    auto colourFor = [tgt] (float v)
    {
        if (v < -70.0f) return textDim;
        if (std::abs (v - tgt) <= 1.0f) return cyan;
        return v > tgt ? pink : sky;
    };

    // Columna de valores
    auto values = r.removeFromLeft (juce::jmin (210.0f, r.getWidth() * 0.45f));
    const float big = juce::jlimit (20.0f, 40.0f, values.getHeight() * 0.16f);
    drawValue (g, values.removeFromTop (big + 14.0f), "SHORT TERM  LUFS", dbText (valS), colourFor (valS), big, valS > tgt + 1.0f ? 1.0f : 0.0f);
    values.removeFromTop (4.0f);
    auto row = values.removeFromTop (34.0f);
    drawValue (g, row.removeFromLeft (row.getWidth() * 0.5f), "MOMENTARY", dbText (valM), colourFor (valM), 17.0f);
    drawValue (g, row, "INTEGRATED", dbText (valI), colourFor (valI), 17.0f, std::abs (valI - tgt) <= 1.0f ? 0.8f : 0.0f);
    values.removeFromTop (4.0f);
    row = values.removeFromTop (34.0f);
    drawValue (g, row.removeFromLeft (row.getWidth() * 0.5f), "RANGE  LU", juce::String (lra, 1), sky, 17.0f);
    const bool tpHot = tp > -1.0f;
    drawValue (g, row, "TRUE PEAK  dBTP", dbText (tp), tpHot ? pink : white, 17.0f, tpHot ? 1.0f : 0.0f);
    values.removeFromTop (4.0f);
    row = values.removeFromTop (34.0f);
    drawValue (g, row.removeFromLeft (row.getWidth() * 0.5f), "PLR  LU", valI > -70.0f ? juce::String (tp - valI, 1) : "-", violet, 17.0f);
    drawValue (g, row, "TARGET", juce::String ((int) tgt) + " LUFS", yellow, 17.0f);

    // Historial
    r.removeFromLeft (10.0f);
    const float top = 0.0f, bottom = -48.0f;
    auto yFor = [&] (float v) { return r.getY() + (top - juce::jlimit (bottom, top, v)) / (top - bottom) * r.getHeight(); };
    g.setFont (font (9.0f));
    for (float db = 0; db >= bottom; db -= 6.0f)
    {
        g.setColour (outline.withAlpha (0.3f));
        g.drawHorizontalLine ((int) yFor (db), r.getX(), r.getRight());
        g.setColour (textDim.withAlpha (0.6f));
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (r.getRight() - 24, yFor (db) + 1, 22, 10), juce::Justification::right);
    }

    // Banda del objetivo (±1 LU)
    g.setColour (yellow.withAlpha (0.10f));
    g.fillRect (juce::Rectangle<float> (r.getX(), yFor (tgt + 1.0f), r.getWidth(), yFor (tgt - 1.0f) - yFor (tgt + 1.0f)));
    g.setColour (yellow.withAlpha (0.6f));
    const float dashes[] { 4.0f, 4.0f };
    g.drawDashedLine (juce::Line<float> (r.getX(), yFor (tgt), r.getRight(), yFor (tgt)), dashes, 2, 1.0f);

    static const int lengths[] { 300, 600, 3000 };
    const int len = lengths[juce::jlimit (0, 2, choice ("ldHistory"))];
    const int n = juce::jmin (len, histCount);
    if (n > 1)
    {
        juce::Path pm, ps;
        ps.startNewSubPath (r.getRight(), r.getBottom());
        const int step = juce::jmax (1, len / juce::jmax (1, (int) r.getWidth()));
        for (int k = 0; k < n; k += step)
        {
            const int idx = (histPos - 1 - k + (int) histM.size()) % (int) histM.size();
            const float x = r.getRight() - (float) k / (float) (len - 1) * r.getWidth();
            ps.lineTo (x, yFor (histS[(size_t) idx]));
            if (k == 0) pm.startNewSubPath (x, yFor (histM[(size_t) idx]));
            else pm.lineTo (x, yFor (histM[(size_t) idx]));
        }
        ps.lineTo (r.getRight() - (float) (n - 1) / (float) (len - 1) * r.getWidth(), r.getBottom());
        ps.closeSubPath();
        g.setGradientFill (juce::ColourGradient (cyan.withAlpha (0.55f), 0, r.getY(), sky.withAlpha (0.08f), 0, r.getBottom(), false));
        g.fillPath (ps);
        g.setColour (white.withAlpha (0.65f));
        g.strokePath (pm, juce::PathStrokeType (1.0f));
    }
}

//==============================================================================
// METERS
MetersModule::MetersModule (VisionProcessor& p)
    : Module (p, 4, pink, { "mtMode", "mtRange" })
{
}

void MetersModule::update (Engine& e)
{
    const auto& nl = e.newLeft();
    const auto& nr = e.newRight();
    const float dt = (float) e.dt();
    const double fs = e.sampleRate();
    const double a = std::exp (-1.0 / (0.3 * fs));             // RMS de 300 ms

    float pk[4] {};
    for (size_t i = 0; i < nl.size(); ++i)
    {
        const float v[4] { nl[i], nr[i], 0.5f * (nl[i] + nr[i]), 0.5f * (nl[i] - nr[i]) };
        for (int c = 0; c < 4; ++c)
        {
            pk[c] = juce::jmax (pk[c], std::abs (v[c]));
            meters[(size_t) c].ms = a * meters[(size_t) c].ms + (1.0 - a) * (double) v[c] * v[c];
        }
        cLL = a * cLL + (1 - a) * (double) nl[i] * nl[i];
        cRR = a * cRR + (1 - a) * (double) nr[i] * nr[i];
        cLR = a * cLR + (1 - a) * (double) nl[i] * nr[i];
    }

    for (int c = 0; c < 4; ++c)
    {
        auto& m = meters[(size_t) c];
        const float pdb = 20.0f * std::log10 (pk[c] + 1e-9f);
        m.peak = pdb > m.peak ? pdb : juce::jmax (pdb, m.peak - 26.0f * dt);
        m.rms = 10.0f * std::log10 ((float) m.ms + 1e-12f);
        if (m.peak >= m.hold) { m.hold = m.peak; m.holdAge = 0; }
        else if ((m.holdAge += dt) > 2.0f) m.hold -= 20.0f * dt;
    }

    const float tl = 20.0f * std::log10 (proc.loudness.recentTp[0].exchange (0.0f) + 1e-9f);
    const float tr = 20.0f * std::log10 (proc.loudness.recentTp[1].exchange (0.0f) + 1e-9f);
    tpHoldAge += dt;
    if (tl > tpL || tr > tpR || tpHoldAge > 2.0f)
    {
        tpL = tpHoldAge > 2.0f ? tl : juce::jmax (tpL, tl);
        tpR = tpHoldAge > 2.0f ? tr : juce::jmax (tpR, tr);
        tpHoldAge = 0;
    }

    corr = (cLL * cRR) > 1e-14 ? (float) juce::jlimit (-1.0, 1.0, cLR / std::sqrt (cLL * cRR)) : 1.0f;
    balance = (float) (10.0 * std::log10 ((cRR + 1e-12) / (cLL + 1e-12)));
}

void MetersModule::paintContent (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto r = area.toFloat();
    static const float ranges[] { 48.0f, 60.0f, 72.0f };
    const float range = ranges[juce::jlimit (0, 2, choice ("mtRange"))];
    const int mode = choice ("mtMode");         // 0 Peak, 1 RMS, 2 ambos

    auto bottomArea = r.removeFromBottom (44.0f);
    auto scale = r.removeFromLeft (26.0f);
    const auto barsArea = r.withTrimmedTop (14.0f).withTrimmedBottom (4.0f);
    auto yFor = [&] (float db) { return barsArea.getY() + juce::jlimit (0.0f, 1.0f, -db / range) * barsArea.getHeight(); };

    g.setFont (font (9.0f));
    for (float db = 0; db >= -range; db -= 6.0f)
    {
        g.setColour (textDim.withAlpha (0.7f));
        g.drawText (juce::String ((int) db), juce::Rectangle<float> (scale.getX(), yFor (db) - 5, 22, 10), juce::Justification::right);
        g.setColour (outline.withAlpha (0.25f));
        g.drawHorizontalLine ((int) yFor (db), barsArea.getX(), barsArea.getRight());
    }

    static const char* names[] { "L", "R", "M", "S" };
    const float gap = 10.0f;
    const float w = (barsArea.getWidth() - gap * 3.0f) / 4.0f;
    for (int c = 0; c < 4; ++c)
    {
        const auto& m = meters[(size_t) c];
        auto bar = juce::Rectangle<float> (barsArea.getX() + (float) c * (w + gap), barsArea.getY(), w, barsArea.getHeight());
        g.setColour (panelHi);
        g.fillRoundedRectangle (bar, 3.0f);

        auto fillTo = [&] (float db, float alpha, float widthFrac)
        {
            if (db <= -range) return;
            auto fb = bar.withTop (yFor (db)).withSizeKeepingCentre (bar.getWidth() * widthFrac, bar.getBottom() - yFor (db));
            fb.setY (yFor (db));
            fb.setBottom (bar.getBottom());
            juce::ColourGradient grad (levelColour (0.0f).withAlpha (alpha), 0, yFor (0.0f), cyan.withAlpha (alpha), 0, bar.getBottom(), false);
            grad.addColour (juce::jlimit (0.0, 1.0, 1.0 / range), levelColour (-1.5f).withAlpha (alpha));
            grad.addColour (juce::jlimit (0.0, 1.0, 6.0 / range), levelColour (-6.0f).withAlpha (alpha));
            grad.addColour (juce::jlimit (0.0, 1.0, 18.0 / range), levelColour (-18.0f).withAlpha (alpha));
            g.setGradientFill (grad);
            g.fillRoundedRectangle (fb, 2.0f);
        };

        if (mode == 1) fillTo (m.rms, 0.95f, 1.0f);
        else if (mode == 0) fillTo (m.peak, 0.95f, 1.0f);
        else
        {
            fillTo (m.peak, 0.35f, 1.0f);
            fillTo (m.rms, 0.95f, 0.62f);
        }

        // Brillo cerca de 0 dB
        const float hot = juce::jlimit (0.0f, 1.0f, (m.peak + 3.0f) / 3.0f);
        if (hot > 0.0f)
        {
            g.setColour (levelColour (m.peak).withAlpha (0.28f * hot));
            g.fillRoundedRectangle (bar.expanded (3.0f, 0).withTop (yFor (m.peak) - 4.0f), 4.0f);
        }

        // Retención del pico
        if (m.hold > -range)
        {
            g.setColour (m.hold > -0.1f ? pink : white);
            g.fillRect (bar.getX(), yFor (m.hold) - 1.0f, bar.getWidth(), 2.0f);
        }

        g.setColour (textDim);
        g.setFont (font (10.0f, true));
        g.drawText (names[c], juce::Rectangle<float> (bar.getX(), r.getY(), bar.getWidth(), 12), juce::Justification::centred);
        g.setFont (font (9.0f, true));
        g.setColour (levelColour (mode == 1 ? m.rms : m.hold));
        g.drawText (dbText (mode == 1 ? m.rms : m.hold), juce::Rectangle<float> (bar.getX() - 6, bar.getBottom() + 1, bar.getWidth() + 12, 11), juce::Justification::centred);
    }

    // Abajo: true peak, correlación y balance
    auto line1 = bottomArea.removeFromTop (16.0f).withTrimmedTop (4.0f);
    g.setFont (font (9.5f, true));
    g.setColour (tpL > -1.0f || tpR > -1.0f ? pink : textDim);
    g.drawText ("TP  L " + dbText (tpL) + "   R " + dbText (tpR), line1, juce::Justification::centredLeft);
    g.setColour (textDim);
    g.drawText ("BAL " + juce::String (balance, 1) + " dB", line1, juce::Justification::centredRight);

    auto bar = bottomArea.reduced (2.0f, 8.0f);
    g.setColour (panelHi);
    g.fillRoundedRectangle (bar, 3.0f);
    const float x = bar.getCentreX() + corr * bar.getWidth() * 0.5f;
    const auto col = corr >= 0 ? juce::Colour (palette::mix (palette::yellow, palette::green, corr)) : pink;
    g.setColour (col.withAlpha (0.85f));
    g.fillRoundedRectangle (juce::Rectangle<float> (juce::jmin (x, bar.getCentreX()), bar.getY(), std::abs (x - bar.getCentreX()), bar.getHeight()), 3.0f);
    g.setColour (white);
    g.fillRect (x - 1.0f, bar.getY() - 2.0f, 2.0f, bar.getHeight() + 4.0f);
    g.setColour (textDim);
    g.setFont (font (8.5f, true));
    g.drawText ("CORRELATION " + juce::String (corr, 2), bar.translated (0, 10), juce::Justification::centred);
}

//==============================================================================
// OSCILLOSCOPE
ScopeModule::ScopeModule (VisionProcessor& p)
    : Module (p, 5, green, { "scWindow", "scChannel", "scMode", "scTrigger" })
{
}

void ScopeModule::update (Engine& e)
{
    static const double windows[] { 0.010, 0.020, 0.050, 0.200, 1.0, 4.0 };
    const double fs = e.sampleRate();
    shown = juce::jmax (16, (int) (windows[juce::jlimit (0, 5, choice ("scWindow"))] * fs));
    const bool trigger = flag ("scTrigger") && shown < (int) (0.25 * fs);
    const int search = trigger ? juce::jmin (shown * 2, 16384) : 0;
    // Ventanas largas: cada píxel resume un número entero de muestras, alineado al tiempo absoluto.
    // Así la imagen avanza de a píxeles completos y no "tiembla" entre cuadros.
    const int W = juce::jmax (1, content().getWidth());
    uint64_t end = e.total();
    if (shown > W)
    {
        const int spp = (shown + W - 1) / W;
        shown = spp * W;
        end = (end / (uint64_t) spp) * (uint64_t) spp;
    }
    const int n = shown + search;
    l.resize ((size_t) n);
    r.resize ((size_t) n);
    if (! e.endingAt (end, n, l.data(), r.data()))
        e.latest (n, l.data(), r.data());

    start = search;
    if (trigger)
    {
        // Señal de disparo: la mostrada, filtrada a graves (así se engancha a la fundamental y no
        // a los hi-hats), con histéresis. Entre los cruces candidatos se elige el que más se
        // parece al cuadro anterior: la onda queda quieta.
        const int ch = choice ("scChannel");
        const double win = (double) shown / fs;
        const float fc = (float) juce::jlimit (30.0, 400.0, 3.0 / win);
        const float k = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi * fc / (float) fs);
        trig.resize ((size_t) n);
        float s1 = 0.0f, s2 = 0.0f;
        double energy = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const float x = ch == 2 ? l[(size_t) i] - r[(size_t) i] : l[(size_t) i] + r[(size_t) i];
            s1 += (x - s1) * k;
            s2 += (s1 - s2) * k;
            trig[(size_t) i] = s2;
            energy += (double) s2 * s2;
        }
        const float hyst = 0.15f * (float) std::sqrt (energy / n);

        constexpr int shapePoints = 128;
        auto shapeAt = [&] (int p, std::vector<float>& out)
        {
            out.resize (shapePoints);
            for (int j = 0; j < shapePoints; ++j)
                out[(size_t) j] = trig[(size_t) (p + (int) ((int64_t) j * (shown - 1) / (shapePoints - 1)))];
        };

        std::vector<float> cand;
        int best = -1;
        double bestScore = 1e30;
        bool armed = false;
        int found = 0;
        for (int i = search - 1; i > 0 && found < 24; --i)
        {
            // Recorriendo hacia atrás: un cruce ascendente es pasar de > +h (más nuevo) a < -h (más viejo)
            if (trig[(size_t) i] > hyst) armed = true;
            if (armed && trig[(size_t) i - 1] < 0.0f && trig[(size_t) i] >= 0.0f)
            {
                // confirmar que antes estuvo bajo -h
                bool low = false;
                for (int j = i - 1; j >= juce::jmax (0, i - (int) (fs / fc)); --j)
                    if (trig[(size_t) j] < -hyst) { low = true; break; }
                if (! low) continue;
                ++found;
                armed = false;
                if (prevShape.size() != (size_t) shapePoints)
                {
                    best = i;
                    break;
                }
                shapeAt (i, cand);
                double score = 0.0;
                for (int j = 0; j < shapePoints; ++j)
                    score += std::abs (cand[(size_t) j] - prevShape[(size_t) j]);
                score *= 1.0 + 0.02 * found;           // a igualdad, preferir lo más reciente
                if (score < bestScore) { bestScore = score; best = i; }
            }
        }
        if (best > 0)
        {
            start = best;
            shapeAt (best, prevShape);
        }
        else
            prevShape.clear();
    }
    else
        prevShape.clear();

    float pk = 0.0f;
    for (int i = start; i < start + shown; ++i)
        pk = juce::jmax (pk, std::abs (l[(size_t) i]), std::abs (r[(size_t) i]));
    peak = pk > peak ? pk : peak - (float) e.dt() * 1.5f;
}

void ScopeModule::paintContent (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto r2 = area.toFloat();
    g.setColour (outline.withAlpha (0.45f));
    g.drawHorizontalLine ((int) r2.getCentreY(), r2.getX(), r2.getRight());
    g.setColour (outline.withAlpha (0.2f));
    for (float f : { 0.25f, 0.75f })
        g.drawHorizontalLine ((int) (r2.getY() + f * r2.getHeight()), r2.getX(), r2.getRight());
    for (int i = 1; i < 10; ++i)
        g.drawVerticalLine ((int) (r2.getX() + i * r2.getWidth() / 10), r2.getY(), r2.getBottom());

    if ((int) l.size() < start + shown || shown <= 0)
        return;

    const int ch = choice ("scChannel");
    const bool rms = choice ("scMode") == 1;
    const float halfH = r2.getHeight() * 0.48f * zoom(), cy = r2.getCentreY();
    const int W = juce::jmax (1, (int) r2.getWidth());
    const float glowAmt = juce::jlimit (0.0f, 1.0f, (peak - 0.6f) / 0.4f);

    auto value = [&] (int i, int which)
    {
        const float a = l[(size_t) i], b = r[(size_t) i];
        if (ch == 1) return 0.5f * (a + b);
        if (ch == 2) return 0.5f * (a - b);
        if (ch == 3) return which == 0 ? 0.5f * (a + b) : 0.5f * (a - b);
        return which == 0 ? a : b;
    };

    const int traces = (ch == 0 || ch == 3) ? 2 : 1;
    const juce::Colour colours[2] { ch == 0 ? cyan : (ch == 2 ? violet : sky), ch == 3 ? violet : pink };

    for (int t = traces - 1; t >= 0; --t)
    {
        const auto col = colours[t].withAlpha (traces == 2 ? 0.85f : 1.0f);
        if (shown <= W)
        {
            // Pocas muestras: línea
            juce::Path p;
            for (int k = 0; k < shown; ++k)
            {
                const float x = r2.getX() + (float) k / (float) (shown - 1) * r2.getWidth();
                const float y = cy - juce::jlimit (-1.1f / zoom(), 1.1f / zoom(), value (start + k, t)) * halfH;
                if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            glowStroke (g, p, col, 1.5f, 0.3f + glowAmt);
        }
        else
        {
            // Muchas muestras: envolvente por píxel (pico = mín/máx, RMS = ±rms)
            juce::Path p;
            std::vector<float> lo ((size_t) W), hi ((size_t) W);
            for (int x = 0; x < W; ++x)
            {
                const int i0 = start + (int) ((int64_t) x * shown / W), i1 = start + (int) ((int64_t) (x + 1) * shown / W);   // exacto si shown = spp * W
                float mn = 0, mx = 0;
                double sq = 0;
                for (int i = i0; i < juce::jmax (i0 + 1, i1); ++i)
                {
                    const float v = value (i, t);
                    mn = juce::jmin (mn, v);
                    mx = juce::jmax (mx, v);
                    sq += (double) v * v;
                }
                if (rms)
                {
                    const float rv = (float) std::sqrt (sq / juce::jmax (1, i1 - i0));
                    mn = -rv; mx = rv;
                }
                lo[(size_t) x] = cy - juce::jlimit (-1.1f / zoom(), 1.1f / zoom(), mn) * halfH;
                hi[(size_t) x] = cy - juce::jlimit (-1.1f / zoom(), 1.1f / zoom(), mx) * halfH;
            }
            p.startNewSubPath (r2.getX(), hi[0]);
            for (int x = 1; x < W; ++x) p.lineTo (r2.getX() + (float) x, hi[(size_t) x]);
            for (int x = W - 1; x >= 0; --x) p.lineTo (r2.getX() + (float) x, lo[(size_t) x]);
            p.closeSubPath();
            g.setGradientFill (juce::ColourGradient (col.withAlpha (0.85f), 0, r2.getY(), col.withAlpha (0.85f), 0, r2.getBottom(), false));
            g.setColour (col.withAlpha (0.55f + 0.3f * glowAmt));
            g.fillPath (p);
            g.setColour (col.interpolatedWith (white, 0.3f).withAlpha (0.8f));
            g.strokePath (p, juce::PathStrokeType (0.8f));
        }
    }

    if (traces == 2)
    {
        g.setFont (font (10.0f, true));
        g.setColour (colours[0]);
        g.drawText (ch == 3 ? "MID" : "L", r2.withTrimmedRight (86).removeFromTop (13), juce::Justification::right);
        g.setColour (colours[1]);
        g.drawText (ch == 3 ? "SIDE" : "R", r2.withTrimmedRight (86).withTrimmedTop (13).removeFromTop (13), juce::Justification::right);
    }

    g.setFont (font (9.5f, true));
    g.setColour (textDim);
    static const char* wnames[] { "10 ms", "20 ms", "50 ms", "200 ms", "1 s", "4 s" };
    g.drawText (juce::String (wnames[juce::jlimit (0, 5, choice ("scWindow"))]) + (rms && shown > W ? "  RMS" : ""),
                r2.withTrimmedLeft (4).removeFromTop (12), juce::Justification::left);
}

//==============================================================================
// STEREO BANDS
StereoBandsModule::StereoBandsModule (VisionProcessor& p)
    : Module (p, 6, violet, { "sbBands" })
{
}

void StereoBandsModule::update (Engine& e)
{
    static const int counts[] { 12, 24, 48 };
    const int nb = counts[juce::jlimit (0, 2, choice ("sbBands"))];
    bands = computeStereoBands (e.spectrum(), e.sampleRate(), nb);
    if ((int) width.size() != nb)
    {
        width.assign ((size_t) nb, 0.0f);
        corr.assign ((size_t) nb, 1.0f);
        level.assign ((size_t) nb, -120.0f);
    }
    const float k = 1.0f - std::exp (-(float) e.dt() / 0.25f);
    for (int b = 0; b < nb; ++b)
    {
        width[(size_t) b] += (bands[(size_t) b].width - width[(size_t) b]) * k;
        corr[(size_t) b] += (bands[(size_t) b].correlation - corr[(size_t) b]) * k;
        level[(size_t) b] += (10.0f * std::log10 (bands[(size_t) b].level + 1e-20f) - level[(size_t) b]) * k;
    }
}

void StereoBandsModule::paintContent (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto r = area.toFloat();
    auto labels = r.removeFromBottom (14.0f);
    r.removeFromLeft (34.0f);

    g.setFont (font (9.0f, true));
    g.setColour (textDim);
    auto lab = area.toFloat().removeFromLeft (34.0f);
    g.drawText ("WIDE", lab.removeFromTop (12), juce::Justification::left);
    g.drawText ("MONO", lab.withTrimmedBottom (14).removeFromBottom (12), juce::Justification::left);
    g.setColour (outline.withAlpha (0.4f));
    g.drawHorizontalLine ((int) (r.getY() + r.getHeight() * 0.5f), r.getX(), r.getRight());

    const int nb = (int) width.size();
    if (nb == 0)
        return;
    float maxLevel = -120.0f;
    for (float v : level) maxLevel = juce::jmax (maxLevel, v);

    for (int b = 0; b < nb; ++b)
    {
        const float x0 = r.getX() + freqToNorm (bands[(size_t) b].lowHz) * r.getWidth();
        const float x1 = r.getX() + freqToNorm (bands[(size_t) b].highHz) * r.getWidth();
        const float h = juce::jlimit (0.0f, 1.0f, width[(size_t) b]) * r.getHeight();
        const float c = corr[(size_t) b];
        // Color por correlación: verde (en fase) - amarillo - rosa (0) - morado (fuera de fase)
        juce::Colour col = c > 0.5f ? juce::Colour (palette::mix (palette::yellow, palette::green, (c - 0.5f) * 2.0f))
                         : c > 0.0f ? juce::Colour (palette::mix (palette::pink, palette::yellow, c * 2.0f))
                                    : juce::Colour (palette::mix (palette::pink, palette::violet, -c));
        const float presence = juce::jlimit (0.15f, 1.0f, 1.0f + (level[(size_t) b] - maxLevel) / 48.0f);
        auto bar = juce::Rectangle<float> (x0 + 1.0f, r.getBottom() - juce::jmax (2.0f, h), juce::jmax (1.0f, x1 - x0 - 2.0f), juce::jmax (2.0f, h));
        g.setColour (col.withAlpha (0.85f * presence));
        g.fillRoundedRectangle (bar, 2.0f);
        if (c < 0.0f && presence > 0.5f)
        {
            g.setColour (col.withAlpha (0.3f));
            g.fillRoundedRectangle (bar.expanded (2.0f), 3.0f);
        }
    }

    g.setFont (font (9.0f));
    g.setColour (textDim.withAlpha (0.8f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = r.getX() + freqToNorm (f) * r.getWidth();
        g.drawText (f >= 1000 ? juce::String ((int) (f / 1000)) + "k" : juce::String ((int) f), juce::Rectangle<float> (x - 18, labels.getY(), 36, 12), juce::Justification::centred);
    }
}

//==============================================================================
// NOTES
NotesModule::NotesModule (VisionProcessor& p)
    : Module (p, 7, yellow, { "ntRef" })
{
}

void NotesModule::update (Engine& e)
{
    static const float refs[] { 432.0f, 438.0f, 440.0f, 442.0f, 444.0f };
    const float ref = refs[juce::jlimit (0, 4, choice ("ntRef"))];
    const float dt = (float) e.dt();
    const int n = e.quality() == 0 ? 4096 : 8192;
    bufL.resize ((size_t) n);
    bufR.resize ((size_t) n);
    mono.resize ((size_t) n);
    e.latest (n, bufL.data(), bufR.data());
    for (int i = 0; i < n; ++i)
        mono[(size_t) i] = 0.5f * (bufL[(size_t) i] + bufR[(size_t) i]);

    const auto res = detector.detect (mono.data(), n, e.sampleRate());
    if (res.frequency > 0.0f && res.clarity > 0.6f)
    {
        recent[(size_t) recentPos] = res.frequency;
        recentPos = (recentPos + 1) % (int) recent.size();
        auto sorted = recent;
        std::sort (sorted.begin(), sorted.end());
        const float med = sorted[2] > 0 ? sorted[2] : res.frequency;
        freq = (freq > 0 && std::abs (std::log2 (med / freq)) < 0.03f) ? freq + (med - freq) * 0.5f : med;
        const double midi = 69.0 + 12.0 * std::log2 (freq / ref);
        note = (int) std::lround (midi);
        cents = (float) ((midi - note) * 100.0);
        clarity = res.clarity;
        lostFor = 0.0f;
    }
    else
        lostFor += dt;

    const auto chroma = computeChroma (e.spectrum().powM, e.sampleRate(), e.spectrum().size());
    const float kf = 1.0f - std::exp (-dt / 0.15f), ks = 1.0f - std::exp (-dt / 8.0f);
    float energy = 0.0f;
    for (float p : e.spectrum().powM) energy += p;
    if (energy > 1e-7f)
        for (int i = 0; i < 12; ++i)
        {
            chromaFast[(size_t) i] += (chroma[(size_t) i] - chromaFast[(size_t) i]) * kf;
            chromaSlow[(size_t) i] += (chroma[(size_t) i] - chromaSlow[(size_t) i]) * ks;
        }
    key = estimateKey (chromaSlow);
}

void NotesModule::paintContent (juce::Graphics& g, juce::Rectangle<int> area)
{
    auto r = area.toFloat();
    auto chromaArea = r.removeFromBottom (juce::jmin (90.0f, r.getHeight() * 0.38f));
    const bool active = lostFor < 0.6f && note >= 0;
    const float inTune = active ? juce::jlimit (0.0f, 1.0f, 1.0f - (std::abs (cents) - 3.0f) / 12.0f) : 0.0f;
    const auto noteCol = active ? juce::Colour (palette::mix (palette::yellow, palette::green, inTune)) : textDim;

    // Nota grande
    auto left = r.removeFromLeft (r.getWidth() * 0.45f);
    const float big = juce::jlimit (26.0f, 64.0f, left.getHeight() * 0.5f);
    const auto name = active ? juce::String (noteName (note)) + juce::String (note / 12 - 1) : juce::String ("-");
    g.setFont (font (big, true));
    if (inTune > 0.7f)
    {
        g.setColour (cyan.withAlpha (0.25f * inTune));
        for (auto d : { -2.0f, 2.0f })
        {
            g.drawText (name, left.translated (d, 0).withTrimmedBottom (18), juce::Justification::centred);
            g.drawText (name, left.translated (0, d).withTrimmedBottom (18), juce::Justification::centred);
        }
    }
    g.setColour (noteCol);
    g.drawText (name, left.withTrimmedBottom (18), juce::Justification::centred);
    g.setFont (font (11.0f, true));
    g.setColour (textDim);
    g.drawText (active ? juce::String (freq, 1) + " Hz" : "no clear pitch", left.removeFromBottom (18), juce::Justification::centred);

    // Afinador (cents)
    auto tuner = r.reduced (8.0f, 0.0f);
    auto keyArea = tuner.removeFromBottom (22.0f);
    const auto meter = tuner.withSizeKeepingCentre (tuner.getWidth(), juce::jmin (28.0f, tuner.getHeight()));
    g.setColour (panelHi);
    g.fillRoundedRectangle (meter, 4.0f);
    g.setColour (cyan.withAlpha (0.18f));
    g.fillRect (meter.withSizeKeepingCentre (meter.getWidth() * 0.1f, meter.getHeight()));
    g.setColour (outline);
    for (int c = -50; c <= 50; c += 10)
    {
        const float x = meter.getCentreX() + c / 50.0f * meter.getWidth() * 0.5f;
        g.drawVerticalLine ((int) x, meter.getY() + (c == 0 ? 0.0f : 8.0f), meter.getBottom() - (c == 0 ? 0.0f : 8.0f));
    }
    if (active)
    {
        const float x = meter.getCentreX() + juce::jlimit (-50.0f, 50.0f, cents) / 50.0f * meter.getWidth() * 0.5f;
        g.setColour (noteCol.withAlpha (0.3f + 0.3f * inTune));
        g.fillRoundedRectangle (juce::Rectangle<float> (x - 6, meter.getY() - 3, 12, meter.getHeight() + 6), 4.0f);
        g.setColour (noteCol);
        g.fillRoundedRectangle (juce::Rectangle<float> (x - 2, meter.getY() - 3, 4, meter.getHeight() + 6), 2.0f);
    }
    g.setFont (font (10.0f, true));
    g.setColour (noteCol);
    g.drawText (active ? (cents >= 0 ? "+" : "") + juce::String (cents, 1) + " cents" : "", meter.translated (0, -meter.getHeight() * 0.5f - 10).withHeight (12), juce::Justification::centred);

    g.setColour (key.tonic >= 0 && key.confidence > 0.5f ? violet : textDim);
    g.setFont (font (11.5f, true));
    g.drawText (key.tonic >= 0 && key.confidence > 0.3f
                    ? "KEY  " + juce::String (noteName (key.tonic)) + (key.minor ? " minor" : " major")
                    : "KEY  -", keyArea, juce::Justification::centred);

    // Cromagrama (12 notas)
    chromaArea.removeFromTop (6.0f);
    const float w = chromaArea.getWidth() / 12.0f;
    int strongest = 0;
    for (int i = 1; i < 12; ++i)
        if (chromaFast[(size_t) i] > chromaFast[(size_t) strongest]) strongest = i;
    for (int i = 0; i < 12; ++i)
    {
        auto cell = juce::Rectangle<float> (chromaArea.getX() + (float) i * w, chromaArea.getY(), w, chromaArea.getHeight()).reduced (2.0f, 0.0f);
        auto lbl = cell.removeFromBottom (12.0f);
        const bool sharp = juce::String (noteName (i)).contains ("#");
        g.setColour (sharp ? panel.brighter (0.05f) : panelHi);
        g.fillRoundedRectangle (cell, 2.0f);
        const float v = juce::jlimit (0.0f, 1.0f, chromaFast[(size_t) i]);
        const auto col = juce::Colour (palette::frequency ((float) i / 11.0f));
        g.setColour (col.withAlpha (0.35f + 0.6f * v));
        g.fillRoundedRectangle (cell.withTop (cell.getBottom() - v * cell.getHeight()), 2.0f);
        if (i == strongest && v > 0.5f)
        {
            g.setColour (col.withAlpha (0.25f));
            g.fillRoundedRectangle (cell.expanded (2.0f), 3.0f);
        }
        g.setFont (font (9.0f, true));
        g.setColour (i == strongest ? white : textDim);
        g.drawText (noteName (i), lbl, juce::Justification::centred);
    }
}

} // namespace vision::ui
